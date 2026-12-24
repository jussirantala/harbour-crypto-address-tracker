Name:       harbour-crypto-address-tracker
Summary:    Watch-only balances of crypto addresses
Version:    0.1.1
Release:    1
License:    GPL-3.0-or-later
URL:        https://github.com/jussirantala/harbour-crypto-address-tracker
Source0:    %{name}-%{version}.tar.bz2
BuildRequires:  pkgconfig(sailfishapp) >= 1.0.2
BuildRequires:  pkgconfig(Qt5Core)
BuildRequires:  pkgconfig(Qt5Qml)
BuildRequires:  pkgconfig(Qt5Quick)
BuildRequires:  pkgconfig(Qt5Network)
BuildRequires:  pkgconfig(libcrypto)
BuildRequires:  qt5-qttools-linguist
BuildRequires:  desktop-file-utils

%description
Keeps a list of public cryptocurrency addresses (Bitcoin for now) with optional labels and
shows their confirmed balance, pending change and fiat value (EUR or USD), plus the total. Watch-only:
no private keys, no seed phrases. Balances come from an Esplora API (mempool.space, with
blockstream.info as fallback, or your own server) and the price from Kraken's public ticker.

%prep
%setup -q -n %{name}-%{version}

%build
%qmake5
make %{?_smp_mflags}

%install
rm -rf %{buildroot}
%qmake5_install
strip --strip-unneeded %{buildroot}%{_bindir}/%{name}
desktop-file-install --delete-original --dir %{buildroot}%{_datadir}/applications \
    %{buildroot}%{_datadir}/applications/*.desktop

%files
%defattr(-,root,root,-)
%{_bindir}/%{name}
%{_datadir}/%{name}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.png
