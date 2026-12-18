// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include "privacy.h"

#include <QByteArray>
#include <QFile>
#include <QHostAddress>
#include <QRegExp>
#include <QUrl>
#include <QtGlobal>

#include "esplora.h"

namespace Privacy {

const char *const OnionPresetBase =
    "http://mempoolhqx4isw62xs7abwphsq7ldayuidyx2v2oethdhhj6mlo2r6ad.onion/api";

quint32 randomUInt32()
{
    quint32 value = 0;
    QFile urandom(QStringLiteral("/dev/urandom"));
    if (urandom.open(QIODevice::ReadOnly) && urandom.read(reinterpret_cast<char *>(&value), sizeof value) == sizeof value)
        return value;
    return quint32(qrand()) ^ (quint32(qrand()) << 16);
}

ProxyProblem checkProxy(const ProxySettings &proxy)
{
    if (!proxy.enabled)
        return ProxyProblem::None;
    if (proxy.type != QLatin1String("socks5") && proxy.type != QLatin1String("http"))
        return ProxyProblem::BadType;
    const QString host = proxy.host.trimmed();
    static const QRegExp hostName(QStringLiteral("^[A-Za-z0-9]([A-Za-z0-9-]*[A-Za-z0-9])?(\\.[A-Za-z0-9]([A-Za-z0-9-]*[A-Za-z0-9])?)*$"));
    if (host.isEmpty() || host.size() > 253 || !(hostName.exactMatch(host) || !QHostAddress(host).isNull()))
        return ProxyProblem::BadHost;
    if (proxy.port < 1 || proxy.port > 65535)
        return ProxyProblem::BadPort;
    return ProxyProblem::None;
}

bool isOnionBase(const QString &base)
{
    return QUrl(base).host().endsWith(QLatin1String(".onion"), Qt::CaseInsensitive);
}

bool baseAllowed(const QString &base, const ProxySettings &proxy)
{
    return !isOnionBase(base) || isSocks5(proxy);
}

SocksCredentials randomCredentials()
{
    QByteArray bytes;
    for (int i = 0; i < 4; ++i) {
        const quint32 v = randomUInt32();
        bytes.append(reinterpret_cast<const char *>(&v), sizeof v);
    }
    SocksCredentials c;
    c.user = QString::fromLatin1(bytes.left(8).toHex());
    c.password = QString::fromLatin1(bytes.mid(8).toHex());
    return c;
}

QNetworkProxy makeProxy(const ProxySettings &proxy)
{
    if (!proxy.enabled)
        return QNetworkProxy(QNetworkProxy::NoProxy);
    if (isSocks5(proxy)) {
        QNetworkProxy p(QNetworkProxy::Socks5Proxy, proxy.host.trimmed(), quint16(proxy.port));
        const SocksCredentials c = randomCredentials();
        p.setUser(c.user);
        p.setPassword(c.password);
        p.setCapabilities(QNetworkProxy::TunnelingCapability | QNetworkProxy::HostNameLookupCapability);
        return p;
    }
    QNetworkProxy p(QNetworkProxy::HttpProxy, proxy.host.trimmed(), quint16(proxy.port));
    p.setCapabilities(QNetworkProxy::TunnelingCapability | QNetworkProxy::HostNameLookupCapability);
    return p;
}

bool shouldRetryWithFallback(const Attempt &a)
{
    if (a.alreadyRetried || !a.hasFallback || a.customBase || a.onionBase || a.proxyFailure)
        return false;
    return Esplora::shouldFallback(a.httpStatus);
}

int randomDelayMs()
{
    return 300 + int(randomUInt32() % 1201);
}

} // namespace Privacy
