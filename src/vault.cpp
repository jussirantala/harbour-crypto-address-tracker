// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include "vault.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonValue>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "crypto.h"

namespace {

const int FormatVersion = 1;
const quint64 MaxScryptMemory = 1ull << 30;     // 1 GiB; the default parameters use 256 MiB

bool allDigits(const QString &pin)
{
    if (pin.isEmpty())
        return false;
    for (const QChar c : pin) {
        if (c.unicode() < '0' || c.unicode() > '9')
            return false;
    }
    return true;
}

} // namespace

Vault::Vault(const QString &path, const Options &options)
    : m_path(path), m_options(options)
{
    m_kdf = Kdf{ 0, 0, 0, QByteArray() };
}

Vault::~Vault()
{
    lock();
}

QString Vault::errorCode(Error e)
{
    switch (e) {
    case NoError: return QString();
    case PinNotDigits: return QStringLiteral("pin_not_digits");
    case PinTooShort: return QStringLiteral("pin_too_short");
    case PinTooLong: return QStringLiteral("pin_too_long");
    case Exists: return QStringLiteral("wallet_exists");
    case Damaged: return QStringLiteral("wallet_damaged");
    case NewerVersion: return QStringLiteral("wallet_version");
    case IsLocked: return QStringLiteral("wallet_locked");
    case WrongPin: return QStringLiteral("wrong_pin");
    case TooManyTries: return QStringLiteral("too_many_pins");
    case CryptoMissing: return QStringLiteral("crypto_missing");
    case WriteFailed: return QStringLiteral("save_failed");
    }
    return QStringLiteral("internal");
}

Vault::Error Vault::checkPinFormat(const QString &pin)
{
    if (!allDigits(pin))
        return PinNotDigits;
    if (pin.size() < MinPin)
        return PinTooShort;
    if (pin.size() > MaxPin)
        return PinTooLong;
    return NoError;
}

double Vault::now() const
{
    return m_options.clock ? m_options.clock() : double(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
}

bool Vault::exists() const
{
    return QFileInfo::exists(m_path);
}

void Vault::lock()
{
    Crypto::wipe(&m_key);
    Crypto::wipe(&m_salt);
    m_kdf = Kdf{ 0, 0, 0, QByteArray() };
    m_data = QJsonObject();
}

// ---- try counter ---------------------------------------------------------------------

void Vault::readTries(int *failed, double *last) const
{
    *failed = 0;
    *last = 0;
    QFile f(triesPath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return;
    *failed = qMax(0, doc.object().value(QLatin1String("failed")).toInt());
    *last = doc.object().value(QLatin1String("last")).toDouble();
}

bool Vault::writeTries(int failed, double last) const
{
    if (failed == 0) {
        QFile::remove(triesPath());
        return true;
    }
    QJsonObject o;
    o.insert(QStringLiteral("failed"), failed);
    o.insert(QStringLiteral("last"), last);
    return writeAtomic(triesPath(), QJsonDocument(o).toJson(QJsonDocument::Compact));
}

int Vault::failedTries() const
{
    int failed;
    double last;
    readTries(&failed, &last);
    return failed;
}

int Vault::waitSeconds() const
{
    int failed;
    double last;
    readTries(&failed, &last);
    if (failed < FreeTries)
        return 0;
    // 30 s, 60 s, 120 s ... capped at one hour (the exponent is capped so it cannot overflow)
    const int exponent = qMin(failed - FreeTries, 10);
    const double wait = qMin(double(BaseWaitSeconds) * double(1 << exponent), double(MaxWaitSeconds));
    const double t = now();
    if (last > t)               // the clock went backwards
        last = t;
    const double left = last + wait - t;
    return left <= 0 ? 0 : int(left + 0.5);
}

// A try is counted before the key is derived, so closing the app mid-try is not free.
Vault::Error Vault::countTry()
{
    if (waitSeconds() > 0)
        return TooManyTries;
    int failed;
    double last;
    readTries(&failed, &last);
    return writeTries(failed + 1, now()) ? NoError : WriteFailed;
}

// ---- key and header ------------------------------------------------------------------

bool Vault::kdfAcceptable(const Kdf &k) const
{
    // N a power of two inside the allowed range, bounded memory, a real salt
    return k.n >= m_options.minN && k.n <= (1u << 22) && (k.n & (k.n - 1)) == 0
        && k.r >= 1 && k.r <= 32 && k.p >= 1 && k.p <= 4
        && 128ull * k.r * k.n <= MaxScryptMemory && k.salt.size() >= 16;
}

bool Vault::deriveKey(const QString &pin, const Kdf &kdf, QByteArray *key) const
{
    return kdfAcceptable(kdf) && Crypto::scrypt(pin.toLatin1(), kdf.salt, kdf.n, kdf.r, kdf.p, key);
}

QByteArray Vault::header(const Kdf &kdf) const
{
    QJsonObject k;
    k.insert(QStringLiteral("name"), QStringLiteral("scrypt"));
    k.insert(QStringLiteral("n"), double(kdf.n));
    k.insert(QStringLiteral("r"), double(kdf.r));
    k.insert(QStringLiteral("p"), double(kdf.p));
    k.insert(QStringLiteral("salt"), QString::fromLatin1(kdf.salt.toBase64()));
    QJsonObject h;
    h.insert(QStringLiteral("v"), FormatVersion);
    h.insert(QStringLiteral("kdf"), k);
    // QJsonObject keeps its keys sorted, so the bytes are the same every time
    return QJsonDocument(h).toJson(QJsonDocument::Compact);
}

// ---- file ----------------------------------------------------------------------------

bool Vault::writeAtomic(const QString &path, const QByteArray &bytes)
{
    const QFileInfo info(path);
    const QString dir = info.absolutePath();
    QDir().mkpath(dir);
    ::chmod(QFile::encodeName(dir).constData(), 0700);
    const QByteArray tmp = QFile::encodeName(path + QLatin1String(".tmp"));
    ::unlink(tmp.constData());                          // a leftover may have other permissions
    const int fd = ::open(tmp.constData(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0)
        return false;
    bool ok = ::fchmod(fd, 0600) == 0;
    const char *p = bytes.constData();
    qint64 left = bytes.size();
    while (ok && left > 0) {
        const ssize_t n = ::write(fd, p, size_t(left));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            ok = false;
            break;
        }
        p += n;
        left -= n;
    }
    ok = ok && ::fsync(fd) == 0;
    ::close(fd);
    ok = ok && ::rename(tmp.constData(), QFile::encodeName(path).constData()) == 0;
    if (!ok) {
        ::unlink(tmp.constData());
        return false;
    }
    const int dfd = ::open(QFile::encodeName(dir).constData(), O_RDONLY);
    if (dfd >= 0) {
        ::fsync(dfd);
        ::close(dfd);
    }
    return true;
}

Vault::Error Vault::save()
{
    if (!unlocked())
        return IsLocked;
    QByteArray nonce;
    if (!Crypto::randomBytes(Crypto::NonceLength, &nonce))
        return CryptoMissing;           // a new nonce on every save
    const QByteArray hdr = header(m_kdf);
    QByteArray plain = QJsonDocument(m_data).toJson(QJsonDocument::Compact);
    QByteArray blob;
    const bool ok = Crypto::gcmEncrypt(m_key, nonce, hdr, plain, &blob);
    Crypto::wipe(&plain);
    if (!ok)
        return CryptoMissing;
    QJsonObject doc = QJsonDocument::fromJson(hdr).object();
    doc.insert(QStringLiteral("nonce"), QString::fromLatin1(nonce.toBase64()));
    doc.insert(QStringLiteral("data"), QString::fromLatin1(blob.toBase64()));
    return writeAtomic(m_path, QJsonDocument(doc).toJson(QJsonDocument::Indented)) ? NoError : WriteFailed;
}

Vault::Error Vault::create(const QString &pin)
{
    if (exists())
        return Exists;
    const Error fmt = checkPinFormat(pin);
    if (fmt != NoError)
        return fmt;
    if (!Crypto::available())
        return CryptoMissing;
    Kdf kdf{ m_options.scryptN, m_options.scryptR, m_options.scryptP, QByteArray() };
    if (!Crypto::randomBytes(16, &kdf.salt))
        return CryptoMissing;
    QByteArray key;
    if (!deriveKey(pin, kdf, &key))
        return CryptoMissing;
    m_key = key;
    m_kdf = kdf;
    m_salt = kdf.salt;
    m_data = QJsonObject();
    const Error e = save();
    if (e != NoError) {
        lock();
        return e;
    }
    writeTries(0, 0);
    return NoError;
}

Vault::Error Vault::unlock(const QString &pin)
{
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly))
        return Damaged;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    f.close();
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return Damaged;
    const QJsonObject o = doc.object();
    if (o.value(QLatin1String("v")).toInt(-1) != FormatVersion)
        return o.value(QLatin1String("v")).isDouble() ? NewerVersion : Damaged;
    const QJsonObject k = o.value(QLatin1String("kdf")).toObject();
    Kdf kdf;
    kdf.n = quint64(k.value(QLatin1String("n")).toDouble());
    kdf.r = quint32(k.value(QLatin1String("r")).toDouble());
    kdf.p = quint32(k.value(QLatin1String("p")).toDouble());
    kdf.salt = QByteArray::fromBase64(k.value(QLatin1String("salt")).toString().toLatin1());
    const QByteArray nonce = QByteArray::fromBase64(o.value(QLatin1String("nonce")).toString().toLatin1());
    const QByteArray blob = QByteArray::fromBase64(o.value(QLatin1String("data")).toString().toLatin1());
    if (k.value(QLatin1String("name")).toString() != QLatin1String("scrypt")
        || nonce.size() != Crypto::NonceLength || blob.size() < Crypto::TagLength || !kdfAcceptable(kdf))
        return Damaged;
    if (!Crypto::available())
        return CryptoMissing;

    const Error counted = countTry();
    if (counted != NoError)
        return counted;
    if (checkPinFormat(pin) == PinNotDigits || pin.isEmpty())
        return WrongPin;
    QByteArray key;
    if (!deriveKey(pin, kdf, &key))
        return CryptoMissing;
    QByteArray plain;
    if (!Crypto::gcmDecrypt(key, nonce, header(kdf), blob, &plain)) {
        Crypto::wipe(&key);
        return WrongPin;                // wrong PIN or a changed file: nothing is used
    }
    writeTries(0, 0);
    const QJsonDocument data = QJsonDocument::fromJson(plain);
    Crypto::wipe(&plain);
    if (!data.isObject()) {
        Crypto::wipe(&key);
        return Damaged;
    }
    m_key = key;
    m_kdf = kdf;
    m_salt = kdf.salt;
    m_data = data.object();
    return NoError;
}

Vault::Error Vault::changePin(const QString &oldPin, const QString &newPin)
{
    if (!unlocked())
        return IsLocked;
    const Error fmt = checkPinFormat(newPin);
    if (fmt != NoError)
        return fmt;
    const Error counted = countTry();   // same limit as unlock: an open vault is no free PIN oracle
    if (counted != NoError)
        return counted;
    QByteArray oldKey;
    if (!allDigits(oldPin) || !deriveKey(oldPin, m_kdf, &oldKey) || !Crypto::constantTimeEqual(oldKey, m_key)) {
        Crypto::wipe(&oldKey);
        return WrongPin;
    }
    Crypto::wipe(&oldKey);
    writeTries(0, 0);

    Kdf kdf{ m_options.scryptN, m_options.scryptR, m_options.scryptP, QByteArray() };
    if (!Crypto::randomBytes(16, &kdf.salt))
        return CryptoMissing;
    QByteArray key;
    if (!deriveKey(newPin, kdf, &key))
        return CryptoMissing;
    QByteArray prevKey = m_key;
    const Kdf prevKdf = m_kdf;
    const QByteArray prevSalt = m_salt;
    m_key = key;
    m_kdf = kdf;
    m_salt = kdf.salt;
    const Error e = save();
    if (e != NoError) {                 // the file still has the old PIN: keep using it
        m_key = prevKey;
        m_kdf = prevKdf;
        m_salt = prevSalt;
    } else {
        Crypto::wipe(&prevKey);
    }
    return e;
}

void Vault::deleteAll()
{
    lock();
    QFile::remove(m_path);
    QFile::remove(triesPath());
    QFile::remove(m_path + QLatin1String(".tmp"));
}
