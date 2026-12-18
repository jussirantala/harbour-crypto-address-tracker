// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include "esplora.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

namespace Esplora {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("Esplora", text);
}

// funded_txo_sum - spent_txo_sum of a stats object; false when a field is missing or not an integer
bool statsDelta(const QJsonObject &stats, qint64 *delta)
{
    const QJsonValue funded = stats.value(QStringLiteral("funded_txo_sum"));
    const QJsonValue spent = stats.value(QStringLiteral("spent_txo_sum"));
    if (!funded.isDouble() || !spent.isDouble())
        return false;
    const double f = funded.toDouble();
    const double s = spent.toDouble();
    if (f < 0 || s < 0 || f > 9e15 || s > 9e15 || f != qint64(f) || s != qint64(s))
        return false;
    *delta = qint64(f) - qint64(s);
    return true;
}

QString shortText(const QByteArray &body)
{
    QString text = QString::fromUtf8(body.left(300)).simplified();
    return text.left(120);
}

// a non-negative integer sat amount
bool satoshis(const QJsonValue &v, qint64 *out)
{
    if (!v.isDouble())
        return false;
    const double d = v.toDouble();
    if (d < 0 || d > 9e15 || d != qint64(d))
        return false;
    *out = qint64(d);
    return true;
}

bool isTxid(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}$"));
    return re.match(s).hasMatch();
}

bool parseTransaction(const QJsonObject &o, const QString &address, Transaction *tx)
{
    tx->txid = o.value(QStringLiteral("txid")).toString();
    if (!isTxid(tx->txid))
        return false;
    qint64 received = 0, sent = 0, outTotal = 0, inTotal = 0;
    bool allPrevouts = true;
    const QJsonValue vouts = o.value(QStringLiteral("vout"));
    const QJsonValue vins = o.value(QStringLiteral("vin"));
    if (!vouts.isArray() || !vins.isArray())
        return false;
    const QJsonArray voutArray = vouts.toArray();
    for (const QJsonValue &v : voutArray) {
        qint64 value = 0;
        if (!v.isObject() || !satoshis(v.toObject().value(QStringLiteral("value")), &value))
            return false;
        outTotal += value;
        if (v.toObject().value(QStringLiteral("scriptpubkey_address")).toString() == address)
            received += value;
    }
    const QJsonArray vinArray = vins.toArray();
    for (const QJsonValue &v : vinArray) {
        if (!v.isObject())
            return false;
        const QJsonValue prevout = v.toObject().value(QStringLiteral("prevout"));
        if (prevout.isNull() || prevout.isUndefined()) {      // coinbase: nothing is spent
            if (!v.toObject().value(QStringLiteral("is_coinbase")).toBool())
                allPrevouts = false;
            continue;
        }
        qint64 value = 0;
        if (!prevout.isObject() || !satoshis(prevout.toObject().value(QStringLiteral("value")), &value))
            return false;
        inTotal += value;
        if (prevout.toObject().value(QStringLiteral("scriptpubkey_address")).toString() == address)
            sent += value;
    }
    tx->net = received - sent;
    qint64 fee = 0;
    if (satoshis(o.value(QStringLiteral("fee")), &fee))
        tx->fee = fee;
    else if (allPrevouts && inTotal >= outTotal && !vinArray.isEmpty() && inTotal > 0)
        tx->fee = inTotal - outTotal;
    const QJsonObject status = o.value(QStringLiteral("status")).toObject();
    if (!status.value(QStringLiteral("confirmed")).isBool())
        return false;
    tx->confirmed = status.value(QStringLiteral("confirmed")).toBool();
    if (tx->confirmed) {
        qint64 height = 0, time = 0;
        if (!satoshis(status.value(QStringLiteral("block_height")), &height) || height <= 0
            || !satoshis(status.value(QStringLiteral("block_time")), &time))
            return false;
        tx->blockHeight = height;
        tx->blockTime = time;
    }
    return true;
}

} // namespace

TransactionPage parseTransactions(const QByteArray &body, const QString &address)
{
    TransactionPage page;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isArray()) {
        const QString text = shortText(body);
        const bool plainText = pe.error != QJsonParseError::NoError && !text.isEmpty();
        page.error = plainText ? text : tr("Unexpected response");
        return page;
    }
    int confirmedCount = 0;
    const QJsonArray array = doc.array();
    for (const QJsonValue &v : array) {
        Transaction tx;
        if (!v.isObject() || !parseTransaction(v.toObject(), address, &tx)) {
            page.error = tr("Unexpected response");
            page.txs.clear();
            return page;
        }
        if (tx.confirmed) {
            ++confirmedCount;
            page.nextCursor = tx.txid;
        }
        page.txs.append(tx);
    }
    if (confirmedCount < ChainPageSize)
        page.nextCursor.clear();
    page.ok = true;
    return page;
}

QString transactionsUrl(const QString &base, const QString &address, const QString &cursor)
{
    QString url = base + QStringLiteral("/address/") + address + QStringLiteral("/txs");
    if (!cursor.isEmpty())
        url += QStringLiteral("/chain/") + cursor;
    return url;
}

bool parseTipHeight(const QByteArray &body, qint64 *height)
{
    bool ok = false;
    const QByteArray text = body.trimmed();
    const qint64 h = text.toLongLong(&ok);
    if (!ok || h <= 0 || h > 100000000 || text.size() > 9)
        return false;
    *height = h;
    return true;
}

Balance parseAddress(const QByteArray &body)
{
    Balance r;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        const QString text = shortText(body);
        r.error = text.isEmpty() ? tr("Unexpected response") : text;
        return r;
    }
    const QJsonObject o = doc.object();
    qint64 confirmed = 0, pending = 0;
    if (!statsDelta(o.value(QStringLiteral("chain_stats")).toObject(), &confirmed)
        || !statsDelta(o.value(QStringLiteral("mempool_stats")).toObject(), &pending)) {
        r.error = tr("Unexpected response");
        return r;
    }
    r.ok = true;
    r.confirmed = confirmed;
    r.pending = pending;
    return r;
}

bool shouldFallback(int httpStatus)
{
    return httpStatus == 0 || httpStatus == 429 || httpStatus >= 500;
}

bool normalizeBaseUrl(const QString &input, QString *normalized)
{
    QString s = input.trimmed();
    while (s.endsWith(QLatin1Char('/')))
        s.chop(1);
    const QUrl url(s, QUrl::StrictMode);
    const QString scheme = url.scheme();
    if (!url.isValid() || (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        || url.host().isEmpty() || url.hasQuery() || url.hasFragment()
        || !url.userInfo().isEmpty())
        return false;
    *normalized = s;
    return true;
}

QString addressUrl(const QString &base, const QString &address)
{
    return base + QStringLiteral("/address/") + address;
}

QString formatUnits(qint64 units, int decimals, QChar decimalPoint, bool withSign)
{
    quint64 scale = 1;
    for (int i = 0; i < decimals; ++i)
        scale *= 10;
    const bool negative = units < 0;
    const quint64 magnitude = negative ? quint64(0) - quint64(units) : quint64(units);
    QString text = QString::number(magnitude / scale);
    if (decimals > 0)
        text += decimalPoint + QStringLiteral("%1").arg(magnitude % scale, decimals, 10, QLatin1Char('0'));
    if (negative)
        return QChar(0x2212) + text;
    return withSign && units > 0 ? QLatin1Char('+') + text : text;
}

} // namespace Esplora
