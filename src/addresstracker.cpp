// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include "addresstracker.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QRunnable>
#include <QStandardPaths>
#include <QThreadPool>
#include <QtMath>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkRequest>
#include <QVariantMap>

#include "currency.h"
#include "esplora.h"

#ifndef APP_VERSION
#define APP_VERSION "dev"
#endif

namespace {

const int RequestTimeoutMs = 15000;
// whole coins as a double: only for the fiat value, never for showing the coin amount
double coins(qint64 units, int decimals)
{
    return double(units) / qPow(10.0, decimals);
}

const char *const UserAgent = "harbour-crypto-address-tracker/" APP_VERSION;

} // namespace

namespace {

class FnRunnable : public QRunnable
{
public:
    explicit FnRunnable(std::function<void()> fn) : m_fn(fn) {}
    void run() override { m_fn(); }
private:
    std::function<void()> m_fn;
};

const int ValidIntervals[] = { 0, 5, 15, 30, 60 };
const int RetrySeconds = 60;        // after a refresh where nothing could be loaded

} // namespace

AddressTracker::AddressTracker(const QString &dataDir, const Vault::Options &vaultOptions, QObject *parent)
    : QObject(parent)
{
    const QString dir = dataDir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) : dataDir;
    m_vault.reset(new Vault(QDir(dir).filePath(QStringLiteral("addresses.json")), vaultOptions));
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(RequestTimeoutMs);
    connect(&m_timeout, &QTimer::timeout, this, [this]() {
        if (m_reply) {
            m_timedOut = true;
            m_reply->abort();
        }
    });
    m_histTimeout.setSingleShot(true);
    m_histTimeout.setInterval(RequestTimeoutMs);
    connect(&m_histTimeout, &QTimer::timeout, this, [this]() {
        if (m_histReply) {
            m_histTimedOut = true;
            m_histReply->abort();
        }
    });
    m_gap.setSingleShot(true);
    connect(&m_gap, &QTimer::timeout, this, &AddressTracker::processNext);
    connect(this, &AddressTracker::pinWorkFinished, this, &AddressTracker::finishPin, Qt::QueuedConnection);
    connect(&m_schedule, &RefreshSchedule::due, this, [this]() { autoRefreshDue(); });
    loadProxy();
    const QString cur = m_settings.value(QStringLiteral("display/currency"), Currency::defaultCode()).toString();
    m_currency = Currency::isSupported(cur) ? cur : Currency::defaultCode();
    m_lockWhenLeaving = m_settings.value(QStringLiteral("security/lockWhenLeaving"), false).toBool();
    const int minutes = m_settings.value(QStringLiteral("refresh/minutes"), 15).toInt();
    for (int v : ValidIntervals) {
        if (v == minutes)
            m_refreshMinutes = minutes;
    }
}

AddressTracker::~AddressTracker()
{
    QThreadPool::globalInstance()->waitForDone();
}

// ---- demo mode -----------------------------------------------------------------------

namespace {

// well-known public Bitcoin addresses with made-up labels and balances
struct DemoAddress {
    const char *address;
    const char *label;
    qint64 confirmed;       // sats
    qint64 pending;
};

const DemoAddress DemoAddresses[] = {
    { "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa", "Genesis block", 68523140LL, 0 },
    { "34xp4vRoCGJym3xR7yCVPFHoCNxv4Twseo", "Savings", 123456789LL, 0 },
    { "3D2oetdNuZUqQHPJmcMDDHYoqkyNVsFk9r", "Coffee fund", 4215000LL, 1500000LL },
    { "bc1qm34lsc65zpw79lxes69zkqmk6ee3ewf0j77s3h", "Cold storage", 250000000LL, 0 },
};
const double DemoPriceEur = 91500.0;
const qint64 DemoTipHeight = 930000;
const qint64 DemoLastRefreshUtc = 1768478400000LL;      // 2026-01-15 12:00 UTC

} // namespace

void AddressTracker::enableDemo()
{
    m_demo = true;
    m_entries.clear();
    for (const DemoAddress &d : DemoAddresses) {
        Entry e;
        e.chain = Chain::byId(QStringLiteral("btc"));
        e.address = QString::fromLatin1(d.address);
        e.label = QString::fromLatin1(d.label);
        e.state = Ok;
        e.balance.ok = true;
        e.balance.confirmed = d.confirmed;
        e.balance.pending = d.pending;
        m_entries.append(e);
    }
    m_currency = QStringLiteral("EUR");
    m_prices.clear();
    m_prices.insert(QStringLiteral("btc"), DemoPriceEur);
    m_lastRefresh = DemoLastRefreshUtc;
    m_schedule.stop();
    emit currencyChanged();
    emit entriesChanged();
    emit walletExistsChanged();
    emit unlockedChanged();
}

void AddressTracker::openDemoHistory(const Chain *chain, const QString &address)
{
    clearHistory();
    m_histChain = chain;
    m_histAddress = address;
    m_histTip = DemoTipHeight;
    const qint64 sats[] = { 1500000LL, 4215000LL, -2000000LL, 2000000LL, 100000000LL };
    const qint64 heights[] = { 0, 929990, 929800, 929500, 928000 };
    for (int i = 0; i < 5; ++i) {
        Transaction tx;
        tx.txid = QStringLiteral("%1").arg(quint64(0xa11ce5 + i * 0x1f3b7), 64, 16, QLatin1Char('0'));
        tx.net = sats[i];
        tx.fee = sats[i] < 0 ? 12400 : -1;
        tx.confirmed = heights[i] > 0;
        tx.blockHeight = heights[i];
        tx.blockTime = DemoLastRefreshUtc / 1000 - (DemoTipHeight - heights[i]) * 600;
        if (!tx.confirmed)
            tx.blockTime = 0;
        m_histTxs.append(tx);
    }
    emit historyChanged();
}

// ---- PIN, lock -----------------------------------------------------------------------

void AddressTracker::startPin(const QString &op, std::function<int()> work)
{
    if (m_pinBusy)
        return;
    m_pinBusy = true;
    emit pinBusyChanged();
    QThreadPool::globalInstance()->start(new FnRunnable([this, op, work]() {
        const int error = work();
        const int wait = m_vault->waitSeconds();
        emit pinWorkFinished(op, error, wait);      // queued: handled on the UI thread
    }));
}

void AddressTracker::unlock(const QString &pin)
{
    if (unlocked() || m_pinBusy)
        return;
    startPin(QStringLiteral("unlock"), [this, pin]() { return int(m_vault->unlock(pin)); });
}

void AddressTracker::createWallet(const QString &pin)
{
    if (unlocked() || m_pinBusy)
        return;
    startPin(QStringLiteral("create"), [this, pin]() { return int(m_vault->create(pin)); });
}

void AddressTracker::changePin(const QString &oldPin, const QString &newPin)
{
    if (!unlocked() || m_pinBusy)
        return;
    startPin(QStringLiteral("changePin"), [this, oldPin, newPin]() { return int(m_vault->changePin(oldPin, newPin)); });
}

void AddressTracker::finishPin(const QString &op, int error, int wait)
{
    m_pinBusy = false;
    emit pinBusyChanged();
    const Vault::Error e = Vault::Error(error);
    if (m_persistPending) {             // a save was asked for while the PIN work ran
        m_persistPending = false;
        if (op == QLatin1String("changePin") && unlocked())
            persist();
    }
    if (op == QLatin1String("changePin") && unlocked() && !m_busy && !m_schedule.isArmed())
        rearm();                        // a due timer during the change was not served
    if (e == Vault::NoError && op != QLatin1String("changePin")) {
        applyVaultData();
        emit walletExistsChanged();
        emit unlockedChanged();
        rearm();
    }
    if (m_lockAfterPin) {
        m_lockAfterPin = false;
        lock();
    } else if (m_lockWhenLeaving && !m_appActive && unlocked()) {
        lock();                         // the PIN check ended after the app went to the background
    }
    emit pinFinished(op, Vault::errorCode(e), wait);
}

void AddressTracker::lock()
{
    if (m_demo)
        return;
    if (m_pinBusy) {                    // an unlock is running: lock as soon as it ends
        m_lockAfterPin = true;
        return;
    }
    m_schedule.stop();
    m_gap.stop();
    m_timeout.stop();
    if (m_reply) {
        QNetworkReply *r = m_reply;
        m_reply = nullptr;              // onFinished would treat the abort as a result
        r->disconnect(this);
        r->abort();
        r->manager()->deleteLater();    // the finished handler that did this is disconnected
        r->deleteLater();
    }
    clearHistory();
    m_jobs.clear();
    m_job = Job();
    const bool wasUnlocked = unlocked();
    m_vault->lock();
    m_entries.clear();
    m_prices.clear();
    m_priceErrors.clear();
    m_lastRefresh = 0;
    m_anySuccess = false;
    setBusy(false);
    emit entriesChanged();
    if (wasUnlocked)
        emit unlockedChanged();
}

void AddressTracker::setLockWhenLeaving(bool enabled)
{
    if (enabled == m_lockWhenLeaving)
        return;
    m_lockWhenLeaving = enabled;
    m_settings.setValue(QStringLiteral("security/lockWhenLeaving"), enabled);
    m_settings.sync();
    emit lockWhenLeavingChanged();
}

void AddressTracker::setAppActive(bool active)
{
    m_appActive = active;
    if (!active && m_lockWhenLeaving)
        lock();                         // also defers itself while a PIN check runs
}

void AddressTracker::resetWallet()
{
    if (m_pinBusy)
        return;
    lock();
    m_vault->deleteAll();
    emit walletExistsChanged();
}

QVariantList AddressTracker::currencies() const
{
    QVariantList list;
    const QStringList all = Currency::codes();
    for (const QString &code : all) {
        QVariantMap m;
        m.insert(QStringLiteral("code"), code);
        m.insert(QStringLiteral("symbol"), Currency::symbol(code));
        list.append(m);
    }
    return list;
}

void AddressTracker::setCurrency(const QString &code)
{
    if (m_demo || !Currency::isSupported(code) || code == m_currency)
        return;
    m_currency = code;
    m_settings.setValue(QStringLiteral("display/currency"), code);
    m_settings.sync();
    m_prices.clear();                   // nothing computed with the old price may stay on screen
    m_priceErrors.clear();
    for (int i = m_jobs.size() - 1; i >= 0; --i) {
        if (m_jobs.at(i).address.isEmpty())
            m_jobs.removeAt(i);         // queued prices of the old currency
    }
    emit currencyChanged();
    emit entriesChanged();
    if (!unlocked())
        return;
    persist();
    const QList<const Chain *> all = Chain::all();
    for (const Chain *c : all) {
        bool used = false;
        for (const Entry &e : m_entries)
            used = used || e.chain == c;
        if (!used)
            continue;
        Job job;
        job.chain = c;
        job.currency = m_currency;
        enqueue(job, true);
    }
}

void AddressTracker::setRefreshMinutes(int minutes)
{
    bool valid = false;
    for (int v : ValidIntervals)
        valid = valid || v == minutes;
    if (!valid || minutes == m_refreshMinutes)
        return;
    m_refreshMinutes = minutes;
    m_settings.setValue(QStringLiteral("refresh/minutes"), minutes);
    m_settings.sync();
    emit refreshMinutesChanged();
    rearm();
}

void AddressTracker::rearm(bool afterFailure)
{
    m_schedule.stop();
    if (m_demo || !unlocked() || m_refreshMinutes <= 0)
        return;
    const int interval = m_refreshMinutes * 60;
    m_schedule.arm(afterFailure ? qMin(RetrySeconds, interval) : interval);
}

bool AddressTracker::autoRefreshDue()
{
    if (!unlocked()) {
        m_schedule.stop();              // never while locked
        return false;
    }
    if (m_pinBusy)                      // a PIN change is running: finishPin() arms again
        return false;
    if (m_busy) {                       // never on top of a running refresh: its end re-arms
        return false;
    }
    refresh();
    if (!m_busy)                        // nothing to fetch
        rearm();
    return m_busy;
}

// ---- list and persistence ------------------------------------------------------------

void AddressTracker::applyVaultData()
{
    m_entries.clear();
    m_prices.clear();
    const QJsonObject data = m_vault->data();
    const QJsonObject cache = data.value(QLatin1String("cache")).toObject();
    const QJsonObject balances = cache.value(QLatin1String("balances")).toObject();
    const QJsonObject prices = cache.value(QLatin1String("prices")).toObject();
    const QJsonArray list = data.value(QLatin1String("addresses")).toArray();
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        Entry e;
        e.chain = Chain::byId(o.value(QLatin1String("chain")).toString(QStringLiteral("btc")));
        e.address = o.value(QLatin1String("address")).toString();
        e.label = o.value(QLatin1String("label")).toString();
        if (!e.chain || e.address.isEmpty() || indexOf(e.chain, e.address) >= 0)
            continue;
        const QJsonObject b = balances.value(e.chain->id() + QLatin1Char(':') + e.address).toObject();
        bool ok1 = false, ok2 = false;
        const qint64 confirmed = b.value(QLatin1String("c")).toString().toLongLong(&ok1);
        const qint64 pending = b.value(QLatin1String("p")).toString().toLongLong(&ok2);
        if (ok1 && ok2) {               // last known value, until the next refresh replaces it
            e.balance.ok = true;
            e.balance.confirmed = confirmed;
            e.balance.pending = pending;
            e.state = Ok;
        }
        m_entries.append(e);
    }
    const bool pricesMatch = cache.value(QLatin1String("currency")).toString() == m_currency;
    for (auto it = prices.constBegin(); pricesMatch && it != prices.constEnd(); ++it) {
        bool ok = false;
        const double p = it.value().toString().toDouble(&ok);
        if (ok && p > 0)
            m_prices.insert(it.key(), p);
    }
    m_lastRefresh = qint64(cache.value(QLatin1String("lastRefresh")).toString().toLongLong());
    emit entriesChanged();
}

// Everything secret (addresses, labels, balances, prices, times) goes into the encrypted file.
bool AddressTracker::persist()
{
    if (m_demo)
        return true;                    // nothing is saved in demo mode
    if (!unlocked())
        return false;
    if (m_pinBusy) {                    // the worker is changing key and file: write afterwards
        m_persistPending = true;
        return true;
    }
    QJsonArray list;
    QJsonObject balances, prices;
    for (const Entry &e : m_entries) {
        QJsonObject o;
        o.insert(QStringLiteral("chain"), e.chain->id());
        o.insert(QStringLiteral("address"), e.address);
        o.insert(QStringLiteral("label"), e.label);
        list.append(o);
        if (e.state == Ok) {
            QJsonObject b;
            b.insert(QStringLiteral("c"), QString::number(e.balance.confirmed));
            b.insert(QStringLiteral("p"), QString::number(e.balance.pending));
            balances.insert(e.chain->id() + QLatin1Char(':') + e.address, b);
        }
    }
    for (auto it = m_prices.constBegin(); it != m_prices.constEnd(); ++it)
        prices.insert(it.key(), QString::number(it.value(), 'g', 17));
    QJsonObject cache;
    cache.insert(QStringLiteral("balances"), balances);
    cache.insert(QStringLiteral("prices"), prices);
    cache.insert(QStringLiteral("currency"), m_currency);
    cache.insert(QStringLiteral("lastRefresh"), QString::number(m_lastRefresh));
    QJsonObject data;
    data.insert(QStringLiteral("addresses"), list);
    data.insert(QStringLiteral("cache"), cache);
    m_vault->setData(data);
    return m_vault->save() == Vault::NoError;
}

int AddressTracker::indexOf(const Chain *chain, const QString &address) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).chain == chain && m_entries.at(i).address == address)
            return i;
    }
    return -1;
}

QString AddressTracker::addressProblem(const QString &chainId, const QString &input) const
{
    const Chain *chain = Chain::byId(chainId);
    if (!chain)
        return tr("Unknown blockchain");
    const QString address = chain->normalizeAddress(input);
    if (!chain->isValidAddress(address))
        return tr("Not a valid %1 address (mainnet only)").arg(chain->name());
    if (indexOf(chain, address) >= 0)
        return tr("This address is already in the list");
    return QString();
}

QString AddressTracker::addAddress(const QString &chainId, const QString &input, const QString &label)
{
    if (m_demo)
        return tr("Not available in demo mode");
    if (!unlocked())
        return tr("The app is locked");
    const QString problem = addressProblem(chainId, input);
    if (!problem.isEmpty())
        return problem;
    Entry e;
    e.chain = Chain::byId(chainId);
    e.address = e.chain->normalizeAddress(input);
    e.label = label.simplified();
    m_entries.append(e);
    if (!persist()) {
        m_entries.removeLast();
        return tr("Could not save the addresses");
    }
    emit entriesChanged();
    if (!m_prices.contains(e.chain->id())) {
        Job priceJob;
        priceJob.chain = e.chain;
        priceJob.currency = m_currency;
        enqueue(priceJob);
    }
    Job job;
    job.chain = e.chain;
    job.address = e.address;
    enqueue(job);
    m_entries[m_entries.size() - 1].state = Loading;
    emit entriesChanged();
    return QString();
}

void AddressTracker::setLabel(int index, const QString &label)
{
    if (!unlocked() || index < 0 || index >= m_entries.size())
        return;
    const QString previous = m_entries[index].label;
    m_entries[index].label = label.simplified();
    if (!persist())
        m_entries[index].label = previous;
    emit entriesChanged();
}

void AddressTracker::removeAt(int index)
{
    if (!unlocked() || index < 0 || index >= m_entries.size())
        return;
    const Entry removed = m_entries.takeAt(index);
    for (int i = m_jobs.size() - 1; i >= 0; --i) {
        if (m_jobs.at(i).chain == removed.chain && m_jobs.at(i).address == removed.address)
            m_jobs.removeAt(i);
    }
    if (!persist()) {
        m_entries.insert(index, removed);
        emit entriesChanged();
        return;
    }
    emit entriesChanged();
}

// ---- settings: API base --------------------------------------------------------------

QString AddressTracker::baseUrl(const QString &chainId) const
{
    return m_settings.value(QStringLiteral("baseUrl/") + chainId).toString();
}

QString AddressTracker::defaultBaseUrl(const QString &chainId) const
{
    const Chain *chain = Chain::byId(chainId);
    return chain ? chain->defaultBase() : QString();
}

void AddressTracker::loadProxy()
{
    m_proxy.enabled = m_settings.value(QStringLiteral("proxy/enabled"), false).toBool();
    m_proxy.type = m_settings.value(QStringLiteral("proxy/type"), QStringLiteral("socks5")).toString();
    m_proxy.host = m_settings.value(QStringLiteral("proxy/host")).toString();
    m_proxy.port = m_settings.value(QStringLiteral("proxy/port"), 0).toInt();
    // an invalid saved proxy stays enabled: requests are refused, never sent directly
}

bool AddressTracker::proxyInvalid() const
{
    return Privacy::checkProxy(m_proxy) != Privacy::ProxyProblem::None;
}

QString AddressTracker::settingsProblem(const QString &chainId, const QString &baseText, bool proxyEnabled,
                                        const QString &proxyType, const QString &proxyHost,
                                        const QString &proxyPort) const
{
    if (!Chain::byId(chainId))
        return tr("Unknown blockchain");
    Privacy::ProxySettings proxy;
    proxy.enabled = proxyEnabled;
    proxy.type = proxyType;
    proxy.host = proxyHost.trimmed();
    bool portOk = false;
    proxy.port = proxyPort.trimmed().toInt(&portOk);
    if (proxyEnabled && !portOk)
        proxy.port = 0;
    switch (Privacy::checkProxy(proxy)) {
    case Privacy::ProxyProblem::BadType: return tr("Unknown proxy type");
    case Privacy::ProxyProblem::BadHost: return tr("Enter the proxy host name or IP address");
    case Privacy::ProxyProblem::BadPort: return tr("Enter a proxy port from 1 to 65535");
    case Privacy::ProxyProblem::None: break;
    }
    if (!baseText.trimmed().isEmpty()) {
        QString normalized;
        if (!Esplora::normalizeBaseUrl(baseText, &normalized))
            return tr("Enter an http:// or https:// address");
        if (!Privacy::baseAllowed(normalized, proxy))
            return tr("A .onion server needs a SOCKS5 proxy");
    }
    return QString();
}

QString AddressTracker::saveSettings(const QString &chainId, const QString &baseText, bool proxyEnabled,
                                     const QString &proxyType, const QString &proxyHost, const QString &proxyPort)
{
    const QString problem = settingsProblem(chainId, baseText, proxyEnabled, proxyType, proxyHost, proxyPort);
    if (!problem.isEmpty())
        return problem;
    const QString key = QStringLiteral("baseUrl/") + chainId;
    QString normalized;
    if (Esplora::normalizeBaseUrl(baseText, &normalized))
        m_settings.setValue(key, normalized);
    else
        m_settings.remove(key);
    m_proxy.enabled = proxyEnabled;
    m_proxy.type = proxyType;
    m_proxy.host = proxyHost.trimmed();
    m_proxy.port = proxyPort.trimmed().toInt();
    m_settings.setValue(QStringLiteral("proxy/enabled"), m_proxy.enabled);
    m_settings.setValue(QStringLiteral("proxy/type"), m_proxy.type);
    m_settings.setValue(QStringLiteral("proxy/host"), m_proxy.host);
    m_settings.setValue(QStringLiteral("proxy/port"), m_proxy.port);
    m_settings.sync();
    return QString();
}

QString AddressTracker::effectiveBase(const Chain *chain) const
{
    const QString custom = baseUrl(chain->id());
    return custom.isEmpty() ? chain->defaultBase() : custom;
}

// ---- view data -----------------------------------------------------------------------

QVariantList AddressTracker::chains() const
{
    QVariantList list;
    const QList<const Chain *> all = Chain::all();
    for (const Chain *c : all) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), c->id());
        m.insert(QStringLiteral("name"), c->name());
        m.insert(QStringLiteral("symbol"), c->symbol());
        list.append(m);
    }
    return list;
}

QVariantMap AddressTracker::entryMap(const Entry &e, const QLocale &loc) const
{
    QVariantMap m;
    m.insert(QStringLiteral("chain"), e.chain->id());
    m.insert(QStringLiteral("symbol"), e.chain->symbol());
    m.insert(QStringLiteral("address"), e.address);
    m.insert(QStringLiteral("label"), e.label);
    m.insert(QStringLiteral("loading"), e.state == Loading);
    m.insert(QStringLiteral("failed"), e.state == Failed);
    m.insert(QStringLiteral("error"), e.error);
    QString confirmed, pending, fiat;
    if (e.state == Ok) {
        confirmed = Esplora::formatUnits(e.balance.confirmed, e.chain->decimals(), loc.decimalPoint());
        if (e.balance.pending != 0)
            pending = Esplora::formatUnits(e.balance.pending, e.chain->decimals(), loc.decimalPoint(), true);
        if (m_prices.contains(e.chain->id()))
            fiat = Currency::format(coins(e.balance.confirmed, e.chain->decimals()) * m_prices.value(e.chain->id()),
                                    m_currency, loc);
    }
    m.insert(QStringLiteral("confirmedText"), confirmed);
    m.insert(QStringLiteral("pendingText"), pending);
    m.insert(QStringLiteral("fiatText"), fiat);
    return m;
}

QVariantList AddressTracker::entries() const
{
    const QLocale loc;
    QVariantList list;
    for (const Entry &e : m_entries)
        list.append(entryMap(e, loc));
    return list;
}

QString AddressTracker::totalsText() const
{
    const QLocale loc;
    QStringList parts;
    const QList<const Chain *> all = Chain::all();
    for (const Chain *c : all) {
        qint64 sum = 0;
        bool any = false;
        for (const Entry &e : m_entries) {
            if (e.chain == c && e.state == Ok) {
                sum += e.balance.confirmed;
                any = true;
            }
        }
        if (any)
            parts << Esplora::formatUnits(sum, c->decimals(), loc.decimalPoint()) + QLatin1Char(' ') + c->symbol();
    }
    return parts.join(QStringLiteral(" + "));
}

QString AddressTracker::totalFiatText() const
{
    double total = 0;
    bool any = false;
    for (const Entry &e : m_entries) {
        if (e.state != Ok)
            continue;
        if (!m_prices.contains(e.chain->id()))
            return QString();
        total += coins(e.balance.confirmed, e.chain->decimals()) * m_prices.value(e.chain->id());
        any = true;
    }
    return any ? Currency::format(total, m_currency) : QString();
}

int AddressTracker::incompleteCount() const
{
    int n = 0;
    for (const Entry &e : m_entries) {
        if (e.state != Ok)
            ++n;
    }
    return n;
}

QString AddressTracker::priceError() const
{
    for (auto it = m_priceErrors.constBegin(); it != m_priceErrors.constEnd(); ++it) {
        if (!it.value().isEmpty())
            return it.value();
    }
    return QString();
}

// ---- requests ------------------------------------------------------------------------

void AddressTracker::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void AddressTracker::refresh()
{
    if (m_demo || m_busy || !unlocked())
        return;
    m_anySuccess = false;
    const QList<const Chain *> all = Chain::all();
    for (const Chain *c : all) {
        bool used = false;
        for (const Entry &e : m_entries)
            used = used || e.chain == c;
        if (used) {
            Job job;
            job.chain = c;
            job.currency = m_currency;
            m_jobs.append(job);
        }
    }
    for (Entry &e : m_entries) {
        e.state = Loading;
        e.error.clear();
        Job job;
        job.chain = e.chain;
        job.address = e.address;
        m_jobs.append(job);
    }
    if (m_jobs.isEmpty())
        return;
    Privacy::shuffle(&m_jobs);          // the server should not learn the list order
    emit entriesChanged();
    if (!m_busy) {
        setBusy(true);
        scheduleNext(0);
    }
}

void AddressTracker::enqueue(const Job &job, bool front)
{
    if (front)
        m_jobs.prepend(job);
    else
        m_jobs.append(job);
    if (!m_busy) {
        setBusy(true);
        scheduleNext(0);
    }
}

void AddressTracker::scheduleNext(int delayMs)
{
    m_gap.start(delayMs);
}

void AddressTracker::processNext()
{
    if (m_reply)
        return;
    while (!m_jobs.isEmpty()) {
        m_job = m_jobs.takeFirst();
        if (m_job.address.isEmpty() || indexOf(m_job.chain, m_job.address) >= 0) {
            startRequest();
            return;
        }
    }
    if (m_anySuccess)
        m_lastRefresh = QDateTime::currentMSecsSinceEpoch();
    setBusy(false);
    emit entriesChanged();
    if (unlocked()) {
        persist();                      // keep the last known balances in the encrypted file
        rearm(!m_anySuccess);           // next background refresh counts from the end of this one
    }
}

void AddressTracker::startRequest()
{
    const QString base = m_job.retried ? m_job.chain->fallbackBase() : effectiveBase(m_job.chain);
    const bool isPrice = m_job.address.isEmpty();

    if (proxyInvalid()) {               // fail closed: never fall back to a direct connection
        Balance failed;
        failed.error = tr("Check the proxy settings");
        FiatPrice noPrice;
        noPrice.error = failed.error;
        finishJob(failed, noPrice, isPrice);
        scheduleNext(Privacy::randomDelayMs());
        return;
    }
    // fail closed: a .onion name must never reach a resolver or a non-SOCKS5 path
    if (!isPrice && !Privacy::baseAllowed(base, m_proxy)) {
        Balance failed;
        failed.error = tr("A .onion server needs a SOCKS5 proxy");
        finishJob(failed, FiatPrice(), false);
        scheduleNext(Privacy::randomDelayMs());
        return;
    }

    const QUrl url = isPrice ? m_job.chain->priceUrl(m_job.currency) : m_job.chain->balanceUrl(base, m_job.address);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(UserAgent));
    // a new manager per request: no shared connection, so every request has its own proxy
    // credentials (own Tor circuit) and nothing is reused between addresses
    QNetworkAccessManager *nam = new QNetworkAccessManager(this);
    nam->setProxy(Privacy::makeProxy(m_proxy));
    m_timedOut = false;
    m_reply = nam->get(req);
    m_timeout.start();
    QNetworkReply *reply = m_reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, nam]() {
        onFinished(reply);
        nam->deleteLater();
    });
}

static bool isProxyError(QNetworkReply::NetworkError e)
{
    return e == QNetworkReply::ProxyConnectionRefusedError || e == QNetworkReply::ProxyConnectionClosedError
        || e == QNetworkReply::ProxyNotFoundError || e == QNetworkReply::ProxyTimeoutError
        || e == QNetworkReply::ProxyAuthenticationRequiredError || e == QNetworkReply::UnknownProxyError;
}

void AddressTracker::onFinished(QNetworkReply *reply)
{
    m_timeout.stop();
    m_reply = nullptr;
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    const bool isPrice = m_job.address.isEmpty();
    const bool proxyFailure = m_proxy.enabled && status == 0 && isProxyError(reply->error());

    Privacy::Attempt attempt;
    attempt.httpStatus = status;
    attempt.proxyFailure = proxyFailure;
    attempt.customBase = !baseUrl(m_job.chain->id()).isEmpty();
    attempt.onionBase = Privacy::isOnionBase(effectiveBase(m_job.chain));
    attempt.alreadyRetried = m_job.retried;
    attempt.hasFallback = !isPrice && !m_job.chain->fallbackBase().isEmpty();
    if (Privacy::shouldRetryWithFallback(attempt)) {
        Job retry = m_job;
        retry.retried = true;
        m_jobs.prepend(retry);
        scheduleNext(Privacy::randomDelayMs());
        return;
    }

    Balance balance;
    FiatPrice price;
    if (status == 0) {
        QString why = m_timedOut ? tr("Request timed out") : reply->errorString();
        if (proxyFailure)
            why = tr("Proxy error: %1").arg(why);
        balance.error = price.error = why;
    } else if (isPrice) {
        if (status >= 200 && status < 300)
            price = m_job.chain->parsePrice(body);
        if (!price.ok && price.error.isEmpty())
            price.error = tr("HTTP error %1").arg(status);
    } else {
        balance = m_job.chain->parseBalance(body);
        if (status < 200 || status >= 300) {
            balance.ok = false;
            if (balance.error.isEmpty())
                balance.error = tr("HTTP error %1").arg(status);
        }
    }
    finishJob(balance, price, isPrice);
    scheduleNext(Privacy::randomDelayMs());
}

void AddressTracker::finishJob(const Balance &balance, const FiatPrice &price, bool isPrice)
{
    if (isPrice && m_job.currency != m_currency) {
        // asked for before the currency was switched: this price must not be shown
    } else if (isPrice) {
        if (price.ok) {
            m_prices.insert(m_job.chain->id(), price.perCoin);
            m_priceErrors.remove(m_job.chain->id());
            m_anySuccess = true;
        } else {
            m_priceErrors.insert(m_job.chain->id(), price.error);
        }
    } else {
        const int i = indexOf(m_job.chain, m_job.address);
        if (i >= 0) {
            Entry &e = m_entries[i];
            e.balance = balance;
            e.state = balance.ok ? Ok : Failed;
            e.error = balance.ok ? QString() : balance.error;
            if (balance.ok)
                m_anySuccess = true;
        }
    }
    emit entriesChanged();
}

// ---- transaction history -------------------------------------------------------------
// In memory only: nothing here is saved, logged or put into the settings.

void AddressTracker::clearHistory()
{
    ++m_histGeneration;
    m_histTimeout.stop();
    if (m_histReply) {
        QNetworkReply *r = m_histReply;
        m_histReply = nullptr;
        r->disconnect(this);
        r->abort();
        r->manager()->deleteLater();    // the finished handler that did this is disconnected
        r->deleteLater();
    }
    const bool had = m_histChain || !m_histTxs.isEmpty() || m_histBusy;
    m_histChain = nullptr;
    m_histAddress.clear();
    m_histTxs.clear();
    m_histTip = 0;
    m_histNext.clear();
    m_histError.clear();
    m_histBusy = false;
    if (had)
        emit historyChanged();
}

void AddressTracker::closeHistory()
{
    clearHistory();
}

void AddressTracker::openHistory(const QString &chainId, const QString &address)
{
    const Chain *chain = Chain::byId(chainId);
    if (!unlocked() || !chain || indexOf(chain, address) < 0)
        return;
    if (m_demo) {
        openDemoHistory(chain, address);
        return;
    }
    clearHistory();
    m_histChain = chain;
    m_histAddress = address;
    startHistory(true, QString(), false);
}

void AddressTracker::refreshHistory()
{
    if (m_demo || !m_histChain || m_histBusy)
        return;
    startHistory(true, QString(), false);
}

void AddressTracker::loadMoreHistory()
{
    if (m_demo || !m_histChain || m_histBusy || m_histNext.isEmpty())
        return;
    startHistory(false, m_histNext, true);
}

QString AddressTracker::txExplorerUrl(const QString &txid) const
{
    if (!m_histChain || m_proxy.enabled || !baseUrl(m_histChain->id()).isEmpty())
        return QString();
    return m_histChain->explorerTxUrl(txid);
}

void AddressTracker::startHistory(bool tip, const QString &cursor, bool append)
{
    m_histStep = HistoryStep();
    m_histStep.tip = tip;
    m_histStep.cursor = cursor;
    m_histStep.append = append;
    m_histBusy = true;
    m_histError.clear();
    emit historyChanged();
    sendHistoryRequest();
}

void AddressTracker::failHistory(const QString &error)
{
    m_histBusy = false;
    m_histError = error;
    emit historyChanged();
}

void AddressTracker::sendHistoryRequest()
{
    const Chain *chain = m_histChain;
    const QString base = m_histStep.retried ? chain->fallbackBase() : effectiveBase(chain);
    if (proxyInvalid()) {
        failHistory(tr("Check the proxy settings"));
        return;
    }
    if (!Privacy::baseAllowed(base, m_proxy)) {         // fail closed, as for balances
        failHistory(tr("A .onion server needs a SOCKS5 proxy"));
        return;
    }
    const QUrl url = m_histStep.tip ? chain->tipHeightUrl(base)
                                    : chain->transactionsUrl(base, m_histAddress, m_histStep.cursor);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(UserAgent));
    QNetworkAccessManager *nam = new QNetworkAccessManager(this);   // fresh proxy credentials per request
    nam->setProxy(Privacy::makeProxy(m_proxy));
    m_histTimedOut = false;
    m_histReply = nam->get(req);
    m_histTimeout.start();
    QNetworkReply *reply = m_histReply;
    const int generation = m_histGeneration;
    connect(reply, &QNetworkReply::finished, this, [this, reply, nam, generation]() {
        onHistoryFinished(reply, generation);
        nam->deleteLater();
    });
}

void AddressTracker::onHistoryFinished(QNetworkReply *reply, int generation)
{
    reply->deleteLater();
    if (generation != m_histGeneration || reply != m_histReply)
        return;
    m_histTimeout.stop();
    m_histReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    const bool proxyFailure = m_proxy.enabled && status == 0 && isProxyError(reply->error());

    Privacy::Attempt attempt;
    attempt.httpStatus = status;
    attempt.proxyFailure = proxyFailure;
    attempt.customBase = !baseUrl(m_histChain->id()).isEmpty();
    attempt.onionBase = Privacy::isOnionBase(effectiveBase(m_histChain));
    attempt.alreadyRetried = m_histStep.retried;
    attempt.hasFallback = !m_histChain->fallbackBase().isEmpty();
    if (Privacy::shouldRetryWithFallback(attempt)) {
        m_histStep.retried = true;
        QTimer::singleShot(Privacy::randomDelayMs(), this, [this, generation]() {
            if (generation == m_histGeneration)
                sendHistoryRequest();
        });
        return;
    }

    const bool httpOk = status >= 200 && status < 300;
    QString error;
    if (status == 0) {
        error = m_histTimedOut ? tr("Request timed out") : reply->errorString();
        if (proxyFailure)
            error = tr("Proxy error: %1").arg(error);
    }
    if (m_histStep.tip) {
        // an unknown tip only hides the confirmation counts; the history itself still loads
        qint64 height = 0;
        m_histTip = httpOk && m_histChain->parseTipHeight(body, &height) ? height : 0;
        if (status == 0 && proxyFailure) {             // the proxy is down: the next request would fail too
            failHistory(error);
            return;
        }
        m_histStep.tip = false;
        m_histStep.retried = false;
        emit historyChanged();
        QTimer::singleShot(Privacy::randomDelayMs(), this, [this, generation]() {
            if (generation == m_histGeneration)
                sendHistoryRequest();
        });
        return;
    }
    TransactionPage page;
    if (status != 0) {
        page = m_histChain->parseTransactions(body, m_histAddress);
        if (!httpOk) {
            page.ok = false;
            error = page.error.isEmpty() ? tr("HTTP error %1").arg(status) : page.error;
        } else if (!page.ok) {
            error = page.error;
        }
    }
    if (!page.ok) {
        failHistory(error);
        return;
    }
    if (m_histStep.append) {
        for (const Transaction &tx : page.txs) {
            bool known = false;
            for (const Transaction &old : m_histTxs)
                known = known || old.txid == tx.txid;
            if (!known)
                m_histTxs.append(tx);
        }
    } else {
        m_histTxs = page.txs;
    }
    m_histNext = page.nextCursor;
    m_histBusy = false;
    emit historyChanged();
}

QVariantList AddressTracker::historyTxs() const
{
    QVariantList list;
    if (!m_histChain)
        return list;
    const QLocale loc;
    const int decimals = m_histChain->decimals();
    const bool hasPrice = m_prices.contains(m_histChain->id());
    for (const Transaction &tx : m_histTxs) {
        QVariantMap m;
        m.insert(QStringLiteral("txid"), tx.txid);
        m.insert(QStringLiteral("shortTxid"), tx.txid.left(8) + QStringLiteral("…") + tx.txid.right(8));
        m.insert(QStringLiteral("amountText"), Esplora::formatUnits(tx.net, decimals, loc.decimalPoint(), true)
                                                + QLatin1Char(' ') + m_histChain->symbol());
        m.insert(QStringLiteral("received"), tx.net >= 0);
        QString fiat;
        if (hasPrice) {
            const double value = coins(tx.net, decimals) * m_prices.value(m_histChain->id());
            fiat = (tx.net < 0 ? QString(QChar(0x2212)) : tx.net > 0 ? QStringLiteral("+") : QString())
                 + Currency::format(qAbs(value), m_currency, loc);
        }
        m.insert(QStringLiteral("fiatText"), fiat);
        m.insert(QStringLiteral("confirmed"), tx.confirmed);
        m.insert(QStringLiteral("timeText"), tx.confirmed
                 ? loc.toString(QDateTime::fromMSecsSinceEpoch(tx.blockTime * 1000), QLocale::ShortFormat) : QString());
        m.insert(QStringLiteral("confirmations"), !tx.confirmed ? 0 : m_histTip > 0
                 ? int(qMin<qint64>(confirmationCount(true, tx.blockHeight, m_histTip), 1000000)) : -1);
        m.insert(QStringLiteral("feeText"), tx.net < 0 && tx.fee >= 0
                 ? Esplora::formatUnits(tx.fee, decimals, loc.decimalPoint()) + QLatin1Char(' ') + m_histChain->symbol()
                 : QString());
        list.append(m);
    }
    return list;
}
