// harbour-crypto-address-tracker, GPL-3.0-or-later. Privacy rules: optional proxy, onion servers,
// per-request SOCKS credentials, request timing and the "never go direct" fallback rule.
#pragma once

#include <QList>
#include <QNetworkProxy>
#include <QString>

namespace Privacy {

extern const char *const OnionPresetBase;   // mempool.space's official onion Esplora API

struct ProxySettings {
    bool enabled = false;
    QString type = QStringLiteral("socks5");     // "socks5" or "http"
    QString host;
    int port = 0;
};

enum class ProxyProblem { None, BadType, BadHost, BadPort };

// Disabled settings are always fine; enabled ones need a known type, a plain host name or
// IP address and a port 1..65535.
ProxyProblem checkProxy(const ProxySettings &proxy);

inline bool isSocks5(const ProxySettings &proxy) { return proxy.enabled && proxy.type == QLatin1String("socks5"); }

bool isOnionBase(const QString &base);

// .onion servers are only reachable through (and only allowed with) a SOCKS5 proxy: a
// direct or HTTP-proxy lookup of a .onion name would leak it.
bool baseAllowed(const QString &base, const ProxySettings &proxy);

struct SocksCredentials {
    QString user;
    QString password;
};

// Fresh random user name and password for one request: Tor's default IsolateSOCKSAuth puts
// each distinct pair on its own circuit.
SocksCredentials randomCredentials();

// The proxy for one request. Disabled: an explicit NoProxy (system settings are ignored).
// SOCKS5: new random credentials every call and host names resolved by the proxy
// (HostNameLookupCapability), so no local DNS lookup. HTTP: no credentials.
QNetworkProxy makeProxy(const ProxySettings &proxy);

struct Attempt {
    int httpStatus = 0;            // 0: no HTTP response
    bool proxyFailure = false;     // the proxy itself refused, was unreachable or failed
    bool customBase = false;       // the user chose the server: its addresses never go elsewhere
    bool onionBase = false;
    bool alreadyRetried = false;
    bool hasFallback = false;
};

// Retry once with the fallback server? Only after a transient failure of the built-in default
// server. Never after a proxy failure (fail closed: no direct connection, no retry that
// would hide the error), never for a custom or onion base. A retry goes through the same
// proxy because the proxy is part of every request.
bool shouldRetryWithFallback(const Attempt &attempt);

// Random delay between requests, 300..1500 ms.
int randomDelayMs();

quint32 randomUInt32();

// Fisher-Yates with the random source above.

template <typename T> void shuffle(QList<T> *list)
{
    for (int i = list->size() - 1; i > 0; --i)
        list->swap(i, int(randomUInt32() % quint32(i + 1)));
}

} // namespace Privacy
