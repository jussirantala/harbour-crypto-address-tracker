// harbour-crypto-address-tracker, GPL-3.0-or-later. The fiat currencies the values can be shown in.
#pragma once

#include <QLocale>
#include <QString>
#include <QStringList>

namespace Currency {

inline QStringList codes() { return QStringList() << QStringLiteral("EUR") << QStringLiteral("USD"); }
inline bool isSupported(const QString &code) { return codes().contains(code); }
inline QString defaultCode() { return QStringLiteral("EUR"); }

inline QString symbol(const QString &code)
{
    return code == QLatin1String("USD") ? QStringLiteral("$") : QStringLiteral("€");
}

// EUR after the number ("1,234.50 €"), USD before it ("$1,234.50"); the digits follow the locale
inline QString format(double value, const QString &code, const QLocale &loc = QLocale())
{
    const QString number = loc.toString(value, 'f', 2);
    return code == QLatin1String("USD") ? symbol(code) + number : number + QLatin1Char(' ') + symbol(code);
}

} // namespace Currency
