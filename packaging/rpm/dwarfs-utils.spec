# Version is injected by packaging/rpm/Makefile via `zfr version`.
# RPM Version cannot contain '-'; use `zfr version -r` (hyphens → '_').
# srcversion is the unsanitized Meson/git version and names the tarball.
%{!?version:%global version 0.0.0}
%{!?srcversion:%global srcversion %{version}}

Name:           dwarfs-utils
Version:        %{version}
Release:        1%{?dist}
Summary:        File-manager helper and CLI converters for DwarFS images

License:        AGPL-3.0-or-later
URL:            https://github.com/lenik/dwarfs-utils
Packager:       Lenik <dwarfs-utils@bodz.net>
Source0:        %{name}-%{srcversion}.tar.xz

BuildRequires:  gcc
BuildRequires:  gcc-c++
BuildRequires:  meson
BuildRequires:  ninja-build
BuildRequires:  pkgconf
BuildRequires:  asciidoctor
BuildRequires:  wxGTK-devel
BuildRequires:  pkgconfig(bas-c)
BuildRequires:  pkgconfig(fdmux)

%description
Desktop suite for DwarFS filesystem images: native wxWidgets Viewer and
Archiver GUIs, dwarfs-fm helper, sqxz2dw/iso2dw/zip2dw converters,
MIME/desktop data, and optional Caja/Nemo extensions.

%prep
%setup -q -n %{name}-%{srcversion}

%build
meson setup build \
    --prefix=%{_prefix} \
    --bindir=%{_bindir} \
    --datadir=%{_datadir} \
    --libdir=%{_libdir} \
    --mandir=%{_mandir} \
    --sysconfdir=%{_sysconfdir} \
    --localstatedir=%{_localstatedir} \
    --buildtype=plain
meson compile -C build

%install
meson install -C build --destdir=%{buildroot}
rm -rf %{buildroot}%{_libdir}/caja %{buildroot}%{_libdir}/nemo \
       %{buildroot}/usr/lib/*/caja %{buildroot}/usr/lib/*/nemo

%files
%{_bindir}/dwarfs-fm
%{_bindir}/dwarfs-viewer
%{_bindir}/dwarfs-archiver
%{_bindir}/sqxz2dw
%{_bindir}/iso2dw
%{_bindir}/zip2dw
%{_datadir}/bash-completion/completions/dwarfs-fm
%{_datadir}/applications/dwarfs-viewer.desktop
%{_datadir}/applications/dwarfs-archiver.desktop
%{_mandir}/man1/dwarfs-fm.1*
%{_mandir}/man1/dwarfs-viewer.1*
%{_mandir}/man1/dwarfs-archiver.1*
%{_mandir}/man1/sqxz2dw.1*
%{_mandir}/man1/iso2dw.1*
%{_mandir}/man1/zip2dw.1*
%{_datadir}/mime/*
%{_datadir}/locale/*/LC_MESSAGES/dwarfs-utils.mo
%{_datadir}/doc/dwarfs-utils/

%changelog
* Fri Dec 18 2026 Lenik <dwarfs-utils@bodz.net>
- Refactor GUI apps to native wxWidgets; install sqxz2dw/iso2dw/zip2dw.
* Fri Nov 20 2026 Lenik <dwarfs-utils@bodz.net>
- Desktop suite: dwarfs-fm, Viewer/Archiver desktop entries, FM plugins.
