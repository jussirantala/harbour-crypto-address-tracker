#!/bin/bash
# Runs inside the Sailfish OS Platform SDK container (coderus/sailfishos-platform-sdk-*):
# unit tests under sb2 (qemu), then the RPM. Used by tools/build-on-jaska.sh and CI.
#
#   tools/sdk-build.sh SRC_DIR OUT_DIR TARGET      e.g. /share /share/output SailfishOS-5.2.0.15-aarch64
#
# Env: SKIP_TESTS=1 skips the unit tests.
#
# mb2 build is not used: it needs sudo for its target snapshot, and sudo fails in some
# setups (PAM error). This does the same by hand: build deps into the target, rpmbuild.
set -euo pipefail

SRC=$1 OUT=$2 TARGET=$3
NAME=harbour-crypto-address-tracker
SPEC=rpm/$NAME.spec

rm -rf ~/build && mkdir -p ~/build && cp -a "$SRC/." ~/build/ && cd ~/build
rm -rf output build tests/tst_tracker          # stale artefacts from the host

if [ -z "${SKIP_TESTS:-}" ]; then
    echo ">> unit tests ($TARGET)"
    echo ">> OpenSSL libraries in $TARGET"
    sb2 -t "$TARGET" sh -c 'ls -l /usr/lib*/libcrypto.so* /lib*/libcrypto.so* 2>/dev/null || true'
    sb2 -t "$TARGET" -m sdk-install -R zypper -n -q in qt5-qttest-devel openssl-devel >/dev/null
    sb2 -t "$TARGET" sh -c 'ls -l /usr/lib*/libcrypto.so* 2>/dev/null; pkg-config --modversion libcrypto' || true
    rm -rf ~/tests-build && mkdir -p ~/tests-build && cd ~/tests-build   # sb2 does not map /tmp
    sb2 -t "$TARGET" qmake ../build/tests/tests.pro >/dev/null
    sb2 -t "$TARGET" make -s -j"$(nproc)" >/dev/null
    sb2 -t "$TARGET" ./tst_tracker
    cd ~/build
fi

echo ">> build dependencies"
# shellcheck disable=SC2046  # one argument per BuildRequires
sb2 -t "$TARGET" -m sdk-install -R zypper -n -q in \
    $(sed -n 's/^BuildRequires:[[:space:]]*//p' "$SPEC" | sed 's/[[:space:]]*>=.*//') >/dev/null

echo ">> rpmbuild"
ver=$(sed -n 's/^Version:[[:space:]]*//p' "$SPEC")
rm -rf ~/rpmbuild ~/pkg && mkdir -p ~/rpmbuild/SOURCES ~/pkg
cp -a ~/build ~/pkg/"$NAME-$ver"
tar -cjf ~/rpmbuild/SOURCES/"$NAME-$ver".tar.bz2 -C ~/pkg "$NAME-$ver"
sb2 -t "$TARGET" -m sdk-build rpmbuild -bb --define "_topdir $HOME/rpmbuild" "$SPEC"

mkdir -p "$OUT"
cp ~/rpmbuild/RPMS/*/"$NAME"-[0-9]*.rpm "$OUT/"
ls -l "$OUT"
