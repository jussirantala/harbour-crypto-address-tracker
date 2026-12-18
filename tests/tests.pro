# Offline unit tests: address validation, formatting, Esplora and Kraken parsing, fallback rule.
#   cd tests && qmake && make && ./tst_tracker
TEMPLATE = app
TARGET = tst_tracker
QT = core network testlib
CONFIG += link_pkgconfig
PKGCONFIG += libcrypto
CONFIG += console testcase c++11
CONFIG -= app_bundle
SOURCES += tst_tracker.cpp ../src/bitcoinaddress.cpp ../src/bitcoinchain.cpp ../src/esplora.cpp ../src/kraken.cpp ../src/privacy.cpp \
    ../src/crypto.cpp ../src/vault.cpp ../src/refreshschedule.cpp ../src/addresstracker.cpp
HEADERS += ../src/bitcoinaddress.h ../src/chain.h ../src/esplora.h ../src/kraken.h ../src/privacy.h \
    ../src/crypto.h ../src/vault.h ../src/refreshschedule.h ../src/addresstracker.h
