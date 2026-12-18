// harbour-crypto-address-tracker, GPL-3.0-or-later. The encrypted file with the addresses, labels
// and cached balances. Same design as Card Wallet's vault: AES-256-GCM, key from the PIN with
// scrypt, new random salt when the PIN changes, header authenticated, atomic writes, a plain
// try counter file that slows PIN guessing through the app.
//
// File (version 1):
//   {"v":1, "kdf":{"name":"scrypt","n":262144,"r":8,"p":1,"salt":b64}, "nonce":b64, "data":b64}
// data = ciphertext + 16 byte tag of the JSON document; the header is the GCM additional data.
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <functional>

struct VaultOptions {
    quint64 scryptN = 1u << 18;     // about 0.7 s and 256 MB on a phone
    quint32 scryptR = 8;
    quint32 scryptP = 1;
    quint64 minN = 1u << 14;        // smallest N accepted from a file; tests lower both
    std::function<double()> clock;  // seconds since the epoch; default is the system clock
};

class Vault
{
public:
    enum Error {
        NoError = 0,
        PinNotDigits, PinTooShort, PinTooLong,
        Exists, Damaged, NewerVersion, IsLocked, WrongPin, TooManyTries,
        CryptoMissing, WriteFailed
    };

    typedef VaultOptions Options;

    enum {
        MinPin = 4,
        MaxPin = 32,
        FreeTries = 5,              // wrong PINs before the waiting starts
        BaseWaitSeconds = 30,       // then 30 s, 60 s, 120 s ... up to an hour
        MaxWaitSeconds = 3600
    };

    explicit Vault(const QString &path, const Options &options = Options());
    ~Vault();

    // stable code for the QML layer
    static QString errorCode(Error e);
    static Error checkPinFormat(const QString &pin);

    bool exists() const;
    bool unlocked() const { return !m_key.isEmpty(); }
    void lock();                        // forgets key and data

    int waitSeconds() const;            // until the next PIN try is allowed
    int failedTries() const;

    Error create(const QString &pin);
    // TooManyTries: *wait says how long; WrongPin: the try was counted
    Error unlock(const QString &pin);
    Error save();
    Error changePin(const QString &oldPin, const QString &newPin);
    void deleteAll();

    // the decrypted document; empty object while locked
    QJsonObject data() const { return m_data; }
    void setData(const QJsonObject &data) { m_data = data; }

    // the salt of the current file, for tests
    QByteArray salt() const { return m_salt; }
    QString path() const { return m_path; }
    QString triesPath() const { return m_path + QLatin1String(".tries"); }

private:
    struct Kdf { quint64 n; quint32 r, p; QByteArray salt; };
    bool deriveKey(const QString &pin, const Kdf &kdf, QByteArray *key) const;
    QByteArray header(const Kdf &kdf) const;
    bool kdfAcceptable(const Kdf &kdf) const;
    void readTries(int *failed, double *last) const;
    bool writeTries(int failed, double last) const;
    Error countTry();
    double now() const;
    static bool writeAtomic(const QString &path, const QByteArray &bytes);

    QString m_path;
    Options m_options;
    QByteArray m_key;
    Kdf m_kdf;
    QByteArray m_salt;
    QJsonObject m_data;
};
