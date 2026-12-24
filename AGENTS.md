# AGENTS.md

Crypto Address Tracker (`harbour-crypto-address-tracker`): a watch-only crypto address balance
tracker for Sailfish OS (Qt 5.6 C++ and QML with Sailfish Silica). Bitcoin is supported; chains
implement the `Chain` interface in `src/chain.h`. Addresses are stored in a PIN-encrypted vault,
and a SOCKS5/HTTP proxy (Tor preset) is supported. License: GPL-3.0-or-later.

## Layout
- `src/`: C++ backend (address validation, Esplora and Kraken clients, privacy/proxy rules,
  crypto and vault, refresh schedule, `AddressTracker` exposed to QML, `main.cpp`).
- `qml/`: UI. `harbour-crypto-address-tracker.qml`, `pages/`, `cover/`, `js/`.
- `tests/`: offline Qt Test suite (`tests.pro`, `tst_tracker.cpp`).
- `translations/`: Qt `.ts` catalogue. The Finnish translation is written by the maintainer;
  do not write or machine-translate Finnish text, leave entries `type="unfinished"`.
- `rpm/`: RPM spec. `icons/`, `tools/make_icon.py`: app icons.

## Build and test (on the phone, BusyBox shell)
- Qt is **5.6**: avoid newer Qt APIs (for example `QTemporaryDir::filePath` is 5.9+).
- Tests (needs `qt5-qttest-devel`, OpenSSL dev headers): `cd tests && qmake && make && ./tst_tracker`
- RPM (`__os_install_post` override works around BusyBox `xargs` lacking `-d`):
  ```sh
  ver=$(sed -n 's/^Version:[[:space:]]*//p' rpm/harbour-crypto-address-tracker.spec)
  mkdir -p pkg/harbour-crypto-address-tracker-$ver
  git archive HEAD | tar -x -C pkg/harbour-crypto-address-tracker-$ver
  tar -cjf ~/rpmbuild/SOURCES/harbour-crypto-address-tracker-$ver.tar.bz2 -C pkg harbour-crypto-address-tracker-$ver
  rpmbuild -bb --define '__os_install_post /usr/lib/rpm/brp-compress; /usr/lib/rpm/brp-strip /usr/bin/strip' \
      --define 'debug_package %{nil}' rpm/harbour-crypto-address-tracker.spec
  ```
- Never commit `output/`, `build/`, `*.rpm`, object files or the test binary (see `.gitignore`).

## Conventions
- Never handle private keys or seed phrases; the app is watch-only.
- Keep the app's only permission *Internet*; do not weaken the privacy rules (no direct
  fallback when a proxy is set, no third-party replacement of a user-set server).
- Conventional Commits, for example:
  - `feat: add Litecoin chain`
  - `fix: keep the error state when a refresh fails`
  - `docs: describe the Tor preset`
  - `chore: bump version`
- **PRs to main, never push directly to main.**
