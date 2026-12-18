TARGET = harbour-crypto-address-tracker

CONFIG += sailfishapp sailfishapp_i18n c++11
QT += network
PKGCONFIG += libcrypto

# the version comes from the spec, for the User-Agent
APP_VERSION = $$system(sed -n 's/^Version:[[:space:]]*//p' $$PWD/rpm/harbour-crypto-address-tracker.spec)
!isEmpty(APP_VERSION): DEFINES += APP_VERSION=\\\"$$APP_VERSION\\\"

TRANSLATIONS += translations/$${TARGET}-fi.ts

SOURCES += src/main.cpp src/addresstracker.cpp src/bitcoinaddress.cpp src/bitcoinchain.cpp src/privacy.cpp \
    src/esplora.cpp src/kraken.cpp src/crypto.cpp src/vault.cpp src/refreshschedule.cpp
HEADERS += src/addresstracker.h src/bitcoinaddress.h src/chain.h src/esplora.h src/kraken.h src/privacy.h src/crypto.h src/vault.h src/refreshschedule.h

DISTFILES += qml/harbour-crypto-address-tracker.qml \
    qml/pages/*.qml \
    qml/cover/*.qml \
    qml/js/*.js \
    harbour-crypto-address-tracker.desktop \
    rpm/harbour-crypto-address-tracker.spec \
    translations/*.ts

SAILFISHAPP_ICONS = 86x86 108x108 128x128 172x172
