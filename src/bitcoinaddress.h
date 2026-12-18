// harbour-crypto-address-tracker, GPL-3.0-or-later. Local validation of mainnet Bitcoin addresses.
#pragma once

#include <QString>

namespace BitcoinAddress {

enum class Check {
    Valid,
    Empty,
    Invalid,        // not a mainnet address, wrong characters, length or checksum
};

// Trims whitespace and drops a "bitcoin:" prefix and "?query" (pasted payment URIs).
// An all-upper-case bech32 address (QR codes) is lower-cased; mixed case is left as is.
QString normalize(const QString &input);

// Mainnet only: base58check P2PKH ("1...") and P2SH ("3..."), bech32 (BIP173) witness
// version 0 with a 20 or 32 byte program ("bc1q..."), bech32m (BIP350) witness version 1
// with a 32 byte program ("bc1p..."). Expects a normalized string.
Check check(const QString &address);

bool isValid(const QString &address);

} // namespace BitcoinAddress
