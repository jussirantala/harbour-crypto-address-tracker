// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include "chain.h"

#include "bitcoinaddress.h"
#include "esplora.h"
#include "kraken.h"

namespace {

class BitcoinChain : public Chain
{
public:
    QString id() const override { return QStringLiteral("btc"); }
    QString name() const override { return QStringLiteral("Bitcoin"); }
    QString symbol() const override { return QStringLiteral("BTC"); }
    int decimals() const override { return 8; }

    QString normalizeAddress(const QString &input) const override { return BitcoinAddress::normalize(input); }
    bool isValidAddress(const QString &normalized) const override { return BitcoinAddress::isValid(normalized); }

    QString defaultBase() const override { return QStringLiteral("https://mempool.space/api"); }
    QString fallbackBase() const override { return QStringLiteral("https://blockstream.info/api"); }
    QUrl balanceUrl(const QString &base, const QString &address) const override
    {
        return QUrl(Esplora::addressUrl(base, address));
    }
    Balance parseBalance(const QByteArray &body) const override { return Esplora::parseAddress(body); }

    QUrl transactionsUrl(const QString &base, const QString &address, const QString &cursor) const override
    {
        return QUrl(Esplora::transactionsUrl(base, address, cursor));
    }
    TransactionPage parseTransactions(const QByteArray &body, const QString &address) const override
    {
        return Esplora::parseTransactions(body, address);
    }
    QUrl tipHeightUrl(const QString &base) const override { return QUrl(base + QStringLiteral("/blocks/tip/height")); }
    bool parseTipHeight(const QByteArray &body, qint64 *height) const override { return Esplora::parseTipHeight(body, height); }
    QString explorerTxUrl(const QString &txid) const override { return QStringLiteral("https://mempool.space/tx/") + txid; }

    QUrl priceUrl(const QString &currency) const override
    {
        return Kraken::tickerUrl(QStringLiteral("XBT") + currency.toUpper());
    }
    FiatPrice parsePrice(const QByteArray &body) const override { return Kraken::parseTicker(body); }
};

} // namespace

const Chain *Chain::bitcoin()
{
    static const BitcoinChain chain;
    return &chain;
}

QList<const Chain *> Chain::all()
{
    return QList<const Chain *>() << bitcoin();
}

const Chain *Chain::byId(const QString &id)
{
    const QList<const Chain *> chains = all();
    for (const Chain *c : chains) {
        if (c->id() == id)
            return c;
    }
    return nullptr;
}
