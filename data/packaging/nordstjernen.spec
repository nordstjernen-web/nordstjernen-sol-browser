Name:           nordstjernen
Version:        1.0.59
Release:        1%{?dist}
Summary:        Small, hand-written GTK web browser

# The browser is NSL-1.0 or GPL-3.0-or-later at the recipient's option; Fedora
# distributes it under the GPL option. The remaining terms are the statically
# linked components listed as bundled() below.
License:        (LicenseRef-NSL-1.0 OR GPL-3.0-or-later) AND Apache-2.0 AND Apache-2.0 WITH LLVM-exception AND (Apache-2.0 OR MIT) AND MIT AND LGPL-2.1-or-later AND CC0-1.0 AND Unicode-3.0
URL:            https://nordstjernen.org
Source0:        https://github.com/nordstjernen-web/nordstjernen-sol-browser/archive/refs/tags/%{version}.tar.gz#/%{name}-%{version}.tar.gz
# PDF.js, Wuffs and WAMR are what subprojects/*.wrap would download; meson
# takes them from subprojects/packagecache so the build needs no network.
Source1:        https://registry.npmjs.org/pdfjs-dist/-/pdfjs-dist-6.5.438.tgz
Source2:        https://github.com/google/wuffs/archive/refs/tags/v0.4.0-alpha.13.tar.gz#/wuffs-0.4.0-alpha.13.tar.gz
Source3:        https://github.com/bytecodealliance/wasm-micro-runtime/archive/refs/tags/WAMR-2.4.6.tar.gz#/wasm-micro-runtime-WAMR-2.4.6.tar.gz

ExcludeArch:    %{ix86} %{arm}

BuildRequires:  gcc
BuildRequires:  gcc-c++
BuildRequires:  rust >= 1.100
BuildRequires:  meson >= 1.3
BuildRequires:  ninja-build
BuildRequires:  pkgconf-pkg-config
BuildRequires:  desktop-file-utils
BuildRequires:  libappstream-glib
BuildRequires:  glslang-devel
BuildRequires:  simde-devel
BuildRequires:  cmake
BuildRequires:  libdatachannel-devel >= 0.22
BuildRequires:  systemtap-sdt-devel
BuildRequires:  pkgconfig(opus)
BuildRequires:  pkgconfig(vpx)
BuildRequires:  pkgconfig(gtk4)
BuildRequires:  pkgconfig(epoxy)
BuildRequires:  pkgconfig(enchant-2)
BuildRequires:  pkgconfig(gstreamer-1.0) >= 1.20
BuildRequires:  pkgconfig(gstreamer-app-1.0) >= 1.20
BuildRequires:  pkgconfig(gstreamer-video-1.0) >= 1.20
BuildRequires:  pkgconfig(libcrypto)
BuildRequires:  pkgconfig(libcurl) >= 8.11
BuildRequires:  pkgconfig(libpsl)
BuildRequires:  pkgconfig(libseccomp)
BuildRequires:  pkgconfig(libavif)
BuildRequires:  pkgconfig(libjxl)
BuildRequires:  pkgconfig(libavcodec) >= 60
BuildRequires:  pkgconfig(libavformat) >= 60
BuildRequires:  pkgconfig(libavutil) >= 58
BuildRequires:  pkgconfig(libswresample) >= 4
BuildRequires:  pkgconfig(libswscale) >= 7
BuildRequires:  pkgconfig(libwebp)
BuildRequires:  pkgconfig(sdl3) >= 3.2.0
BuildRequires:  pkgconfig(sqlite3)
BuildRequires:  pkgconfig(uchardet)
BuildRequires:  pkgconfig(fontconfig)
BuildRequires:  pkgconfig(pango)
BuildRequires:  pkgconfig(pangocairo)
BuildRequires:  pkgconfig(pangoft2)

Requires:       hicolor-icon-theme
Recommends:     hunspell-en-US
Recommends:     gstreamer1-plugins-bad-free

Provides:       bundled(quickjs)
Provides:       bundled(pango)
Provides:       bundled(wuffs) = 0.4.0~alpha.13
Provides:       bundled(wasm-micro-runtime) = 2.4.6
Provides:       bundled(pl_mpeg)
Provides:       bundled(minimp3)
Provides:       bundled(pdfjs) = 6.5.438

%description
Nordstjernen is a clean-room web browser written in C, with a GTK 4 user
interface and a libcurl network stack. It is built to be small, secure, and
readable by a single person end to end.

  * A from-scratch HTML5, CSS, and JavaScript engine, not a forked one.
  * Each tab's engine runs in its own sandboxed process (seccomp and
    Landlock) behind an IPC and shared-memory framebuffer boundary.
  * No JIT, which keeps the JavaScript attack surface small.
  * WebGL 1/2 over OpenGL ES, switchable off in Settings.
  * No telemetry: it does not phone home and does not track the user.

%prep
%autosetup -n nordstjernen-sol-browser-%{version}
mkdir -p subprojects/packagecache
cp %{SOURCE1} %{SOURCE2} %{SOURCE3} subprojects/packagecache/

%build
# wgpu-native is not packaged in Fedora.
%meson \
    -Dwebgpu=disabled
%meson_build

%install
%meson_install

# The browser statically links the engine; the embedding shared library and
# its header serve external embedders only.
rm -f %{buildroot}%{_libdir}/libnordstjernen.so
rm -f %{buildroot}%{_includedir}/nordstjernen/libnordstjernen.h
rmdir %{buildroot}%{_includedir}/nordstjernen 2>/dev/null || :

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/org.nordstjernen.WebBrowser.desktop
appstream-util validate-relax --nonet %{buildroot}%{_datadir}/metainfo/org.nordstjernen.WebBrowser.metainfo.xml

%files
%license %{_datadir}/nordstjernen/License.md
%license %{_datadir}/nordstjernen/COPYING
%doc README.md
%{_bindir}/nordstjernen
%{_bindir}/open-browser-nordstjernen
%{_bindir}/nordstjernen-renderer
%{_bindir}/nordstjernen-audio
%{_datadir}/applications/org.nordstjernen.WebBrowser.desktop
%{_datadir}/metainfo/org.nordstjernen.WebBrowser.metainfo.xml
%{_datadir}/nordstjernen/
%{_datadir}/icons/hicolor/scalable/apps/nordstjernen.gif
%{_datadir}/icons/hicolor/scalable/apps/nordstjernen*.svg

%changelog
* Mon Dec 21 2026 Andreas Røsdal <andreas.rosdal@gmail.com> - 1.0.59-1
- Release 1.0.59, the first build in Fedora COPR.
