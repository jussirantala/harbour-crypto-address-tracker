// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include "kraken.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

namespace Kraken {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("Kraken", text);
}

} // namespace

QUrl tickerUrl(const QString &pair)
{
    QUrl url(QStringLiteral("https://api.kraken.com/0/public/Ticker"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("pair"), pair);
    url.setQuery(q);
    return url;
}

FiatPrice parseTicker(const QByteArray &body)
{
    FiatPrice r;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        r.error = tr("Unexpected response");
        return r;
    }
    const QJsonObject o = doc.object();
    const QJsonArray errors = o.value(QStringLiteral("error")).toArray();
    if (!errors.isEmpty()) {
        r.error = errors.first().toString();
        return r;
    }
    const QJsonObject result = o.value(QStringLiteral("result")).toObject();
    if (result.isEmpty()) {
        r.error = tr("Unexpected response");
        return r;
    }
    const QJsonArray last = result.begin()->toObject().value(QStringLiteral("c")).toArray();
    bool ok = false;
    const double price = last.isEmpty() ? 0 : last.first().toString().toDouble(&ok);
    if (!ok || !(price > 0)) {
        r.error = tr("Unexpected response");
        return r;
    }
    r.ok = true;
    r.perCoin = price;
    return r;
}

} // namespace Kraken
