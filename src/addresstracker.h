// harbour-crypto-address-tracker, GPL-3.0-or-later. The address list, its persistence and the
// sequential balance/price requests; exposed to QML as the context property "tracker".
#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QNetworkReply>
#include <QObject>
#include <QSettings>
#include <QTimer>
#include <QVariantList>
#include <functional>

#include "chain.h"
#include "privacy.h"
#include "refreshschedule.h"
#include "vault.h"

#include <memory>

class AddressTracker : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(QVariantList chains READ chains CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString totalsText READ totalsText NOTIFY entriesChanged)
    Q_PROPERTY(QString totalFiatText READ totalFiatText NOTIFY entriesChanged)
    Q_PROPERTY(int incompleteCount READ incompleteCount NOTIFY entriesChanged)
    Q_PROPERTY(qint64 lastRefresh READ lastRefresh NOTIFY entriesChanged)
    Q_PROPERTY(QString priceError READ priceError NOTIFY entriesChanged)
    Q_PROPERTY(bool unlocked READ unlocked NOTIFY unlockedChanged)
    Q_PROPERTY(bool walletExists READ walletExists NOTIFY walletExistsChanged)
    Q_PROPERTY(bool pinBusy READ pinBusy NOTIFY pinBusyChanged)
    Q_PROPERTY(int minPin READ minPin CONSTANT)
    Q_PROPERTY(int maxPin READ maxPin CONSTANT)
    Q_PROPERTY(QString currency READ currency NOTIFY currencyChanged)
    Q_PROPERTY(QVariantList currencies READ currencies CONSTANT)
    Q_PROPERTY(int refreshMinutes READ refreshMinutes NOTIFY refreshMinutesChanged)
    Q_PROPERTY(bool lockWhenLeaving READ lockWhenLeaving WRITE setLockWhenLeaving NOTIFY lockWhenLeavingChanged)

public:
    // dataDir "" means the app's data directory; tests pass a temporary one and a cheap scrypt
    explicit AddressTracker(const QString &dataDir = QString(), const Vault::Options &vaultOptions = Vault::Options(),
                            QObject *parent = nullptr);
    ~AddressTracker();

    bool unlocked() const { return m_vault->unlocked(); }
    bool walletExists() const { return m_vault->exists(); }
    bool pinBusy() const { return m_pinBusy; }
    int minPin() const { return Vault::MinPin; }
    int maxPin() const { return Vault::MaxPin; }
    QString currency() const { return m_currency; }
    QVariantList currencies() const;
    // switching drops every price and fetches the new ones; no value is ever shown with the other price
    Q_INVOKABLE void setCurrency(const QString &code);
    int refreshMinutes() const { return m_refreshMinutes; }
    // Off by default: the app then locks only when it ends or on Lock. On: it also locks as
    // soon as it is not the active application (a PIN check that ends later locks right away).
    bool lockWhenLeaving() const { return m_lockWhenLeaving; }
    void setLockWhenLeaving(bool enabled);
    Q_INVOKABLE void setAppActive(bool active);
    const RefreshSchedule &schedule() const { return m_schedule; }

    // PIN operations run scrypt on a worker thread; the answer comes as pinFinished(op, error, wait)
    // with op "unlock", "create" or "changePin" and error "" on success
    Q_INVOKABLE void unlock(const QString &pin);
    Q_INVOKABLE void createWallet(const QString &pin);
    Q_INVOKABLE void changePin(const QString &oldPin, const QString &newPin);
    Q_INVOKABLE void lock();                    // forgets key and data, stops all requests
    Q_INVOKABLE void resetWallet();             // "forgot PIN": deletes the file
    Q_INVOKABLE int waitSeconds() const { return m_vault->waitSeconds(); }
    Q_INVOKABLE void setRefreshMinutes(int minutes);        // 0 (off), 5, 15, 30 or 60
    // the timer fired (public so tests can drive it): refreshes only when unlocked and idle
    bool autoRefreshDue();

    QVariantList entries() const;
    QVariantList chains() const;
    bool busy() const { return m_busy; }
    QString totalsText() const;
    QString totalFiatText() const;
    int incompleteCount() const;
    qint64 lastRefresh() const { return m_lastRefresh; }
    QString priceError() const;

    // "" when the address can be added, otherwise the reason (translated)
    Q_INVOKABLE QString addressProblem(const QString &chainId, const QString &input) const;
    Q_INVOKABLE QString addAddress(const QString &chainId, const QString &input, const QString &label);
    Q_INVOKABLE void setLabel(int index, const QString &label);
    Q_INVOKABLE void removeAt(int index);
    Q_INVOKABLE void refresh();

    // custom API base per chain; "" means the built-in default. setBaseUrl returns an error
    // message, or "" when saved.
    Q_INVOKABLE QString baseUrl(const QString &chainId) const;
    Q_INVOKABLE QString defaultBaseUrl(const QString &chainId) const;
    // "" when the combination can be saved, otherwise the reason (translated)
    Q_INVOKABLE QString settingsProblem(const QString &chainId, const QString &baseText, bool proxyEnabled,
                                        const QString &proxyType, const QString &proxyHost, const QString &proxyPort) const;
    Q_INVOKABLE QString saveSettings(const QString &chainId, const QString &baseText, bool proxyEnabled,
                                     const QString &proxyType, const QString &proxyHost, const QString &proxyPort);
    Q_INVOKABLE bool proxyEnabled() const { return m_proxy.enabled; }
    Q_INVOKABLE QString proxyType() const { return m_proxy.type; }
    Q_INVOKABLE QString proxyHost() const { return m_proxy.host; }
    Q_INVOKABLE QString proxyPort() const { return m_proxy.port > 0 ? QString::number(m_proxy.port) : QString(); }
    Q_INVOKABLE QString onionPresetBase() const { return QString::fromLatin1(Privacy::OnionPresetBase); }

signals:
    void entriesChanged();
    void busyChanged();
    void unlockedChanged();
    void walletExistsChanged();
    void pinBusyChanged();
    void refreshMinutesChanged();
    void lockWhenLeavingChanged();
    void currencyChanged();
    void pinFinished(const QString &op, const QString &error, int wait);
    void pinWorkFinished(const QString &op, int error, int wait);   // internal, worker thread

private slots:
    void finishPin(const QString &op, int error, int wait);

private:
    enum State { Idle, Loading, Ok, Failed };

    struct Entry {
        const Chain *chain = nullptr;
        QString address;
        QString label;
        State state = Idle;
        Balance balance;
        QString error;
    };

    struct Job {
        const Chain *chain = nullptr;
        QString address;          // empty: fetch the chain's fiat price
        QString currency;         // for a price job: the currency it was asked for
        bool retried = false;     // already tried the fallback base
    };

    int indexOf(const Chain *chain, const QString &address) const;
    void applyVaultData();
    bool persist();
    void rearm(bool afterFailure = false);
    
    void startPin(const QString &op, std::function<int()> work);
    void enqueue(const Job &job, bool front = false);
    void scheduleNext(int delayMs);
    void processNext();
    void startRequest();
    void onFinished(QNetworkReply *reply);
    void finishJob(const Balance &balance, const FiatPrice &price, bool isPrice);
    void setBusy(bool busy);
    QString effectiveBase(const Chain *chain) const;
    void loadProxy();

    std::unique_ptr<Vault> m_vault;
    RefreshSchedule m_schedule;
    int m_refreshMinutes = 15;
    bool m_pinBusy = false;
    bool m_lockAfterPin = false;
    bool m_lockWhenLeaving = false;
    bool m_appActive = true;
    QSettings m_settings;
    Privacy::ProxySettings m_proxy;
    QList<Entry> m_entries;
    QHash<QString, double> m_prices;          // chain id -> price in m_currency
    QString m_currency = QStringLiteral("EUR");
    QHash<QString, QString> m_priceErrors;
    QList<Job> m_jobs;
    Job m_job;
    QNetworkReply *m_reply = nullptr;
    QTimer m_timeout;
    QTimer m_gap;
    bool m_timedOut = false;
    bool m_busy = false;
    bool m_anySuccess = false;
    qint64 m_lastRefresh = 0;
};
