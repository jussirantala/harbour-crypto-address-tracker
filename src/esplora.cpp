// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include "esplora.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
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

} // namespace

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
