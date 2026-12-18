// harbour-crypto-address-tracker, GPL-3.0-or-later. Parsing for the Esplora address API
// (Bitcoin) and helpers shared by all chains; no network access in here.
#pragma once

#include <QByteArray>
#include <QChar>
#include <QString>
#include <QtGlobal>

#include "chain.h"

namespace Esplora {

// body of GET {base}/address/{addr}. A non-JSON body (Esplora answers HTTP 400 with plain
// text such as "Invalid Bitcoin address") gives ok == false with that text as the error.
Balance parseAddress(const QByteArray &body);

// body of GET {base}/address/{addr}/txs and .../txs/chain/{txid}: the net effect of every
// transaction on `address` in integer sats (outputs to it minus the prevouts it spent; a
// coinbase input has none). Any malformed transaction makes the whole page an error.
// nextCursor is the last confirmed txid of a full page (ChainPageSize confirmed), else empty.
const int ChainPageSize = 25;
TransactionPage parseTransactions(const QByteArray &body, const QString &address);
QString transactionsUrl(const QString &base, const QString &address, const QString &cursor);

// body of GET {base}/blocks/tip/height: a plain decimal number
bool parseTipHeight(const QByteArray &body, qint64 *height);

// Retry once with the fallback server? httpStatus is 0 when no HTTP response arrived
// (network error, timeout). True for that, for 429 and for 5xx; not for other 4xx.
bool shouldFallback(int httpStatus);

// Accepts only http(s) URLs with a host and no query or fragment; strips trailing slashes.
// Empty input is not valid here (the caller treats it as "use the default").
bool normalizeBaseUrl(const QString &input, QString *normalized);

QString addressUrl(const QString &base, const QString &address);

// Amount from integer base units (sats), fixed decimals, no floating point:
// formatUnits(123456, 8) -> "0.00123456". withSign adds "+" to positive values
// (negative values always get a minus sign).
QString formatUnits(qint64 units, int decimals, QChar decimalPoint = QLatin1Char('.'), bool withSign = false);

} // namespace Esplora
