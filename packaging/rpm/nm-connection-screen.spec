# Version is injected by packaging/rpm/Makefile via `zfr version`.
# RPM Version cannot contain '-'; use `zfr version -r` (hyphens → '_').
# srcversion is the unsanitized Meson/git version and names the tarball.
%{!?version:%global version 0.0.0}
%{!?srcversion:%global srcversion %{version}}

Name:           nm-connection-screen
Version:        %{version}
Release:        1%{?dist}
Summary:        Touchscreen NetworkManager connection manager

License:        AGPL-3.0-or-later
URL:            https://github.com/lenik/nm-connection-screen
Packager:       Lenik <nm-connection-screen@bodz.net>
Source0:        %{name}-%{srcversion}.tar.xz

BuildRequires:  meson
BuildRequires:  ninja-build
BuildRequires:  pkgconf
BuildRequires:  asciidoctor
BuildRequires:  pkgconfig(bas-c)
BuildRequires:  pkgconfig(gtk4)
BuildRequires:  pkgconfig(libnm)
BuildRequires:  pkgconfig(json-glib-1.0)
BuildRequires:  pkgconfig(libqrencode)
BuildRequires:  cups-devel

Requires:       NetworkManager

%description
nm-connection-screen is a GTK4 front-end for NetworkManager aimed at
touchscreens. It groups connections, tracks usage history and frequent
links, supports custom icons, and offers a NetStumbler-style Wi-Fi scan
view with signal timelines and channel occupancy maps.

%prep
%setup -q -n %{name}-%{srcversion}

%build
meson setup build \
    --prefix=%{_prefix} \
    --bindir=%{_bindir} \
    --datadir=%{_datadir} \
    --mandir=%{_mandir} \
    --sysconfdir=%{_sysconfdir} \
    --localstatedir=%{_localstatedir} \
    --buildtype=plain
meson compile -C build

%install
meson install -C build --destdir=%{buildroot}

%files
%{_bindir}/nm-connection-screen
%{_bindir}/nmcs
%{_datadir}/applications/nm-connection-screen.desktop
%{_datadir}/bash-completion/completions/nm-connection-screen
%{_mandir}/man1/nm-connection-screen.1*
%{_datadir}/nm-connection-screen/
%{_datadir}/locale/*/LC_MESSAGES/nm-connection-screen.mo
%{_mandir}/*/man1/nm-connection-screen.1*
%{_datadir}/doc/nm-connection-screen/
%{_prefix}/lib/udev/rules.d/99-aclas-label-printer.rules
%changelog
* Fri Dec 04 2026 Lenik <nm-connection-screen@bodz.net>
- GTK4 NetworkManager touchscreen UI with groups, history, icons, and Wi-Fi scanner.
