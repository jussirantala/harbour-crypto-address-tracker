// harbour-crypto-address-tracker, GPL-3.0-or-later. AES-256-GCM, scrypt and random bytes from
// the system OpenSSL (libcrypto, 1.1.1 or 3: only calls available in both are used; linked directly).
#pragma once

#include <QByteArray>
#include <QString>

namespace Crypto {

const int KeyLength = 32;
const int NonceLength = 12;
const int TagLength = 16;

// always true now that libcrypto is linked; kept so callers can report a missing library
bool available(QString *detail = nullptr);

bool randomBytes(int count, QByteArray *out);

// scrypt(pin, salt, N, r, p) -> 32 byte key; false on failure (bad parameters, no memory)
bool scrypt(const QByteArray &password, const QByteArray &salt, quint64 n, quint32 r, quint32 p, QByteArray *key);

// ciphertext followed by the 16 byte tag
bool gcmEncrypt(const QByteArray &key, const QByteArray &nonce, const QByteArray &aad,
                const QByteArray &plaintext, QByteArray *cipherAndTag);

// false when the tag does not match (wrong key or changed data): *plaintext is left empty
bool gcmDecrypt(const QByteArray &key, const QByteArray &nonce, const QByteArray &aad,
                const QByteArray &cipherAndTag, QByteArray *plaintext);

bool constantTimeEqual(const QByteArray &a, const QByteArray &b);

// overwrite the bytes before the buffer is released
void wipe(QByteArray *bytes);

} // namespace Crypto
