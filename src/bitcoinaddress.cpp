// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include "bitcoinaddress.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QVector>

namespace {

const char Base58Alphabet[] = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
const char Bech32Charset[] = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
const quint32 Bech32Const = 1;
const quint32 Bech32mConst = 0x2bc830a3;

bool base58CheckValid(const QString &s)
{
    if (s.size() < 26 || s.size() > 35)
        return false;
    QByteArray bytes;                       // big-endian magnitude
    for (int i = 0; i < s.size(); ++i) {
        const ushort ch = s.at(i).unicode();
        int digit = -1;
        if (ch < 128) {
            for (int k = 0; k < 58; ++k) {
                if (Base58Alphabet[k] == char(ch)) { digit = k; break; }
            }
        }
        if (digit < 0)
            return false;
        int carry = digit;
        for (int j = bytes.size() - 1; j >= 0; --j) {
            carry += int(uchar(bytes[j])) * 58;
            bytes[j] = char(carry & 0xff);
            carry >>= 8;
        }
        while (carry > 0) {
            bytes.prepend(char(carry & 0xff));
            carry >>= 8;
        }
    }
    int zeros = 0;
    while (zeros < s.size() && s.at(zeros) == QLatin1Char('1'))
        ++zeros;
    const QByteArray decoded = QByteArray(zeros, '\0') + bytes;
    if (decoded.size() != 25)
        return false;
    const uchar version = uchar(decoded[0]);
    if (version != 0x00 && version != 0x05)
        return false;
    const QByteArray payload = decoded.left(21);
    const QByteArray hash = QCryptographicHash::hash(
        QCryptographicHash::hash(payload, QCryptographicHash::Sha256), QCryptographicHash::Sha256);
    return hash.left(4) == decoded.mid(21);
}

quint32 bech32Polymod(const QVector<int> &values)
{
    static const quint32 gen[5] = { 0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3 };
    quint32 chk = 1;
    for (int v : values) {
        const quint32 top = chk >> 25;
        chk = ((chk & 0x1ffffff) << 5) ^ quint32(v);
        for (int i = 0; i < 5; ++i) {
            if ((top >> i) & 1)
                chk ^= gen[i];
        }
    }
    return chk;
}

// 5-bit groups to bytes without padding; false when the padding is not zero or too long
bool convertBits5to8(const QVector<int> &in, QByteArray *out)
{
    quint32 acc = 0;
    int bits = 0;
    for (int v : in) {
        acc = (acc << 5) | quint32(v);
        bits += 5;
        while (bits >= 8) {
            bits -= 8;
            out->append(char((acc >> bits) & 0xff));
        }
    }
    return bits < 5 && ((acc << (8 - bits)) & 0xff) == 0;
}

bool bech32Valid(const QString &s)
{
    if (s.size() > 90)
        return false;
    bool hasLower = false, hasUpper = false;
    for (QChar c : s) {
        if (c.unicode() < 33 || c.unicode() > 126)
            return false;
        if (c.isLower()) hasLower = true;
        if (c.isUpper()) hasUpper = true;
    }
    if (hasLower && hasUpper)
        return false;
    const QString lower = s.toLower();
    if (!lower.startsWith(QLatin1String("bc1")))
        return false;
    const int sep = 2;                       // hrp "bc" is followed by "1"
    QVector<int> data;
    for (int i = sep + 1; i < lower.size(); ++i) {
        int idx = -1;
        for (int k = 0; k < 32; ++k) {
            if (Bech32Charset[k] == lower.at(i).toLatin1()) { idx = k; break; }
        }
        if (idx < 0)
            return false;
        data.append(idx);
    }
    if (data.size() < 7)                    // version + program + 6 checksum symbols
        return false;
    QVector<int> values;                    // hrp "bc" expanded, then the data part
    values << ('b' >> 5) << ('c' >> 5) << 0 << ('b' & 31) << ('c' & 31);
    values += data;
    const quint32 polymod = bech32Polymod(values);
    const int version = data.at(0);
    QByteArray program;
    if (!convertBits5to8(data.mid(1, data.size() - 7), &program))
        return false;
    if (version == 0)
        return polymod == Bech32Const && (program.size() == 20 || program.size() == 32);
    if (version == 1)
        return polymod == Bech32mConst && program.size() == 32;
    return false;
}

} // namespace

namespace BitcoinAddress {

QString normalize(const QString &input)
{
    QString s = input.trimmed();
    if (s.startsWith(QLatin1String("bitcoin:"), Qt::CaseInsensitive))
        s = s.mid(8);
    const int q = s.indexOf(QLatin1Char('?'));
    if (q >= 0)
        s = s.left(q);
    s = s.trimmed();
    // bech32 is case-insensitive but must not be mixed: lower-case only a uniform string,
    // so that a mixed-case address stays invalid
    if (s.startsWith(QLatin1String("bc1"), Qt::CaseInsensitive) && (s == s.toLower() || s == s.toUpper()))
        s = s.toLower();
    return s;
}

Check check(const QString &address)
{
    if (address.isEmpty())
        return Check::Empty;
    if (address.startsWith(QLatin1Char('1')) || address.startsWith(QLatin1Char('3')))
        return base58CheckValid(address) ? Check::Valid : Check::Invalid;
    if (address.startsWith(QLatin1String("bc1"), Qt::CaseInsensitive))
        return bech32Valid(address) ? Check::Valid : Check::Invalid;
    return Check::Invalid;
}

bool isValid(const QString &address)
{
    return check(address) == Check::Valid;
}

} // namespace BitcoinAddress
