// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include "crypto.h"

#include <openssl/evp.h>
#include <openssl/rand.h>

namespace Crypto {

namespace {

const unsigned char *bytes(const QByteArray &b)
{
    return reinterpret_cast<const unsigned char *>(b.constData());
}

} // namespace

bool available(QString *detail)
{
    if (detail)
        detail->clear();
    return true;                // linked directly: libcrypto.so.3 is a required library of the package
}

bool randomBytes(int count, QByteArray *out)
{
    QByteArray buf(count, '\0');
    if (RAND_bytes(reinterpret_cast<unsigned char *>(buf.data()), count) != 1)
        return false;
    *out = buf;
    return true;
}

bool scrypt(const QByteArray &password, const QByteArray &salt, quint64 n, quint32 r, quint32 p, QByteArray *key)
{
    QByteArray buf(KeyLength, '\0');
    const quint64 maxmem = 128ull * r * n * p + 64ull * 1024 * 1024;
    const int rc = EVP_PBE_scrypt(password.constData(), size_t(password.size()), bytes(salt), size_t(salt.size()),
                                  n, r, p, maxmem, reinterpret_cast<unsigned char *>(buf.data()), size_t(KeyLength));
    if (rc != 1)
        return false;
    *key = buf;
    return true;
}

bool gcmEncrypt(const QByteArray &key, const QByteArray &nonce, const QByteArray &aad,
                const QByteArray &plaintext, QByteArray *cipherAndTag)
{
    if (key.size() != KeyLength || nonce.size() != NonceLength)
        return false;
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx)
        return false;
    bool ok = false;
    QByteArray out(plaintext.size() + 16, '\0');
    int n = 0, total = 0;
    QByteArray tag(TagLength, '\0');
    do {
        if (EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1) break;
        if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, NonceLength, nullptr) != 1) break;
        if (EVP_EncryptInit_ex(ctx, nullptr, nullptr, bytes(key), bytes(nonce)) != 1) break;
        if (!aad.isEmpty() && EVP_EncryptUpdate(ctx, nullptr, &n, bytes(aad), aad.size()) != 1) break;
        if (EVP_EncryptUpdate(ctx, reinterpret_cast<unsigned char *>(out.data()), &n, bytes(plaintext), plaintext.size()) != 1) break;
        total = n;
        unsigned char fin[16];
        if (EVP_EncryptFinal_ex(ctx, fin, &n) != 1) break;
        if (n != 0) break;      // GCM produces no final block
        if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, TagLength, tag.data()) != 1) break;
        ok = true;
    } while (false);
    EVP_CIPHER_CTX_free(ctx);
    if (!ok)
        return false;
    out.truncate(total);
    *cipherAndTag = out + tag;
    return true;
}

bool gcmDecrypt(const QByteArray &key, const QByteArray &nonce, const QByteArray &aad,
                const QByteArray &cipherAndTag, QByteArray *plaintext)
{
    plaintext->clear();
    if (key.size() != KeyLength || nonce.size() != NonceLength || cipherAndTag.size() < TagLength)
        return false;
    const QByteArray cipher = cipherAndTag.left(cipherAndTag.size() - TagLength);
    QByteArray tag = cipherAndTag.right(TagLength);
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx)
        return false;
    bool ok = false;
    QByteArray out(cipher.size() + 16, '\0');
    int n = 0, total = 0;
    do {
        if (EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1) break;
        if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, NonceLength, nullptr) != 1) break;
        if (EVP_DecryptInit_ex(ctx, nullptr, nullptr, bytes(key), bytes(nonce)) != 1) break;
        if (!aad.isEmpty() && EVP_DecryptUpdate(ctx, nullptr, &n, bytes(aad), aad.size()) != 1) break;
        if (EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char *>(out.data()), &n, bytes(cipher), cipher.size()) != 1) break;
        total = n;
        if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, TagLength, tag.data()) != 1) break;
        unsigned char fin[16];
        if (EVP_DecryptFinal_ex(ctx, fin, &n) != 1) break;      // tag mismatch: wrong key or changed data
        ok = true;
    } while (false);
    EVP_CIPHER_CTX_free(ctx);
    if (!ok) {
        wipe(&out);
        return false;
    }
    out.truncate(total);
    *plaintext = out;
    return true;
}

bool constantTimeEqual(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (int i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a.at(i)) ^ static_cast<unsigned char>(b.at(i));
    return diff == 0;
}

void wipe(QByteArray *bytes)
{
    if (!bytes->isEmpty()) {
        volatile char *p = bytes->data();      // detaches first, so shared copies are untouched
        for (int i = 0; i < bytes->size(); ++i)
            p[i] = 0;
    }
    bytes->clear();
}

} // namespace Crypto
