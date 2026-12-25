# Fedora spec for MawGram, repacks the prebuilt x86_64 archive from GitHub releases.
#
#   spectool -g -R packaging/fedora/mawgram.spec
#   rpmbuild -bb packaging/fedora/mawgram.spec

# Prebuilt binaries: no debuginfo, stripping or other post-processing
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

# Bundled Python and libraries are private to /opt/mawgram
%global __provides_exclude_from ^/opt/mawgram/.*$
%global __requires_exclude_from ^/opt/mawgram/(lib|python|python311)/.*$
%global __requires_exclude ^lib(python3\\.11|pcre|ffi)\\.so.*$

Name:           mawgram
Version:        0.6.9.9
Release:        1%{?dist}
Summary:        Material 3 Telegram Desktop fork with Python plugins

License:        GPL-3.0-or-later
URL:            https://github.com/mawwki/MawGram
Source0:        %{url}/releases/download/v%{version}-beta/MawGram-linux-x64.tar.gz#/MawGram-linux-x64-%{version}.tar.gz
Source1:        https://raw.githubusercontent.com/mawwki/MawGram/v%{version}-beta/LICENSE
Source2:        https://raw.githubusercontent.com/mawwki/MawGram/v%{version}-beta/LEGAL

ExclusiveArch:  x86_64
BuildRequires:  desktop-file-utils

Requires:       hicolor-icon-theme
# Loaded with dlopen(), so rpm can't detect these. The app aborts without most of them.
Requires:       libX11.so.6()(64bit)
Requires:       libX11-xcb.so.1()(64bit)
Requires:       libxcb.so.1()(64bit)
Requires:       libxcb-keysyms.so.1()(64bit)
Requires:       libxcb-record.so.0()(64bit)
Requires:       libwayland-client.so.0()(64bit)
Requires:       libwayland-cursor.so.0()(64bit)
Requires:       libwayland-egl.so.1()(64bit)
Requires:       libwayland-server.so.0()(64bit)
Requires:       libEGL.so.1()(64bit)
Requires:       libGL.so.1()(64bit)
Requires:       libgtk-3.so.0()(64bit)
Requires:       libgdk-3.so.0()(64bit)
Requires:       libgdk_pixbuf-2.0.so.0()(64bit)
Requires:       libdrm.so.2()(64bit)
Requires:       libudev.so.1()(64bit)
Requires:       libva.so.2()(64bit)
Requires:       libva-drm.so.2()(64bit)
Requires:       libva-x11.so.2()(64bit)
Requires:       libvdpau.so.1()(64bit)
Requires:       libasound.so.2()(64bit)
Recommends:     libpulse.so.0()(64bit)
Recommends:     libpipewire-0.3.so.0()(64bit)
Recommends:     libwebkit2gtk-4.1.so.0()(64bit)
Recommends:     xdg-desktop-portal

%description
MawGram is a Telegram Desktop fork with a Material 3 Expressive interface,
Python plugins and a built-in plugin store.

This package installs the official prebuilt binary with its bundled
Python 3.11 runtime to /opt/mawgram.

%prep
%setup -q -n MawGram
cp -p %{SOURCE1} %{SOURCE2} .

cat > mawgram.desktop <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=MawGram
Comment=Material 3 Expressive & Glass Telegram client
Exec=mawgram -- %%u
TryExec=mawgram
Icon=mawgram
Terminal=false
Categories=Network;InstantMessaging;Chat;
MimeType=x-scheme-handler/tg;application/x-mawgram-plugin;
StartupWMClass=MawGram
DESKTOP

cat > mawgram-plugin.xml <<'MIME'
<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="application/x-mawgram-plugin">
    <comment>MawGram plugin</comment>
    <glob pattern="*.plugin"/>
  </mime-type>
</mime-info>
MIME

%build
# Nothing to build

%install
install -d %{buildroot}/opt/mawgram %{buildroot}%{_bindir}
cp -a MawGram lib python python311 %{buildroot}/opt/mawgram/
ln -s /opt/mawgram/MawGram %{buildroot}%{_bindir}/mawgram

install -Dpm644 MawGram.png %{buildroot}%{_datadir}/icons/hicolor/256x256/apps/mawgram.png
install -Dpm644 mawgram.desktop %{buildroot}%{_datadir}/applications/mawgram.desktop
install -Dpm644 mawgram-plugin.xml %{buildroot}%{_datadir}/mime/packages/mawgram-plugin.xml

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/mawgram.desktop

%files
%license LICENSE LEGAL
/opt/mawgram
%{_bindir}/mawgram
%{_datadir}/applications/mawgram.desktop
%{_datadir}/icons/hicolor/256x256/apps/mawgram.png
%{_datadir}/mime/packages/mawgram-plugin.xml

%changelog
* Sat Dec 12 2026 Comma <225765487+Comma-off@users.noreply.github.com> - 0.6.9.9-1
- Initial package
