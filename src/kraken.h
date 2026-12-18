// harbour-crypto-address-tracker, GPL-3.0-or-later. Kraken public ticker (fiat price).
#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

#include "chain.h"

namespace Kraken {

// https://api.kraken.com/0/public/Ticker?pair=<pair>, e.g. "XBTEUR" or "XBTUSD"
QUrl tickerUrl(const QString &pair);

// last trade price c[0] (a string) of the first entry under "result" (its key, such as
// XXBTZEUR or XXBTZUSD, differs from the requested pair name)
FiatPrice parseTicker(const QByteArray &body);

} // namespace Kraken
