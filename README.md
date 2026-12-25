# Crypto Address Tracker

A watch-only balance tracker for cryptocurrency addresses, for Sailfish OS. Bitcoin is
supported today; the code is organised around a small chain interface (`src/chain.h`) so that
other blockchains can be added later.

- List of addresses with optional labels. Add (paste-friendly, also `bitcoin:` links), edit
  the label, remove (press and hold an entry; a remorse timer allows undoing).
- Per address: confirmed balance, pending change (shown when non-zero, can be negative) and the
  fiat value (EUR by default, or USD). Header and cover: the total, its fiat value and the time
  of the last refresh. An address that could not be loaded shows an error, never zero, and the
  totals say they are incomplete. Switching the currency refreshes the price; a value is never
  shown with the other currency's price.
- Addresses are validated locally before they are saved or sent anywhere: base58check
  (`1...`, `3...`), bech32 (BIP173, `bc1q...`) and bech32m (BIP350, `bc1p...`), mainnet only, no
  duplicates.
- Pull-down menu: Refresh, Add address, Settings, Change PIN, Lock.
- **Background refresh.** While the app is running and unlocked (also in the background) it
  refreshes every 5, 15 (default), 30 or 60 minutes, or never. The timer is a `CLOCK_BOOTTIME`
  timerfd: it does not wake the sleeping device, and an interval missed during suspend fires
  once after resume. Refreshes never overlap and never run while the app is locked.
- **Watch-only.** The app never asks for or handles private keys or seed phrases.
- Multi-chain-ready: blockchains implement the `Chain` interface (`src/chain.h`). Bitcoin is
  the only implementation so far.

## Privacy

Balances come from an [Esplora](https://github.com/Blockstream/esplora)-compatible API,
`https://mempool.space/api` by default, and the price from Kraken's public ticker
(`https://api.kraken.com/0/public/Ticker?pair=XBTEUR` or `XBTUSD`). **The server sees every
address in your list, together, from your IP address.** What the app does about it:

- **Own server.** Settings let you set another Esplora/mempool API base URL (http or https),
  for example your own mempool instance.
- **Fallback.** If the default server fails (network error, timeout, HTTP 429 or 5xx) the
  request is retried once with `https://blockstream.info/api`, through the same proxy. A server
  you set yourself, or an onion server, is never replaced by a third party.
- **Proxy (off by default).** Settings: SOCKS5 or HTTP proxy, host and port, with a *Tor preset*
  (SOCKS5 `127.0.0.1:9050`). It applies to all requests, balances and price. With SOCKS5 host
  names are resolved by the proxy (no local DNS lookup). If the proxy is unreachable the request
  fails with an error; the app never falls back to a direct connection. The same
  applies to a saved proxy setting that is no longer valid: requests are refused ("Check the
  proxy settings") until you correct it in Settings.
- **Tor circuits.** With SOCKS5 each request uses a new random user name and password, so Tor's
  default `IsolateSOCKSAuth` puts every address (and the price request) on its own circuit.
  The app does not include or start Tor: run it yourself (or any SOCKS5 proxy).
- **Onion server.** The *mempool.space onion* preset sets
  `http://mempoolhqx4isw62xs7abwphsq7ldayuidyx2v2oethdhhj6mlo2r6ad.onion/api`, the address
  mempool.space announces in its `Onion-Location` response header. `.onion` bases are accepted
  only together with a SOCKS5 proxy.
- **Timing.** Requests are sequential, in a new random address order for every refresh, with a
  random 0.3-1.5 s pause between them and a 15 s timeout, and carry only the generic
  `User-Agent: harbour-crypto-address-tracker/<version>`.

A proxy or Tor hides who you are, not which addresses are asked for together; separate circuits
make linking them harder.

## Security

- **PIN.** 4-32 digits, chosen on the first start; asked at every start. The app locks only when
  it ends or when you choose Lock; going to the background does not lock it. Wrong PINs: 5 free
  tries, then 30 s, 1 min, 2 min ... (up to an hour). *Forgot PIN?* deletes the data after a
  confirmation.
- **Lock when leaving the foreground** (Settings, off by default). With the default the app
  locks only on exit or Lock. When switched on it locks as soon as it is no longer the active
  app (also if a PIN check ends after you switched away): key and decrypted data are dropped,
  the cover shows only the lock state and background refresh stops until you enter the PIN.
  Turning it on needs no PIN; the setting is reachable only while unlocked.
- **Encrypted store.** Addresses, labels and cached balances exist only in one encrypted file
  (`addresses.json` in the app's data directory): AES-256-GCM, key from the PIN with scrypt
  (N=2^18, r=8, p=1) and a random 16-byte salt; a new salt (and nonce) whenever the file is
  written with a new PIN; the header is authenticated, so a modified file is refused. Writes
  are atomic (temporary file, then rename). Only non-secret settings (currency, interval, server
  URL, proxy) are kept in the normal settings file.
- Key derivation runs on a worker thread with a busy indicator; it uses about 256 MB briefly.
- Encryption uses the system OpenSSL through plain EVP calls that exist in both OpenSSL 1.1.1 and 3
  (AES-256-GCM, `EVP_PBE_scrypt`, `RAND_bytes`), so the encrypted file is the same with either.
  The release RPMs are built in CI against the 4.6.0.13 SDK target, which links `libcrypto.so.1.1`
  (still shipped as a compatibility library on newer releases). They are device-tested on
  Sailfish OS 5.2 only; the package requirements are satisfiable from 4.4 upwards, but 4.x and 5.0
  to 5.1 have not been tried. The Harbour validator rejects `libcrypto.so.1.1` as deprecated, so
  these RPMs are not suitable for a Harbour store submission.
- **Limits.** The PIN try counter is a plain file: someone who can copy the encrypted file can
  guess PINs offline at scrypt speed, so a short PIN is weak against that. While the app is
  unlocked the data is in memory. The sailjail sandbox gives the app only the *Internet*
  permission.

## Build

Qt 5.6 C++ and QML with Sailfish Silica, packaged with `rpm/harbour-crypto-address-tracker.spec`.
Build for the target device in the Sailfish OS SDK (`mb2 build`), or on the device itself:

```sh
ver=$(sed -n 's/^Version:[[:space:]]*//p' rpm/harbour-crypto-address-tracker.spec)
mkdir -p pkg/harbour-crypto-address-tracker-$ver
git archive HEAD | tar -x -C pkg/harbour-crypto-address-tracker-$ver
tar -cjf ~/rpmbuild/SOURCES/harbour-crypto-address-tracker-$ver.tar.bz2 -C pkg harbour-crypto-address-tracker-$ver
rpmbuild -bb --define '__os_install_post /usr/lib/rpm/brp-compress; /usr/lib/rpm/brp-strip /usr/bin/strip' \
    --define 'debug_package %{nil}' rpm/harbour-crypto-address-tracker.spec
```

(The `__os_install_post` override works around BusyBox `xargs` lacking `-d` in the default
post-install step.)

## Install

```sh
devel-su pkcon install-local harbour-crypto-address-tracker-*.aarch64.rpm
```

On first launch Sailfish asks to allow the app's *Internet* permission (it needs nothing else).

## Usage

Choose a PIN on the first start. Pull down for **Refresh**, **Add address** (paste the address,
optionally give a label), **Settings** (currency, refresh interval, server, proxy),
**Change PIN** and **Lock**. Tap an entry to see its transaction history (net amount per transaction, date, confirmations, fee, fiat value at the *current* price; **Load more** for older ones; press and hold a transaction to copy its ID or, with the built-in mempool.space server and no proxy, open it in the browser). History is fetched only when the page opens, on pull-down refresh and on Load more, and is kept in memory only. Press and hold an entry to edit its label or remove it. The cover
shows the fiat total, the BTC total and the last refresh, with a refresh action; while locked it
shows only the lock state.

## Tests

Offline unit tests (Qt Test; needs `qt5-qttest-devel`): address validation with the BIP173 and
BIP350 vectors, sats formatting, Esplora and Kraken parsing, transaction history (net amounts, pagination, confirmations), the fallback rule, proxy
validation, per-request SOCKS credentials, no direct fallback, the refresh schedule (no overlap,
nothing while locked) and the encrypted vault (round trip, wrong PIN, tampering, salt change,
backoff, clearing on lock; reduced scrypt cost in tests only).

```sh
cd tests && qmake && make && ./tst_tracker
```

The Finnish translation is in `translations/harbour-crypto-address-tracker-fi.ts`; update the
catalogue with `lupdate harbour-crypto-address-tracker.pro`.

## Not affiliated

Not affiliated with mempool.space, Blockstream or Kraken. Not financial advice.

## Contributing

Open a pull request against `main` (never push directly to `main`). Use
[Conventional Commits](https://www.conventionalcommits.org/) for commit and PR titles, for
example `feat: ...` or `fix: ...`, and run the tests above first. See `AGENTS.md` for details.

## Support

If you find the app useful you can support the author through the Sponsor button on GitHub.

License: GPL-3.0-or-later (see `LICENSE`).
