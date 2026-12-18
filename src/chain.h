// harbour-crypto-address-tracker, GPL-3.0-or-later. What a blockchain must provide: address
// validation, how to fetch a balance and which fiat price pair to use. Bitcoin is the only
// implementation (bitcoinchain.cpp); a chain is selected by its id, stored with each address.
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>
#include <QtGlobal>

struct Balance {
    bool ok = false;
    qint64 confirmed = 0;     // base units (sats): chain_stats funded - spent
    qint64 pending = 0;       // base units: mempool_stats funded - spent, may be negative
    QString error;            // set when !ok: the server's text for a 4xx, or a generic message
};

// One transaction's effect on one address. In memory only, never saved or logged.
struct Transaction {
    QString txid;
    qint64 net = 0;           // base units: received (outputs to the address) - sent (inputs from it)
    qint64 fee = -1;          // base units; -1 when the server did not say
    bool confirmed = false;
    qint64 blockHeight = 0;   // when confirmed
    qint64 blockTime = 0;     // when confirmed: seconds since the epoch
};

struct TransactionPage {
    bool ok = false;
    QList<Transaction> txs;   // unconfirmed ones first, then newest to oldest
    QString nextCursor;       // empty: no more pages; else the argument for the next transactionsUrl
    QString error;
};

// Confirmations of a transaction in block blockHeight when the chain's tip is at tipHeight
// (a transaction in the tip block has 1); 0 when unconfirmed or the tip is unknown or older.
inline qint64 confirmationCount(bool confirmed, qint64 blockHeight, qint64 tipHeight)
{
    return confirmed && blockHeight > 0 && tipHeight >= blockHeight ? tipHeight - blockHeight + 1 : 0;
}

struct FiatPrice {
    bool ok = false;
    double perCoin = 0;      // in the requested currency
    QString error;
};

class Chain
{
public:
    virtual ~Chain() {}

    virtual QString id() const = 0;            // stored in settings, e.g. "btc"
    virtual QString name() const = 0;          // "Bitcoin"
    virtual QString symbol() const = 0;        // "BTC"
    virtual int decimals() const = 0;          // 8: base units per coin = 10^decimals

    // trimmed, pasted-URI prefix removed, case-normalized where the format allows it
    virtual QString normalizeAddress(const QString &input) const = 0;
    virtual bool isValidAddress(const QString &normalized) const = 0;

    // API base used by default, and the one tried once after a transient failure
    // (empty: no fallback). A user-set base URL never falls back to a third party.
    virtual QString defaultBase() const = 0;
    virtual QString fallbackBase() const = 0;
    virtual QUrl balanceUrl(const QString &base, const QString &address) const = 0;
    virtual Balance parseBalance(const QByteArray &body) const = 0;

    // history: the first page is cursor "", later ones use TransactionPage::nextCursor
    virtual QUrl transactionsUrl(const QString &base, const QString &address, const QString &cursor) const = 0;
    virtual TransactionPage parseTransactions(const QByteArray &body, const QString &address) const = 0;
    virtual QUrl tipHeightUrl(const QString &base) const = 0;
    virtual bool parseTipHeight(const QByteArray &body, qint64 *height) const = 0;
    // block explorer page of a transaction; only for the built-in default server (empty: none)
    virtual QString explorerTxUrl(const QString &txid) const = 0;

    // price of one coin in a fiat currency code from Currency::codes(), e.g. "EUR"
    virtual QUrl priceUrl(const QString &currency) const = 0;
    virtual FiatPrice parsePrice(const QByteArray &body) const = 0;

    static QList<const Chain *> all();
    static const Chain *byId(const QString &id);   // nullptr when unknown
    static const Chain *bitcoin();
};
