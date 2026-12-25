// harbour-crypto-address-tracker, GPL-3.0-or-later. Offline unit tests.
#include <QtTest>

#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "../src/addresstracker.h"
#include "../src/bitcoinaddress.h"
#include "../src/crypto.h"
#include "../src/currency.h"
#include "../src/refreshschedule.h"
#include "../src/vault.h"
#include "../src/chain.h"
#include "../src/esplora.h"
#include "../src/kraken.h"
#include "../src/privacy.h"

namespace {

QString g_configHome;
const QString GenesisAddress = QStringLiteral("1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa");

// scrypt at a tenth of a percent of the real cost: only tests use this
Vault::Options cheapOptions(std::function<double()> clock = std::function<double()>())
{
    Vault::Options o;
    o.scryptN = 1u << 10;
    o.minN = 1u << 10;
    o.clock = clock;
    return o;
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// a PIN operation of the tracker (worker thread), waited for; returns the error code
QString runPin(AddressTracker &t, const QString &op, const QString &a, const QString &b = QString())
{
    QSignalSpy spy(&t, &AddressTracker::pinFinished);
    if (op == QLatin1String("create")) t.createWallet(a);
    else if (op == QLatin1String("unlock")) t.unlock(a);
    else t.changePin(a, b);
    if (spy.isEmpty() && !spy.wait(20000))
        return QStringLiteral("timeout");
    return spy.first().at(1).toString();
}

void freshSettings()
{
    QDir(g_configHome).removeRecursively();
    QDir().mkpath(g_configHome);
}

const QString Me = QStringLiteral("bc1qme");
const QString Other = QStringLiteral("bc1qother");

QString txidOf(int n) { return QStringLiteral("%1").arg(n, 64, 16, QLatin1Char('0')); }

// an Esplora transaction as JSON text; ins/outs are {address, sats}, an empty input address with
// sats < 0 means a coinbase input (no prevout)
struct Io { QString address; qint64 sats; };
QByteArray txJson(int n, const QList<Io> &ins, const QList<Io> &outs, bool confirmed, qint64 height = 800000,
                  qint64 time = 1700000000, qint64 fee = -1)
{
    QJsonArray vin, vout;
    for (const Io &i : ins) {
        QJsonObject o;
        if (i.sats < 0) {
            o.insert(QStringLiteral("is_coinbase"), true);
            o.insert(QStringLiteral("prevout"), QJsonValue::Null);
        } else {
            QJsonObject p;
            p.insert(QStringLiteral("scriptpubkey_address"), i.address);
            p.insert(QStringLiteral("value"), double(i.sats));
            o.insert(QStringLiteral("prevout"), p);
        }
        vin.append(o);
    }
    for (const Io &i : outs) {
        QJsonObject o;
        o.insert(QStringLiteral("scriptpubkey_address"), i.address);
        o.insert(QStringLiteral("value"), double(i.sats));
        vout.append(o);
    }
    QJsonObject status;
    status.insert(QStringLiteral("confirmed"), confirmed);
    if (confirmed) {
        status.insert(QStringLiteral("block_height"), double(height));
        status.insert(QStringLiteral("block_time"), double(time));
    }
    QJsonObject tx;
    tx.insert(QStringLiteral("txid"), txidOf(n));
    tx.insert(QStringLiteral("vin"), vin);
    tx.insert(QStringLiteral("vout"), vout);
    tx.insert(QStringLiteral("status"), status);
    if (fee >= 0)
        tx.insert(QStringLiteral("fee"), double(fee));
    return QJsonDocument(tx).toJson(QJsonDocument::Compact);
}

QByteArray txArray(const QList<QByteArray> &txs)
{
    return "[" + txs.join(",") + "]";
}

} // namespace

class TestTracker : public QObject
{
    Q_OBJECT

private slots:
    // ---- address validation -------------------------------------------------------------

    void validAddresses_data()
    {
        QTest::addColumn<QString>("address");
        // base58check: P2PKH and P2SH
        QTest::newRow("genesis p2pkh") << "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa";
        QTest::newRow("p2pkh") << "1BvBMSEYstWetqTFn5Au4m4GFg7xJaNVN2";
        QTest::newRow("p2sh") << "3J98t1WpEZ73CNmQviecrnyiWrnqRhWNLy";
        // BIP173
        QTest::newRow("bip173 p2wpkh upper") << "BC1QW508D6QEJXTDG4Y5R3ZARVARY0C5XW7KV8F3T4";
        QTest::newRow("bip173 p2wpkh") << "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4";
        QTest::newRow("p2wpkh 32-byte program (p2wsh)") << "bc1qrp33g0q5c5txsp9arysrx4k6zdkfs4nce4xj0gdcccefvpysxf3qccfmv3";
        // BIP350 / BIP86 taproot
        QTest::newRow("bip350 p2tr") << "bc1p0xlxvlhemja6c4dqv22uapctqupfhlxm9h8z3k2e72q4k9hcz7vqzk5jj0";
        QTest::newRow("bip86 p2tr") << "bc1p5cyxnuxmeuwuvkwfem96lqzszd02n6xdcjrs20cac6yqjjwudpxqkedrcr";
    }

    void validAddresses()
    {
        QFETCH(QString, address);
        QVERIFY(BitcoinAddress::isValid(BitcoinAddress::normalize(address)));
    }

    void invalidAddresses_data()
    {
        QTest::addColumn<QString>("address");
        QTest::newRow("empty") << "";
        QTest::newRow("junk") << "hello";
        QTest::newRow("bech32 bad checksum (mistyped)") << "bc1q03hh9n3pywgqhqsnyuxjfhsf7l3qygs6l2g9xh";
        QTest::newRow("base58 bad checksum") << "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNb";
        QTest::newRow("base58 bad char 0") << "1A1zP1eP5QGefi2DMPTfTL5SLmv7Divf0a";
        QTest::newRow("base58 too short") << "1A1zP1eP5QGefi2DMPTfTL5SLmv7Div";
        QTest::newRow("base58 testnet p2pkh") << "mipcBbFg9gMiCh81Kj8tqqdgoZub1ZJRfn";
        QTest::newRow("base58 testnet p2sh") << "2MzQwSSnBHWHqSAqtTVQ6v47XtaisrJa1Vc";
        // BIP173 invalid
        QTest::newRow("bip173 bad hrp") << "tc1qw508d6qejxtdg4y5r3zarvary0c5xw7kg3g4ty";
        QTest::newRow("bip173 bad checksum") << "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t5";
        QTest::newRow("bip173 witness v3") << "BC13W508D6QEJXTDG4Y5R3ZARVARY0C5XW7KN40WF2";
        QTest::newRow("bip173 short program") << "bc1rw5uspcuh";
        QTest::newRow("bip173 program 41 bytes")
            << "bc10w508d6qejxtdg4y5r3zarvary0c5xw7kw508d6qejxtdg4y5r3zarvary0c5xw7kw5rljs90";
        QTest::newRow("bip173 v0 program 16 bytes") << "BC1QR508D6QEJXTDG4Y5R3ZARVARYV98GJ9P";
        QTest::newRow("bip173 mixed case") << "Bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4";
        QTest::newRow("bip173 zero padding > 4 bits") << "bc1zw508d6qejxtdg4y5r3zarvaryvqyzf3du";
        QTest::newRow("bip173 empty data") << "bc1gmk9yu";
        QTest::newRow("bip173 testnet") << "tb1qw508d6qejxtdg4y5r3zarvary0c5xw7kxpjzsx";
        // BIP350 invalid
        QTest::newRow("bip350 v1 with bech32") << "bc1p0xlxvlhemja6c4dqv22uapctqupfhlxm9h8z3k2e72q4k9hcz7vqh2y7hd";
        QTest::newRow("bip350 v0 with bech32m") << "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kemeawh";
        QTest::newRow("bip350 bad char o") << "bc1p38j9r5y49hruaue7wxjce0updqjuyyx0kh56v8s25huc6995vvpql3jow4";
        QTest::newRow("bip350 v17") << "BC130XLXVLHEMJA6C4DQV22UAPCTQUPFHLXM9H8Z3K2E72Q4K9HCZ7VQ7ZWS8R";
        QTest::newRow("bip350 short program") << "bc1pw5dgrnzv";
        QTest::newRow("bip350 long program")
            << "bc1p0xlxvlhemja6c4dqv22uapctqupfhlxm9h8z3k2e72q4k9hcz7v8n0nx0muaewav253zgeav";
        QTest::newRow("bip350 testnet") << "tb1pqqqqp399et2xygdj5xreqhjjvcmzhxw4aywxecjdzew6hylgvsesf3hn0c";
    }

    void invalidAddresses()
    {
        QFETCH(QString, address);
        QVERIFY(!BitcoinAddress::isValid(BitcoinAddress::normalize(address)));
        QVERIFY(!BitcoinAddress::isValid(address));
    }

    void normalizeAddress()
    {
        QCOMPARE(BitcoinAddress::normalize(QStringLiteral("  1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\n")),
                 QStringLiteral("1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa"));
        QCOMPARE(BitcoinAddress::normalize(QStringLiteral("bitcoin:BC1QW508D6QEJXTDG4Y5R3ZARVARY0C5XW7KV8F3T4?amount=1")),
                 QStringLiteral("bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4"));
        // base58 is case-sensitive: never touched
        QCOMPARE(BitcoinAddress::normalize(QStringLiteral("1a1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa")),
                 QStringLiteral("1a1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa"));
        QCOMPARE(BitcoinAddress::check(QString()), BitcoinAddress::Check::Empty);
    }

    // ---- formatting -----------------------------------------------------------------------

    void formatUnits()
    {
        QCOMPARE(Esplora::formatUnits(0, 8), QStringLiteral("0.00000000"));
        QCOMPARE(Esplora::formatUnits(1, 8), QStringLiteral("0.00000001"));
        QCOMPARE(Esplora::formatUnits(123456789, 8), QStringLiteral("1.23456789"));
        QCOMPARE(Esplora::formatUnits(100000000, 8), QStringLiteral("1.00000000"));
        QCOMPARE(Esplora::formatUnits(Q_INT64_C(2100000000000000), 8), QStringLiteral("21000000.00000000"));
        QCOMPARE(Esplora::formatUnits(-1, 8), QString(QChar(0x2212)) + QStringLiteral("0.00000001"));
        QCOMPARE(Esplora::formatUnits(-150000000, 8), QString(QChar(0x2212)) + QStringLiteral("1.50000000"));
        QCOMPARE(Esplora::formatUnits(12345, 8, QLatin1Char(',')), QStringLiteral("0,00012345"));
        QCOMPARE(Esplora::formatUnits(5, 8, QLatin1Char('.'), true), QStringLiteral("+0.00000005"));
        QCOMPARE(Esplora::formatUnits(0, 8, QLatin1Char('.'), true), QStringLiteral("0.00000000"));
        QCOMPARE(Esplora::formatUnits(-5, 8, QLatin1Char('.'), true), QString(QChar(0x2212)) + QStringLiteral("0.00000005"));
        QCOMPARE(Esplora::formatUnits(42, 0), QStringLiteral("42"));
        QVERIFY(Esplora::formatUnits(std::numeric_limits<qint64>::min(), 8).startsWith(QChar(0x2212)));
    }

    // ---- Esplora ---------------------------------------------------------------------------

    void esploraBalance()
    {
        const QByteArray body =
            "{\"address\":\"bc1q03hh9n3pywgqhqsnyuxjfhsf7l3qygs6l2g9xh\","
            "\"chain_stats\":{\"funded_txo_count\":3,\"funded_txo_sum\":150000,\"spent_txo_count\":1,"
            "\"spent_txo_sum\":50000,\"tx_count\":4},"
            "\"mempool_stats\":{\"funded_txo_count\":0,\"funded_txo_sum\":0,\"spent_txo_count\":0,"
            "\"spent_txo_sum\":0,\"tx_count\":0}}";
        const Balance b = Esplora::parseAddress(body);
        QVERIFY(b.ok);
        QCOMPARE(b.confirmed, qint64(100000));
        QCOMPARE(b.pending, qint64(0));
    }

    void esploraNegativeMempoolDelta()
    {
        const QByteArray body =
            "{\"chain_stats\":{\"funded_txo_sum\":2100000000000000,\"spent_txo_sum\":1000},"
            "\"mempool_stats\":{\"funded_txo_sum\":500,\"spent_txo_sum\":30000}}";
        const Balance b = Esplora::parseAddress(body);
        QVERIFY(b.ok);
        QCOMPARE(b.confirmed, Q_INT64_C(2100000000000000) - 1000);
        QCOMPARE(b.pending, qint64(-29500));
    }

    void esploraHttp400TextBody()
    {
        const Balance b = Esplora::parseAddress("Invalid Bitcoin address\n");
        QVERIFY(!b.ok);
        QCOMPARE(b.error, QStringLiteral("Invalid Bitcoin address"));
    }

    void esploraBadBodies()
    {
        QVERIFY(!Esplora::parseAddress("").ok);
        QVERIFY(!Esplora::parseAddress("[]").ok);
        QVERIFY(!Esplora::parseAddress("{}").ok);
        QVERIFY(!Esplora::parseAddress("{\"chain_stats\":{\"funded_txo_sum\":1,\"spent_txo_sum\":0}}").ok);
        QVERIFY(!Esplora::parseAddress("{\"chain_stats\":{\"funded_txo_sum\":\"1\",\"spent_txo_sum\":0},"
                                       "\"mempool_stats\":{\"funded_txo_sum\":0,\"spent_txo_sum\":0}}").ok);
        QVERIFY(!Esplora::parseAddress("{\"chain_stats\":{\"funded_txo_sum\":1.5,\"spent_txo_sum\":0},"
                                       "\"mempool_stats\":{\"funded_txo_sum\":0,\"spent_txo_sum\":0}}").ok);
        QVERIFY(!Esplora::parseAddress("").error.isEmpty());
    }

    void fallbackDecision_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<bool>("fallback");
        QTest::newRow("no response (network error, timeout)") << 0 << true;
        QTest::newRow("429") << 429 << true;
        QTest::newRow("500") << 500 << true;
        QTest::newRow("502") << 502 << true;
        QTest::newRow("503") << 503 << true;
        QTest::newRow("200") << 200 << false;
        QTest::newRow("400 invalid address") << 400 << false;
        QTest::newRow("404") << 404 << false;
        QTest::newRow("403") << 403 << false;
    }

    void fallbackDecision()
    {
        QFETCH(int, status);
        QFETCH(bool, fallback);
        QCOMPARE(Esplora::shouldFallback(status), fallback);
    }

    void baseUrl()
    {
        QString out;
        QVERIFY(Esplora::normalizeBaseUrl(QStringLiteral(" http://192.168.1.5:3006/api/ "), &out));
        QCOMPARE(out, QStringLiteral("http://192.168.1.5:3006/api"));
        QVERIFY(Esplora::normalizeBaseUrl(QStringLiteral("https://mempool.example.org/api"), &out));
        QVERIFY(!Esplora::normalizeBaseUrl(QStringLiteral("ftp://example.org/api"), &out));
        QVERIFY(!Esplora::normalizeBaseUrl(QStringLiteral("example.org/api"), &out));
        QVERIFY(!Esplora::normalizeBaseUrl(QStringLiteral("https://"), &out));
        QVERIFY(!Esplora::normalizeBaseUrl(QStringLiteral("https://example.org/api?x=1"), &out));
        QVERIFY(!Esplora::normalizeBaseUrl(QStringLiteral("https://user:pw@example.org/api"), &out));
        QVERIFY(!Esplora::normalizeBaseUrl(QString(), &out));
    }

    // ---- Kraken ----------------------------------------------------------------------------

    void krakenTicker()
    {
        const QByteArray body =
            "{\"error\":[],\"result\":{\"XXBTZEUR\":{\"a\":[\"85000.10000\",\"1\",\"1.000\"],"
            "\"b\":[\"84999.90000\",\"1\",\"1.000\"],\"c\":[\"84999.90000\",\"0.00100000\"],"
            "\"v\":[\"100.1\",\"200.2\"]}}}";
        const FiatPrice p = Kraken::parseTicker(body);
        QVERIFY(p.ok);
        QCOMPARE(p.perCoin, 84999.9);
    }

    void krakenTickerErrors()
    {
        FiatPrice p = Kraken::parseTicker("{\"error\":[\"EQuery:Unknown asset pair\"]}");
        QVERIFY(!p.ok);
        QCOMPARE(p.error, QStringLiteral("EQuery:Unknown asset pair"));
        QVERIFY(!Kraken::parseTicker("not json").ok);
        QVERIFY(!Kraken::parseTicker("{\"error\":[],\"result\":{}}").ok);
        QVERIFY(!Kraken::parseTicker("{\"error\":[],\"result\":{\"X\":{\"c\":[]}}}").ok);
        QVERIFY(!Kraken::parseTicker("{\"error\":[],\"result\":{\"X\":{\"c\":[\"abc\",\"1\"]}}}").ok);
        QVERIFY(!Kraken::parseTicker("{\"error\":[],\"result\":{\"X\":{\"c\":[\"0\",\"1\"]}}}").ok);
    }

    void krakenUrl()
    {
        QCOMPARE(Kraken::tickerUrl(QStringLiteral("XBTEUR")).toString(),
                 QStringLiteral("https://api.kraken.com/0/public/Ticker?pair=XBTEUR"));
    }

    // ---- privacy: proxy, onion, credentials, fallback ----------------------------------

    void proxyValidation_data()
    {
        QTest::addColumn<bool>("enabled");
        QTest::addColumn<QString>("type");
        QTest::addColumn<QString>("host");
        QTest::addColumn<int>("port");
        QTest::addColumn<int>("problem");
        const int none = int(Privacy::ProxyProblem::None);
        QTest::newRow("tor preset") << true << "socks5" << "127.0.0.1" << 9050 << none;
        QTest::newRow("http host name") << true << "http" << "proxy.example.org" << 8080 << none;
        QTest::newRow("ipv6") << true << "socks5" << "::1" << 9050 << none;
        QTest::newRow("disabled ignores the rest") << false << "bogus" << "" << 0 << none;
        QTest::newRow("bad type") << true << "socks4" << "127.0.0.1" << 9050 << int(Privacy::ProxyProblem::BadType);
        QTest::newRow("empty host") << true << "socks5" << "" << 9050 << int(Privacy::ProxyProblem::BadHost);
        QTest::newRow("host with space") << true << "socks5" << "my host" << 9050 << int(Privacy::ProxyProblem::BadHost);
        QTest::newRow("host with scheme") << true << "http" << "http://proxy" << 8080 << int(Privacy::ProxyProblem::BadHost);
        QTest::newRow("host with slash") << true << "http" << "proxy/x" << 8080 << int(Privacy::ProxyProblem::BadHost);
        QTest::newRow("port 0") << true << "socks5" << "127.0.0.1" << 0 << int(Privacy::ProxyProblem::BadPort);
        QTest::newRow("port 65536") << true << "socks5" << "127.0.0.1" << 65536 << int(Privacy::ProxyProblem::BadPort);
        QTest::newRow("port negative") << true << "socks5" << "127.0.0.1" << -1 << int(Privacy::ProxyProblem::BadPort);
    }

    void proxyValidation()
    {
        QFETCH(bool, enabled);
        QFETCH(QString, type);
        QFETCH(QString, host);
        QFETCH(int, port);
        QFETCH(int, problem);
        Privacy::ProxySettings p;
        p.enabled = enabled;
        p.type = type;
        p.host = host;
        p.port = port;
        QCOMPARE(int(Privacy::checkProxy(p)), problem);
    }

    void onionNeedsSocks5()
    {
        const QString onion = QString::fromLatin1(Privacy::OnionPresetBase);
        QVERIFY(Privacy::isOnionBase(onion));
        QVERIFY(!Privacy::isOnionBase(QStringLiteral("https://mempool.space/api")));
        QString normalized;
        QVERIFY(Esplora::normalizeBaseUrl(onion, &normalized));
        Privacy::ProxySettings none;                       // no proxy
        Privacy::ProxySettings http;
        http.enabled = true; http.type = QStringLiteral("http"); http.host = QStringLiteral("127.0.0.1"); http.port = 8118;
        Privacy::ProxySettings socks;
        socks.enabled = true; socks.host = QStringLiteral("127.0.0.1"); socks.port = 9050;
        QVERIFY(!Privacy::baseAllowed(onion, none));
        QVERIFY(!Privacy::baseAllowed(onion, http));
        QVERIFY(Privacy::baseAllowed(onion, socks));
        socks.enabled = false;
        QVERIFY(!Privacy::baseAllowed(onion, socks));
        QVERIFY(Privacy::baseAllowed(QStringLiteral("https://mempool.space/api"), none));
        QVERIFY(!Privacy::baseAllowed(QStringLiteral("http://EXAMPLE.ONION/api"), none));
    }

    void credentialsAreUniquePerRequest()
    {
        QSet<QString> seen;
        Privacy::ProxySettings socks;
        socks.enabled = true; socks.host = QStringLiteral("127.0.0.1"); socks.port = 9050;
        for (int i = 0; i < 200; ++i) {
            const QNetworkProxy p = Privacy::makeProxy(socks);
            QCOMPARE(p.type(), QNetworkProxy::Socks5Proxy);
            QVERIFY(!p.user().isEmpty() && !p.password().isEmpty());
            QVERIFY(p.user().size() <= 255 && p.password().size() <= 255);
            QVERIFY(!seen.contains(p.user() + QLatin1Char(':') + p.password()));
            seen.insert(p.user() + QLatin1Char(':') + p.password());
        }
    }

    void proxyShape()
    {
        Privacy::ProxySettings p;
        QCOMPARE(Privacy::makeProxy(p).type(), QNetworkProxy::NoProxy);   // explicit: no system proxy
        p.enabled = true; p.host = QStringLiteral("127.0.0.1"); p.port = 9050;
        const QNetworkProxy socks = Privacy::makeProxy(p);
        QVERIFY(socks.capabilities() & QNetworkProxy::HostNameLookupCapability);   // remote DNS
        QCOMPARE(socks.hostName(), QStringLiteral("127.0.0.1"));
        QCOMPARE(int(socks.port()), 9050);
        p.type = QStringLiteral("http");
        const QNetworkProxy http = Privacy::makeProxy(p);
        QCOMPARE(http.type(), QNetworkProxy::HttpProxy);
        QVERIFY(http.user().isEmpty());
    }

    void noDirectFallback()
    {
        Privacy::Attempt a;
        a.hasFallback = true;
        a.httpStatus = 503;
        QVERIFY(Privacy::shouldRetryWithFallback(a));          // default server, transient
        a.httpStatus = 0;
        QVERIFY(Privacy::shouldRetryWithFallback(a));          // plain network error
        a.proxyFailure = true;
        QVERIFY(!Privacy::shouldRetryWithFallback(a));         // proxy unreachable: fail closed
        a.proxyFailure = false;
        a.alreadyRetried = true;
        QVERIFY(!Privacy::shouldRetryWithFallback(a));         // only once
        a.alreadyRetried = false;
        a.customBase = true;
        QVERIFY(!Privacy::shouldRetryWithFallback(a));         // user's server: never a third party
        a.customBase = false;
        a.onionBase = true;
        QVERIFY(!Privacy::shouldRetryWithFallback(a));
        a.onionBase = false;
        a.hasFallback = false;
        QVERIFY(!Privacy::shouldRetryWithFallback(a));
        a.hasFallback = true;
        a.httpStatus = 400;
        QVERIFY(!Privacy::shouldRetryWithFallback(a));
    }

    void timingAndOrder()
    {
        for (int i = 0; i < 500; ++i) {
            const int d = Privacy::randomDelayMs();
            QVERIFY(d >= 300 && d <= 1500);
        }
        QSet<int> delays;
        for (int i = 0; i < 50; ++i)
            delays.insert(Privacy::randomDelayMs());
        QVERIFY(delays.size() > 10);
        QList<int> list;
        for (int i = 0; i < 20; ++i)
            list << i;
        QList<int> shuffled = list;
        Privacy::shuffle(&shuffled);
        QList<int> sorted = shuffled;
        qSort(sorted);
        QCOMPARE(sorted, list);                                // same elements
        bool changed = false;
        for (int i = 0; i < 10 && !changed; ++i) {
            QList<int> again = list;
            Privacy::shuffle(&again);
            changed = again != list;
        }
        QVERIFY(changed);
    }

    // ---- currency ------------------------------------------------------------------------

    void krakenUsd()
    {
        const FiatPrice p = Kraken::parseTicker(
            "{\"error\":[],\"result\":{\"XXBTZUSD\":{\"a\":[\"44809.30000\",\"1\",\"1.000\"],"
            "\"c\":[\"44809.20000\",\"0.00010000\"]}}}");
        QVERIFY(p.ok);
        QCOMPARE(p.perCoin, 44809.2);
        const Chain *c = Chain::bitcoin();
        QCOMPARE(c->priceUrl(QStringLiteral("USD")).toString(), QStringLiteral("https://api.kraken.com/0/public/Ticker?pair=XBTUSD"));
        QCOMPARE(c->priceUrl(QStringLiteral("EUR")).toString(), QStringLiteral("https://api.kraken.com/0/public/Ticker?pair=XBTEUR"));
    }

    void currencyFormat()
    {
        const QLocale en(QLocale::English, QLocale::UnitedStates);
        QCOMPARE(Currency::format(1234.5, QStringLiteral("USD"), en), QStringLiteral("$1,234.50"));
        QCOMPARE(Currency::format(1234.5, QStringLiteral("EUR"), en), QStringLiteral("1,234.50 €"));
        QVERIFY(Currency::isSupported(QStringLiteral("USD")));
        QVERIFY(!Currency::isSupported(QStringLiteral("GBP")));
    }

    void currencySwitchDropsPrices()
    {
        freshSettings();
        QTemporaryDir dir;
        const QString file = dir.path() + QLatin1String("/addresses.json");
        {   // a vault whose cache holds a EUR price and one balance of 1.5 BTC
            Vault v(file, cheapOptions());
            QCOMPARE(v.create(QStringLiteral("1234")), Vault::NoError);
            QJsonObject entry{ { "chain", "btc" }, { "address", GenesisAddress }, { "label", "x" } };
            QJsonObject cache{ { "balances", QJsonObject{ { "btc:" + GenesisAddress, QJsonObject{ { "c", "150000000" }, { "p", "0" } } } } },
                               { "prices", QJsonObject{ { "btc", "50000" } } }, { "currency", "EUR" }, { "lastRefresh", "1700000000000" } };
            v.setData(QJsonObject{ { "addresses", QJsonArray{ entry } }, { "cache", cache } });
            QCOMPARE(v.save(), Vault::NoError);
        }
        AddressTracker t(dir.path(), cheapOptions());
        // fail closed against a closed local port: no request leaves the machine
        QCOMPARE(t.saveSettings(QStringLiteral("btc"), QString(), true, QStringLiteral("socks5"), QStringLiteral("127.0.0.1"), QStringLiteral("1")), QString());
        QCOMPARE(runPin(t, QStringLiteral("unlock"), QStringLiteral("1234")), QString());
        QCOMPARE(t.currency(), QStringLiteral("EUR"));
        QVERIFY(t.totalFiatText().contains(QStringLiteral("75")));       // 1.5 BTC * 50000, from the cache
        t.setCurrency(QStringLiteral("GBP"));                            // unsupported: ignored
        QCOMPARE(t.currency(), QStringLiteral("EUR"));
        QVERIFY(!t.totalFiatText().isEmpty());
        t.setCurrency(QStringLiteral("USD"));
        QCOMPARE(t.currency(), QStringLiteral("USD"));
        QVERIFY(t.totalFiatText().isEmpty());                           // the EUR price is gone at once
        QVERIFY(t.entries().first().toMap().value(QStringLiteral("fiatText")).toString().isEmpty());
        QVERIFY(t.busy());                                              // a USD price request was queued
        QTRY_VERIFY_WITH_TIMEOUT(!t.busy(), 20000);                     // it fails (proxy refused)
        QVERIFY(t.totalFiatText().isEmpty());                           // still nothing computed with another price
        t.lock();
        // the choice is a plain setting and survives a restart; the cached EUR price is not reused for USD
        AddressTracker t2(dir.path(), cheapOptions());
        QCOMPARE(t2.currency(), QStringLiteral("USD"));
        QCOMPARE(runPin(t2, QStringLiteral("unlock"), QStringLiteral("1234")), QString());
        QVERIFY(t2.totalFiatText().isEmpty());
        QVERIFY(!t2.totalsText().isEmpty());
        t2.lock();
    }

    // ---- crypto and vault ------------------------------------------------------------------

    void gcmRoundTripAndTamper()
    {
        QVERIFY(Crypto::available());
        QByteArray key, nonce, blob, plain;
        QVERIFY(Crypto::randomBytes(32, &key));
        QVERIFY(Crypto::randomBytes(12, &nonce));
        QVERIFY(Crypto::gcmEncrypt(key, nonce, "aad", "secret text", &blob));
        QCOMPARE(blob.size(), 11 + 16);
        QVERIFY(Crypto::gcmDecrypt(key, nonce, "aad", blob, &plain));
        QCOMPARE(plain, QByteArray("secret text"));
        QByteArray bad = blob;
        bad[0] = char(bad[0] ^ 1);
        QVERIFY(!Crypto::gcmDecrypt(key, nonce, "aad", bad, &plain));
        QVERIFY(plain.isEmpty());
        QVERIFY(!Crypto::gcmDecrypt(key, nonce, "other", blob, &plain));
        QByteArray scryptKey;
        QVERIFY(Crypto::scrypt("1234", QByteArray(16, 'x'), 1u << 10, 8, 1, &scryptKey));
        QCOMPARE(scryptKey.size(), 32);
    }

    void scryptKnownAnswer()
    {
        // RFC 7914 section 12, second vector (password "password", salt "NaCl", N=1024, r=8, p=16)
        // uses p=16; this one checks that p is honoured and results are deterministic
        QByteArray a, b;
        QVERIFY(Crypto::scrypt("password", "NaCl", 1024, 8, 16, &a));
        QVERIFY(Crypto::scrypt("password", "NaCl", 1024, 8, 16, &b));
        QCOMPARE(a, b);
        QCOMPARE(a.toHex().left(16), QByteArray("fdbabe1c9d347200"));      // RFC 7914: fd ba be 1c 9d 34 72 00 ...
        // the first 32 bytes of the RFC 7914 output (the key is 32 bytes), so the result does not depend on the OpenSSL version
        QCOMPARE(a.toHex(), QByteArray("fdbabe1c9d3472007856e7190d01e9fe7c6ad7cbc8237830e77376634b373162"));
    }

    void vaultFromEarlierBuildOpens()
    {
        // written by the 0.1.1 code built against OpenSSL 3 (Sailfish OS 5.2), PIN 246810, scrypt N=1024:
        // the file format and the key derivation must not change with the OpenSSL version
        const QByteArray file =
            "{\n"
            "    \"data\": \"Y5ibKuFFIwChATT+vYiHicJKxQRr7Ja0LNbPCYMrOjua5tg2CTHQQsh1CM936NnCrGoDDpSCfodKd9eUQEuEt8sMt3R5GCAgwXROLPWbHeFHEq9OqXD6gXH6XZy0tk03zHs=\",\n"
            "    \"kdf\": {\n"
            "        \"n\": 1024,\n"
            "        \"name\": \"scrypt\",\n"
            "        \"p\": 1,\n"
            "        \"r\": 8,\n"
            "        \"salt\": \"VFf7HrA0oPi3vpQur+3NIg==\"\n"
            "    },\n"
            "    \"nonce\": \"fbfehPTcL8MfZs3i\",\n"
            "    \"v\": 1\n"
            "}\n";
        QTemporaryDir dir;
        const QString path = dir.path() + QLatin1String("/addresses.json");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(file), qint64(file.size()));
        f.close();
        Vault v(path, cheapOptions());
        QCOMPARE(v.unlock(QStringLiteral("135790")), Vault::WrongPin);
        QCOMPARE(v.unlock(QStringLiteral("246810")), Vault::NoError);
        const QJsonObject entry = v.data().value(QStringLiteral("addresses")).toArray().first().toObject();
        QCOMPARE(entry.value(QStringLiteral("address")).toString(), GenesisAddress);
        QCOMPARE(entry.value(QStringLiteral("label")).toString(), QStringLiteral("Savings"));
    }

    void vaultRoundTrip()
    {
        QTemporaryDir dir;
        Vault v(dir.path() + QLatin1String("/addresses.json"), cheapOptions());
        QVERIFY(!v.exists());
        QCOMPARE(v.create(QStringLiteral("123456")), Vault::NoError);
        QVERIFY(v.exists() && v.unlocked());
        v.setData(QJsonObject{ { "addresses", QJsonArray{ QJsonObject{ { "address", GenesisAddress }, { "label", "Savings" } } } } });
        QCOMPARE(v.save(), Vault::NoError);
        const QByteArray file = readAll(v.path());
        QVERIFY(!file.contains(GenesisAddress.toLatin1()));             // nothing readable in the file
        QVERIFY(!file.contains("Savings"));
        QCOMPARE(QFileInfo(v.path()).permissions() & (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther), QFileDevice::Permissions());
        v.lock();
        QVERIFY(!v.unlocked());
        QVERIFY(v.data().isEmpty());
        QCOMPARE(v.unlock(QStringLiteral("123456")), Vault::NoError);
        QCOMPARE(v.data().value(QStringLiteral("addresses")).toArray().first().toObject().value(QStringLiteral("label")).toString(),
                 QStringLiteral("Savings"));
        QCOMPARE(v.create(QStringLiteral("123456")), Vault::Exists);
    }

    void vaultWrongPin()
    {
        QTemporaryDir dir;
        Vault v(dir.path() + QLatin1String("/addresses.json"), cheapOptions());
        QCOMPARE(v.create(QStringLiteral("1234")), Vault::NoError);
        v.setData(QJsonObject{ { "k", "v" } });
        QCOMPARE(v.save(), Vault::NoError);
        v.lock();
        QCOMPARE(v.unlock(QStringLiteral("4321")), Vault::WrongPin);
        QVERIFY(!v.unlocked());
        QVERIFY(v.data().isEmpty());
        QCOMPARE(v.unlock(QStringLiteral("12a4")), Vault::WrongPin);
        QCOMPARE(v.unlock(QString()), Vault::WrongPin);
        QCOMPARE(v.unlock(QStringLiteral("1234")), Vault::NoError);
    }

    void vaultPinFormat()
    {
        QCOMPARE(Vault::checkPinFormat(QStringLiteral("123")), Vault::PinTooShort);
        QCOMPARE(Vault::checkPinFormat(QStringLiteral("1234")), Vault::NoError);
        QCOMPARE(Vault::checkPinFormat(QString(32, QLatin1Char('7'))), Vault::NoError);
        QCOMPARE(Vault::checkPinFormat(QString(33, QLatin1Char('7'))), Vault::PinTooLong);
        QCOMPARE(Vault::checkPinFormat(QStringLiteral("12 45")), Vault::PinNotDigits);
        QCOMPARE(Vault::checkPinFormat(QString::fromUtf8("١٢٣٤")), Vault::PinNotDigits);   // non-ASCII digits
        QCOMPARE(Vault::checkPinFormat(QString()), Vault::PinNotDigits);
    }

    void vaultTamperRefused()
    {
        QTemporaryDir dir;
        const QString path = dir.path() + QLatin1String("/addresses.json");
        Vault v(path, cheapOptions());
        QCOMPARE(v.create(QStringLiteral("1234")), Vault::NoError);
        v.setData(QJsonObject{ { "address", GenesisAddress } });
        QCOMPARE(v.save(), Vault::NoError);
        v.lock();
        const QByteArray good = readAll(path);
        const QJsonObject doc = QJsonDocument::fromJson(good).object();
        auto write = [&](const QByteArray &bytes) { QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate)); f.write(bytes); };
        auto refused = [&](const QByteArray &bytes, const char *what) {
            write(bytes);
            const Vault::Error e = v.unlock(QStringLiteral("1234"));
            QVERIFY2(e != Vault::NoError, what);
            QVERIFY2(!v.unlocked() && v.data().isEmpty(), what);       // never a partial decrypt
        };
        // a changed ciphertext byte
        { QByteArray blob = QByteArray::fromBase64(doc.value("data").toString().toLatin1()); blob[3] = char(blob[3] ^ 0x40);
          QJsonObject d = doc; d.insert("data", QString::fromLatin1(blob.toBase64())); refused(QJsonDocument(d).toJson(), "ciphertext"); }
        // a changed tag byte
        { QByteArray blob = QByteArray::fromBase64(doc.value("data").toString().toLatin1()); blob[blob.size() - 1] = char(blob[blob.size() - 1] ^ 1);
          QJsonObject d = doc; d.insert("data", QString::fromLatin1(blob.toBase64())); refused(QJsonDocument(d).toJson(), "tag"); }
        // a changed nonce
        { QByteArray n = QByteArray::fromBase64(doc.value("nonce").toString().toLatin1()); n[0] = char(n[0] ^ 1);
          QJsonObject d = doc; d.insert("nonce", QString::fromLatin1(n.toBase64())); refused(QJsonDocument(d).toJson(), "nonce"); }
        // a changed salt
        { QJsonObject k = doc.value("kdf").toObject(); QByteArray s = QByteArray::fromBase64(k.value("salt").toString().toLatin1()); s[0] = char(s[0] ^ 1);
          k.insert("salt", QString::fromLatin1(s.toBase64())); QJsonObject d = doc; d.insert("kdf", k); refused(QJsonDocument(d).toJson(), "salt"); }
        // weaker or absurd parameters in the authenticated header
        { QJsonObject k = doc.value("kdf").toObject(); k.insert("n", 1 << 4); QJsonObject d = doc; d.insert("kdf", k); refused(QJsonDocument(d).toJson(), "weak n"); }
        { QJsonObject k = doc.value("kdf").toObject(); k.insert("n", double(1u << 22)); k.insert("r", 32); QJsonObject d = doc; d.insert("kdf", k); refused(QJsonDocument(d).toJson(), "huge memory"); }
        // damaged files
        refused(good.left(good.size() / 2), "truncated");
        refused(QByteArray("not json"), "garbage");
        refused(QByteArray(), "empty");
        { QJsonObject d = doc; d.insert("v", 2); QCOMPARE(Vault::Error(0), Vault::NoError); refused(QJsonDocument(d).toJson(), "version"); }
        // and the untouched file still opens
        write(good);
        QVERIFY(QFile::remove(v.triesPath()) || true);
        QCOMPARE(v.unlock(QStringLiteral("1234")), Vault::NoError);
    }

    void vaultSaltAndNonceChange()
    {
        QTemporaryDir dir;
        const QString path = dir.path() + QLatin1String("/addresses.json");
        Vault v(path, cheapOptions());
        QCOMPARE(v.create(QStringLiteral("1234")), Vault::NoError);
        v.setData(QJsonObject{ { "a", "b" } });
        QCOMPARE(v.save(), Vault::NoError);
        const QJsonObject first = QJsonDocument::fromJson(readAll(path)).object();
        QCOMPARE(v.save(), Vault::NoError);
        const QJsonObject second = QJsonDocument::fromJson(readAll(path)).object();
        QVERIFY(first.value("nonce") != second.value("nonce"));          // fresh nonce on every save
        QCOMPARE(first.value("kdf"), second.value("kdf"));               // same salt without a PIN change
        const QByteArray oldSalt = v.salt();

        QCOMPARE(v.changePin(QStringLiteral("9999"), QStringLiteral("5678")), Vault::WrongPin);
        QCOMPARE(v.salt(), oldSalt);
        QCOMPARE(v.changePin(QStringLiteral("1234"), QStringLiteral("12")), Vault::PinTooShort);
        QCOMPARE(v.changePin(QStringLiteral("1234"), QStringLiteral("5678")), Vault::NoError);
        QVERIFY(v.salt() != oldSalt);                                    // new salt
        QCOMPARE(v.salt().size(), 16);
        QVERIFY(QJsonDocument::fromJson(readAll(path)).object().value("kdf") != first.value("kdf"));
        v.lock();
        QCOMPARE(v.unlock(QStringLiteral("1234")), Vault::WrongPin);     // the old PIN no longer works
        QCOMPARE(v.unlock(QStringLiteral("5678")), Vault::NoError);
        QCOMPARE(v.data().value("a").toString(), QStringLiteral("b"));   // data survived
        QCOMPARE(v.changePin(QStringLiteral("5678"), QStringLiteral("0000")), Vault::NoError);
        QCOMPARE(v.changePin(QStringLiteral("5678"), QStringLiteral("1111")), Vault::WrongPin);   // old PIN is checked
    }

    void vaultBackoff()
    {
        QTemporaryDir dir;
        double now = 1000000;
        Vault v(dir.path() + QLatin1String("/addresses.json"), cheapOptions([&now]() { return now; }));
        QCOMPARE(v.create(QStringLiteral("1234")), Vault::NoError);
        v.lock();
        // five tries are free
        for (int i = 1; i <= 5; ++i) {
            QCOMPARE(v.waitSeconds(), 0);
            QCOMPARE(v.unlock(QStringLiteral("0000")), Vault::WrongPin);
            QCOMPARE(v.failedTries(), i);
        }
        // then 30 s, 1 min, 2 min, 4 min ... up to one hour, and the clock must run out each time
        const int expected[] = { 30, 60, 120, 240, 480, 960, 1920, 3600, 3600 };
        for (int wait : expected) {
            QCOMPARE(v.waitSeconds(), wait);
            QCOMPARE(v.unlock(QStringLiteral("1234")), Vault::TooManyTries);     // even the right PIN waits
            now += wait - 1;
            QCOMPARE(v.waitSeconds(), 1);
            QCOMPARE(v.unlock(QStringLiteral("1234")), Vault::TooManyTries);
            now += 1;
            QCOMPARE(v.waitSeconds(), 0);
            QCOMPARE(v.unlock(QStringLiteral("0000")), Vault::WrongPin);         // counted
        }
        QCOMPARE(v.waitSeconds(), 3600);
        // a clock set backwards does not lengthen the wait beyond the schedule
        now -= 100000;
        QVERIFY(v.waitSeconds() <= 3600);
        now += 100000 + 3600;
        QCOMPARE(v.unlock(QStringLiteral("1234")), Vault::NoError);               // success resets
        QCOMPARE(v.failedTries(), 0);
        QVERIFY(!QFile::exists(v.triesPath()));
        QCOMPARE(v.waitSeconds(), 0);
    }

    void vaultChangePinCountsTries()
    {
        QTemporaryDir dir;
        double now = 5000;
        Vault v(dir.path() + QLatin1String("/addresses.json"), cheapOptions([&now]() { return now; }));
        QCOMPARE(v.create(QStringLiteral("1234")), Vault::NoError);
        for (int i = 0; i < 5; ++i)
            QCOMPARE(v.changePin(QStringLiteral("0000"), QStringLiteral("5555")), Vault::WrongPin);
        QCOMPARE(v.waitSeconds(), 30);
        QCOMPARE(v.changePin(QStringLiteral("1234"), QStringLiteral("5555")), Vault::TooManyTries);
    }

    void vaultDeleteAll()
    {
        QTemporaryDir dir;
        Vault v(dir.path() + QLatin1String("/addresses.json"), cheapOptions());
        QCOMPARE(v.create(QStringLiteral("1234")), Vault::NoError);
        v.lock();
        v.unlock(QStringLiteral("0000"));
        QVERIFY(QFile::exists(v.triesPath()));
        v.deleteAll();
        QVERIFY(!v.exists());
        QVERIFY(!QFile::exists(v.triesPath()));
        QCOMPARE(v.create(QStringLiteral("2222")), Vault::NoError);
    }

    // ---- the tracker: lock, background refresh ---------------------------------------------

    void trackerCreateLockClearsData()
    {
        freshSettings();
        QTemporaryDir dir;
        AddressTracker t(dir.path(), cheapOptions());
        QVERIFY(!t.walletExists());
        QVERIFY(!t.unlocked());
        QVERIFY(t.addAddress(QStringLiteral("btc"), GenesisAddress, QStringLiteral("x")) != QString());   // locked: refused
        QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("12")), QStringLiteral("pin_too_short"));
        QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("1234")), QString());
        QVERIFY(t.unlocked() && t.walletExists());
        QCOMPARE(t.saveSettings(QStringLiteral("btc"), QString(), true, QStringLiteral("socks5"), QStringLiteral("127.0.0.1"), QStringLiteral("1")), QString());
        QCOMPARE(t.addAddress(QStringLiteral("btc"), GenesisAddress, QStringLiteral("Secret label")), QString());
        QCOMPARE(t.entries().size(), 1);
        t.lock();
        QVERIFY(!t.unlocked());
        QVERIFY(t.entries().isEmpty());                                   // data cleared on lock
        QVERIFY(t.totalsText().isEmpty() && t.totalFiatText().isEmpty());
        QVERIFY(!t.busy());                                               // requests stopped
        QCOMPARE(t.lastRefresh(), qint64(0));
        QCOMPARE(t.schedule().armedSeconds(), 0);
        QVERIFY(t.addAddress(QStringLiteral("btc"), GenesisAddress, QString()) != QString());
        t.refresh();
        QVERIFY(!t.busy());
        // nothing readable on disk: not in the vault file, not in the settings
        QVERIFY(!readAll(dir.path() + QLatin1String("/addresses.json")).contains("Secret label"));
        QDirIterator it(g_configHome, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QByteArray content = readAll(it.next());
            QVERIFY2(!content.contains(GenesisAddress.toLatin1()) && !content.contains("Secret label"), "address in settings");
        }
        // unlocking brings it back
        QCOMPARE(runPin(t, QStringLiteral("unlock"), QStringLiteral("0000")), QStringLiteral("wrong_pin"));
        QVERIFY(t.entries().isEmpty());
        QCOMPARE(runPin(t, QStringLiteral("unlock"), QStringLiteral("1234")), QString());
        QCOMPARE(t.entries().size(), 1);
        QCOMPARE(t.entries().first().toMap().value(QStringLiteral("label")).toString(), QStringLiteral("Secret label"));
        t.lock();
    }

    void saveDuringChangePinIsDeferred()
    {
        freshSettings();
        QTemporaryDir dir;
        AddressTracker t(dir.path(), cheapOptions());
        QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("1234")), QString());
        QSignalSpy spy(&t, &AddressTracker::pinFinished);
        t.changePin(QStringLiteral("1234"), QStringLiteral("5678"));
        QVERIFY(t.pinBusy());
        // a closed local port: no request leaves the machine
        QCOMPARE(t.saveSettings(QStringLiteral("btc"), QString(), true, QStringLiteral("socks5"), QStringLiteral("127.0.0.1"), QStringLiteral("1")), QString());
        // a save from the UI thread while the worker changes key and file
        QCOMPARE(t.addAddress(QStringLiteral("btc"), GenesisAddress, QStringLiteral("During")), QString());
        QVERIFY(spy.wait(20000) || !spy.isEmpty());
        QCOMPARE(spy.first().at(1).toString(), QString());
        t.lock();
        QCOMPARE(runPin(t, QStringLiteral("unlock"), QStringLiteral("1234")), QStringLiteral("wrong_pin"));
        QCOMPARE(runPin(t, QStringLiteral("unlock"), QStringLiteral("5678")), QString());
        QCOMPARE(t.entries().size(), 1);
        QCOMPARE(t.entries().first().toMap().value(QStringLiteral("label")).toString(), QStringLiteral("During"));
        t.lock();
    }

    void refreshTimerDuringChangePinIsRearmed()
    {
        freshSettings();
        QTemporaryDir dir;
        AddressTracker t(dir.path(), cheapOptions());
        QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("1234")), QString());
        QVERIFY(t.schedule().armedSeconds() > 0);
        QSignalSpy spy(&t, &AddressTracker::pinFinished);
        t.changePin(QStringLiteral("1234"), QStringLiteral("5678"));
        QVERIFY(!t.autoRefreshDue());                                     // the timer fires during the change
        QVERIFY(spy.wait(20000) || !spy.isEmpty());
        QVERIFY(t.schedule().armedSeconds() > 0);                         // and is armed again afterwards
        t.lock();
    }

    void invalidSavedProxyRefusesRequests()
    {
        freshSettings();
        QTemporaryDir dir;
        {
            AddressTracker t(dir.path(), cheapOptions());
            QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("1234")), QString());
            QCOMPARE(t.addAddress(QStringLiteral("btc"), GenesisAddress, QString()), QString());
            t.lock();
        }
        QSettings s;
        s.setValue(QStringLiteral("proxy/enabled"), true);
        s.setValue(QStringLiteral("proxy/host"), QStringLiteral("127.0.0.1"));
        s.setValue(QStringLiteral("proxy/port"), 0);                // rejected by the checks
        s.sync();
        AddressTracker t(dir.path(), cheapOptions());
        QCOMPARE(runPin(t, QStringLiteral("unlock"), QStringLiteral("1234")), QString());
        t.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!t.busy(), 10000);
        const QVariantMap e = t.entries().first().toMap();
        QVERIFY(e.value(QStringLiteral("failed")).toBool());        // refused, no direct request
        QVERIFY(!e.value(QStringLiteral("error")).toString().isEmpty());
        t.lock();
        s.remove(QStringLiteral("proxy"));
        s.sync();
    }

    void lockWhenLeavingOffKeepsUnlocked()
    {
        freshSettings();
        QTemporaryDir dir;
        AddressTracker t(dir.path(), cheapOptions());
        QVERIFY(!t.lockWhenLeaving());                                     // default: off
        QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("1234")), QString());
        QCOMPARE(t.addAddress(QStringLiteral("btc"), GenesisAddress, QStringLiteral("x")), QString());
        t.setAppActive(false);                                             // to the background
        QVERIFY(t.unlocked());
        QCOMPARE(t.entries().size(), 1);
        QVERIFY(t.schedule().armedSeconds() > 0);                          // background refresh goes on
        t.setAppActive(true);
        QVERIFY(t.unlocked());
        t.lock();
    }

    void lockWhenLeavingOnLocksInBackground()
    {
        freshSettings();
        QTemporaryDir dir;
        {
            AddressTracker t(dir.path(), cheapOptions());
            QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("1234")), QString());
            QCOMPARE(t.addAddress(QStringLiteral("btc"), GenesisAddress, QStringLiteral("Secret label")), QString());
            t.setLockWhenLeaving(true);                                    // needs no PIN
            t.setAppActive(true);
            QVERIFY(t.unlocked());                                         // active: stays open
            t.setAppActive(false);
            QVERIFY(!t.unlocked());
            QVERIFY(t.entries().isEmpty());                                // data dropped
            QVERIFY(t.totalsText().isEmpty() && t.totalFiatText().isEmpty());
            QCOMPARE(t.schedule().armedSeconds(), 0);                      // no background refresh while locked
            t.refresh();
            QVERIFY(!t.busy());
            // unlocking while in the background is locked again as soon as the check ends
            QCOMPARE(runPin(t, QStringLiteral("unlock"), QStringLiteral("1234")), QString());
            QVERIFY(!t.unlocked());
            QVERIFY(t.entries().isEmpty());
            QCOMPARE(t.schedule().armedSeconds(), 0);
            t.setAppActive(true);
            QCOMPARE(runPin(t, QStringLiteral("unlock"), QStringLiteral("1234")), QString());
            QVERIFY(t.unlocked());
            QCOMPARE(t.entries().size(), 1);
            t.lock();
        }
        AddressTracker t2(dir.path(), cheapOptions());                     // the flag is stored
        QVERIFY(t2.lockWhenLeaving());
        t2.setLockWhenLeaving(false);
        AddressTracker t3(dir.path(), cheapOptions());
        QVERIFY(!t3.lockWhenLeaving());
    }

    void trackerForgotPin()
    {
        freshSettings();
        QTemporaryDir dir;
        AddressTracker t(dir.path(), cheapOptions());
        QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("1234")), QString());
        t.resetWallet();
        QVERIFY(!t.walletExists() && !t.unlocked() && t.entries().isEmpty());
        QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("9876")), QString());   // starts over
        t.lock();
    }

    void scheduleIntervals()
    {
        freshSettings();
        QTemporaryDir dir;
        AddressTracker t(dir.path(), cheapOptions());
        QCOMPARE(t.refreshMinutes(), 15);                                 // the default
        QCOMPARE(t.schedule().armedSeconds(), 0);                         // nothing before the PIN
        QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("1234")), QString());
        QCOMPARE(t.schedule().armedSeconds(), 15 * 60);
        t.setRefreshMinutes(5);
        QCOMPARE(t.schedule().armedSeconds(), 300);
        t.setRefreshMinutes(7);                                           // not offered: ignored
        QCOMPARE(t.refreshMinutes(), 5);
        t.setRefreshMinutes(60);
        QCOMPARE(t.schedule().armedSeconds(), 3600);
        t.setRefreshMinutes(30);
        QCOMPARE(t.schedule().armedSeconds(), 1800);
        t.setRefreshMinutes(0);                                           // off
        QCOMPARE(t.schedule().armedSeconds(), 0);
        t.setRefreshMinutes(15);
        QCOMPARE(t.schedule().armedSeconds(), 900);
        t.lock();
        QCOMPARE(t.schedule().armedSeconds(), 0);                         // locked: no timer
        // the interval is a plain setting
        AddressTracker t2(dir.path(), cheapOptions());
        QCOMPARE(t2.refreshMinutes(), 15);
        t2.setRefreshMinutes(30);
        AddressTracker t3(dir.path(), cheapOptions());
        QCOMPARE(t3.refreshMinutes(), 30);
        QCOMPARE(t3.schedule().armedSeconds(), 0);                        // a restart is locked until the PIN
    }

    void noRefreshWhileLockedNoOverlap()
    {
        freshSettings();
        QTemporaryDir dir;
        AddressTracker t(dir.path(), cheapOptions());
        QVERIFY(!t.autoRefreshDue());                                     // locked
        QVERIFY(!t.busy());
        QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("1234")), QString());
        QVERIFY(!t.autoRefreshDue());                                     // unlocked but nothing to fetch
        QCOMPARE(t.schedule().armedSeconds(), 15 * 60);                   // and the timer keeps running
        QCOMPARE(t.saveSettings(QStringLiteral("btc"), QString(), true, QStringLiteral("socks5"), QStringLiteral("127.0.0.1"), QStringLiteral("1")), QString());
        QCOMPARE(t.addAddress(QStringLiteral("btc"), GenesisAddress, QString()), QString());
        QVERIFY(t.busy());                                                // the first fetch is running
        QVERIFY(!t.autoRefreshDue());                                     // the timer fired meanwhile: no second refresh
        QVERIFY(t.busy());
        QTRY_VERIFY_WITH_TIMEOUT(!t.busy(), 30000);                       // proxy refused: fails closed, ends
        QCOMPARE(t.schedule().armedSeconds(), 60);                        // nothing loaded: retried after a minute
        QVERIFY(t.autoRefreshDue());                                      // idle and unlocked: starts one
        QVERIFY(t.busy());
        t.lock();                                                         // locking stops it at once
        QVERIFY(!t.busy());
        QCOMPARE(t.schedule().armedSeconds(), 0);
        QVERIFY(!t.autoRefreshDue());
    }

    void scheduleFiresOnceAndRearms()
    {
        RefreshSchedule s;
        QSignalSpy spy(&s, &RefreshSchedule::due);
        s.arm(1);
        QVERIFY(s.isArmed());
        QVERIFY(spy.wait(4000));
        QCOMPARE(spy.count(), 1);
        QVERIFY(!s.isArmed());                                            // one shot: the owner arms again
        QTest::qWait(1500);
        QCOMPARE(spy.count(), 1);
        s.arm(1);
        s.stop();                                                         // a stopped schedule never fires
        QTest::qWait(1500);
        QCOMPARE(spy.count(), 1);
        s.arm(100);
        s.arm(1);                                                         // arming again replaces the old expiry
        QVERIFY(spy.wait(4000));
        QCOMPARE(spy.count(), 2);
    }

    // ---- transaction history ---------------------------------------------------------------

    void txReceive()
    {
        const TransactionPage p = Esplora::parseTransactions(
            txArray({ txJson(1, { { Other, 100000 } }, { { Me, 60000 }, { Other, 39000 } }, true) }), Me);
        QVERIFY(p.ok);
        QCOMPARE(p.txs.size(), 1);
        QCOMPARE(p.txs.first().net, qint64(60000));
        QCOMPARE(p.txs.first().fee, qint64(1000));       // no fee field: inputs - outputs
        QCOMPARE(p.txs.first().txid, txidOf(1));
        QVERIFY(p.txs.first().confirmed);
        QCOMPARE(p.txs.first().blockHeight, qint64(800000));
        QCOMPARE(p.txs.first().blockTime, qint64(1700000000));
    }

    void txSendWithChange()
    {
        // spends 100000 from us, 30000 comes back as change, 69500 goes out, fee 500
        const TransactionPage p = Esplora::parseTransactions(
            txArray({ txJson(2, { { Me, 100000 } }, { { Other, 69500 }, { Me, 30000 } }, true, 800001, 1700000600, 500) }), Me);
        QVERIFY(p.ok);
        QCOMPARE(p.txs.first().net, qint64(-70000));
        QCOMPARE(p.txs.first().fee, qint64(500));
    }

    void txSelfTransfer()
    {
        const TransactionPage p = Esplora::parseTransactions(
            txArray({ txJson(3, { { Me, 50000 } }, { { Me, 49800 } }, true) }), Me);
        QVERIFY(p.ok);
        QCOMPARE(p.txs.first().net, qint64(-200));       // only the fee leaves
        QCOMPARE(p.txs.first().fee, qint64(200));
    }

    void txCoinbase()
    {
        const TransactionPage p = Esplora::parseTransactions(
            txArray({ txJson(4, { { QString(), -1 } }, { { Me, 625000000 } }, true) }), Me);
        QVERIFY(p.ok);
        QCOMPARE(p.txs.first().net, qint64(625000000));
        QCOMPARE(p.txs.first().fee, qint64(-1));         // not derived for a coinbase
    }

    void txUnconfirmed()
    {
        const TransactionPage p = Esplora::parseTransactions(
            txArray({ txJson(5, { { Me, 10000 } }, { { Other, 9000 } }, false) }), Me);
        QVERIFY(p.ok);
        QVERIFY(!p.txs.first().confirmed);
        QCOMPARE(p.txs.first().net, qint64(-10000));
        QCOMPARE(p.txs.first().blockTime, qint64(0));
        QVERIFY(p.nextCursor.isEmpty());
    }

    void txPaginationCursor()
    {
        // mempool tx first, then 25 confirmed: the cursor is the last confirmed one
        QList<QByteArray> txs;
        txs << txJson(100, { { Other, 5000 } }, { { Me, 4000 } }, false);
        for (int i = 1; i <= Esplora::ChainPageSize; ++i)
            txs << txJson(i, { { Other, 5000 } }, { { Me, 4000 } }, true, 800000 - i);
        TransactionPage full = Esplora::parseTransactions(txArray(txs), Me);
        QVERIFY(full.ok);
        QCOMPARE(full.txs.size(), Esplora::ChainPageSize + 1);
        QCOMPARE(full.nextCursor, txidOf(Esplora::ChainPageSize));
        // a short page ends the history
        txs.removeLast();
        QVERIFY(Esplora::parseTransactions(txArray(txs), Me).nextCursor.isEmpty());
        QVERIFY(Esplora::parseTransactions("[]", Me).ok);
        QVERIFY(Esplora::parseTransactions("[]", Me).txs.isEmpty());
        const Chain *c = Chain::bitcoin();
        QCOMPARE(c->transactionsUrl(QStringLiteral("https://x/api"), Me, QString()).toString(),
                 QStringLiteral("https://x/api/address/bc1qme/txs"));
        QCOMPARE(c->transactionsUrl(QStringLiteral("https://x/api"), Me, txidOf(7)).toString(),
                 QStringLiteral("https://x/api/address/bc1qme/txs/chain/") + txidOf(7));
        QCOMPARE(c->tipHeightUrl(QStringLiteral("https://x/api")).toString(), QStringLiteral("https://x/api/blocks/tip/height"));
    }

    void txConfirmationsAndTip()
    {
        QCOMPARE(confirmationCount(true, 800000, 800000), qint64(1));
        QCOMPARE(confirmationCount(true, 799990, 800000), qint64(11));
        QCOMPARE(confirmationCount(false, 0, 800000), qint64(0));
        QCOMPARE(confirmationCount(true, 800000, 0), qint64(0));          // tip unknown
        QCOMPARE(confirmationCount(true, 800005, 800000), qint64(0));     // tip older than the block
        qint64 h = 0;
        QVERIFY(Esplora::parseTipHeight("871234\n", &h));
        QCOMPARE(h, qint64(871234));
        QVERIFY(!Esplora::parseTipHeight("", &h));
        QVERIFY(!Esplora::parseTipHeight("abc", &h));
        QVERIFY(!Esplora::parseTipHeight("-5", &h));
        QVERIFY(!Esplora::parseTipHeight("{\"a\":1}", &h));
    }

    void txParsingErrors()
    {
        const TransactionPage text = Esplora::parseTransactions("Invalid Bitcoin address\n", Me);
        QVERIFY(!text.ok);
        QCOMPARE(text.error, QStringLiteral("Invalid Bitcoin address"));
        QVERIFY(!Esplora::parseTransactions("", Me).ok);
        QVERIFY(!Esplora::parseTransactions("{}", Me).ok);
        QVERIFY(!Esplora::parseTransactions("[1]", Me).ok);
        QVERIFY(!Esplora::parseTransactions("[{}]", Me).ok);
        QVERIFY(Esplora::parseTransactions("[]", Me).error.isEmpty());
        // bad txid, missing status, fractional or negative amounts, a bad tx fails the whole page
        QByteArray good = txJson(1, { { Other, 5000 } }, { { Me, 4000 } }, true);
        QVERIFY(Esplora::parseTransactions(txArray({ good }), Me).ok);
        QByteArray badId = good;
        badId.replace(txidOf(1).toLatin1(), "xyz");
        QVERIFY(!Esplora::parseTransactions(txArray({ good, badId }), Me).ok);
        QByteArray noStatus = good;
        noStatus.replace("\"status\"", "\"stat\"");
        QVERIFY(!Esplora::parseTransactions(txArray({ noStatus }), Me).ok);
        QByteArray fractional = good;
        fractional.replace("4000", "4000.5");
        QVERIFY(!Esplora::parseTransactions(txArray({ fractional }), Me).ok);
        QByteArray negative = good;
        negative.replace("4000", "-4000");
        QVERIFY(!Esplora::parseTransactions(txArray({ negative }), Me).ok);
        QByteArray noHeight = good;
        noHeight.replace("block_height", "bh");
        QVERIFY(!Esplora::parseTransactions(txArray({ noHeight }), Me).ok);
        QVERIFY(Esplora::parseTransactions(txArray({ good, noStatus }), Me).txs.isEmpty());
    }

    void historyClearedOnLockAndClose()
    {
        freshSettings();
        QTemporaryDir dir;
        AddressTracker t(dir.path(), cheapOptions());
        QCOMPARE(runPin(t, QStringLiteral("create"), QStringLiteral("1234")), QString());
        QCOMPARE(t.addAddress(QStringLiteral("btc"), GenesisAddress, QString()), QString());
        QCOMPARE(t.saveSettings(QStringLiteral("btc"), QString(), true, QStringLiteral("socks5"), QStringLiteral("127.0.0.1"), QStringLiteral("1")), QString());
        QSignalSpy changed(&t, &AddressTracker::historyChanged);
        t.openHistory(QStringLiteral("btc"), GenesisAddress);
        QVERIFY(t.historyBusy());
        QVERIFY(t.txExplorerUrl(QString(32, QLatin1Char('a'))).isEmpty());     // proxy on: no browser link
        t.lock();                                                              // stops the request, clears all
        QVERIFY(!t.historyBusy());
        QVERIFY(t.historyTxs().isEmpty() && t.historyError().isEmpty() && !t.historyHasMore());
        // locked: no history can be opened
        t.openHistory(QStringLiteral("btc"), GenesisAddress);
        QVERIFY(!t.historyBusy());
        QVERIFY(changed.count() >= 2);
        QCOMPARE(runPin(t, QStringLiteral("unlock"), QStringLiteral("1234")), QString());
        t.openHistory(QStringLiteral("btc"), QStringLiteral("not in the list"));
        QVERIFY(!t.historyBusy());
        QCOMPARE(t.saveSettings(QStringLiteral("btc"), QString(), false, QStringLiteral("socks5"), QString(), QString()), QString());
        t.openHistory(QStringLiteral("btc"), GenesisAddress);
        QVERIFY(t.historyBusy());
        QCOMPARE(t.txExplorerUrl(QStringLiteral("abc")), QStringLiteral("https://mempool.space/tx/abc"));
        QCOMPARE(t.saveSettings(QStringLiteral("btc"), QStringLiteral("https://my.server/api"), false, QStringLiteral("socks5"), QString(), QString()), QString());
        QVERIFY(t.txExplorerUrl(QStringLiteral("abc")).isEmpty());             // custom base: no browser link
        t.closeHistory();
        QVERIFY(!t.historyBusy());
        t.lock();
    }

    // ---- chain registry --------------------------------------------------------------------

    // ---- demo mode ------------------------------------------------------------------------

    void demoModeShowsFixedDataOffline()
    {
        freshSettings();
        QTemporaryDir dir;
        AddressTracker t(dir.path(), cheapOptions());
        QVERIFY(!t.unlocked());
        t.enableDemo();
        QVERIFY(t.unlocked());
        QVERIFY(t.walletExists());
        const QVariantList list = t.entries();
        QCOMPARE(list.size(), 4);
        for (const QVariant &v : list) {
            QVERIFY(Chain::byId(QStringLiteral("btc"))->isValidAddress(v.toMap().value(QStringLiteral("address")).toString()));
            QVERIFY(!v.toMap().value(QStringLiteral("fiatText")).toString().isEmpty());
        }
        QVERIFY(!t.totalFiatText().isEmpty());
        QCOMPARE(t.lastRefresh(), qint64(1768478400000LL));

        // no request, no lock, no new address, nothing written
        t.refresh();
        QVERIFY(!t.busy());
        t.lock();
        QVERIFY(t.unlocked());
        QVERIFY(!t.addAddress(QStringLiteral("btc"), GenesisAddress, QString()).isEmpty());
        QCOMPARE(t.entries().size(), 4);
        QVERIFY(QDir(dir.path()).entryList(QDir::Files).isEmpty());

        // history is fixed and does not touch the network
        t.openHistory(QStringLiteral("btc"), QStringLiteral("1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa"));
        QVERIFY(!t.historyBusy());
        QVERIFY(t.historyError().isEmpty());
        QVERIFY(t.historyTxs().size() >= 3);
        t.closeHistory();
    }

    void bitcoinChain()
    {
        const Chain *c = Chain::byId(QStringLiteral("btc"));
        QVERIFY(c);
        QCOMPARE(c, Chain::bitcoin());
        QCOMPARE(c->symbol(), QStringLiteral("BTC"));
        QCOMPARE(c->decimals(), 8);
        QVERIFY(!Chain::byId(QStringLiteral("nope")));
        QCOMPARE(c->balanceUrl(c->defaultBase(), QStringLiteral("1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa")).toString(),
                 QStringLiteral("https://mempool.space/api/address/1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa"));
        QCOMPARE(c->fallbackBase(), QStringLiteral("https://blockstream.info/api"));
        QCOMPARE(c->priceUrl(QStringLiteral("EUR")).toString(), QStringLiteral("https://api.kraken.com/0/public/Ticker?pair=XBTEUR"));
        QVERIFY(c->isValidAddress(c->normalizeAddress(QStringLiteral(" BC1QW508D6QEJXTDG4Y5R3ZARVARY0C5XW7KV8F3T4 "))));
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir home;
    g_configHome = home.path() + QLatin1String("/config");
    qputenv("XDG_CONFIG_HOME", g_configHome.toLocal8Bit());
    qputenv("XDG_DATA_HOME", (home.path() + QLatin1String("/data")).toLocal8Bit());
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tst-tracker"));
    TestTracker test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_tracker.moc"
