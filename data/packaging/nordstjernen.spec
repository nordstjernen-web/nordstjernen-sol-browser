Name:           nordstjernen
Version:        1.0.59
Release:        5%{?dist}
Summary:        Small, hand-written GTK web browser

# The browser itself is offered under NSL-1.0 or GPL-3.0-or-later at the
# recipient's option. NSL-1.0 is not a Fedora-allowed licence, so the tag
# carries the GPL operand only. The other terms are the statically linked
# components listed as bundled() below:
#   quickjs, pl_mpeg                MIT
#   Unicode CLDR and UCD tables     Unicode-3.0
#   web-text-lib (Pango fork)       LGPL-2.0-or-later, with LGPL-2.1-or-later,
#                                   Apache-2.0 and ICU parts
#   wuffs                           Apache-2.0 OR MIT
#   wasm-micro-runtime              Apache-2.0 WITH LLVM-exception
License:        GPL-3.0-or-later AND LGPL-2.0-or-later AND LGPL-2.1-or-later AND MIT AND Apache-2.0 AND (Apache-2.0 OR MIT) AND Apache-2.0 WITH LLVM-exception AND ICU AND Unicode-3.0
URL:            https://nordstjernen.org
Source0:        https://github.com/nordstjernen-web/nordstjernen-sol-browser/archive/refs/tags/%{version}.tar.gz#/%{name}-%{version}.tar.gz
# Wuffs and WAMR are the releases subprojects/*.wrap would download, repacked
# by data/packaging/clean-sources.sh without test data that has no licence,
# prebuilt WebAssembly modules, the Dhrystone benchmark and code the browser
# does not compile:
#   sh data/packaging/clean-sources.sh .
%global wuffs_dir wuffs-0.4.0-alpha.13
%global wamr_dir  wasm-micro-runtime-WAMR-2.4.6
Source1:        %{wuffs_dir}-clean.tar.gz
Source2:        %{wamr_dir}-clean.tar.gz
# Adds -Dminimp3, so that the CC0-1.0 MP3 decoder can be left out. Upstream,
# part of the release after 1.0.59.
Patch0:         https://github.com/nordstjernen-web/nordstjernen-sol-browser/commit/bbbccbba1d79e2295345bdf5be2cbbe1ccf7a4cf.patch#/nordstjernen-1.0.59-minimp3-option.patch
# Marks WAMR's x86-64 call stubs as CET-compatible; without it the binaries
# lose the IBT and SHSTK marking. Upstream, part of the release after 1.0.59.
Patch1:         https://github.com/nordstjernen-web/nordstjernen-sol-browser/commit/e0189c81557b62f69a68f00e7c37268f7f6c05e7.patch#/nordstjernen-1.0.59-wamr-cet.patch
# Installs the about-page logo, a GIF, in the browser's data directory and
# not in the icon theme's scalable directory. Upstream, as above.
Patch2:         https://github.com/nordstjernen-web/nordstjernen-sol-browser/commit/566f96b431f350444be7276c440ac23a400e8941.patch#/nordstjernen-1.0.59-logo-gif-datadir.patch
# Adds the man page. Upstream, as above.
Patch3:         https://github.com/nordstjernen-web/nordstjernen-sol-browser/commit/99bff727186aad0fb5b9573a2316780358dd523c.patch#/nordstjernen-1.0.59-man-page.patch
# The browser is started as nordstjernen only: no open-browser-nordstjernen link.
Patch4:         https://github.com/nordstjernen-web/nordstjernen-sol-browser/commit/a9b7ba78d89c26664ca325de5a4ebc20573536d1.patch#/nordstjernen-1.0.59-no-launcher-link.patch

# https://fedoraproject.org/wiki/Changes/EncourageI686LeafRemoval
ExcludeArch:    %{ix86}

# Big-endian is untested: the engine has never been built or run on s390x.
ExcludeArch:    s390x

# WAMR has call stubs for x86-64 and 64-bit Arm only; the other
# architectures are built without WebAssembly.
%ifarch x86_64 aarch64
%bcond wasm 1
%else
%bcond wasm 0
%endif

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
# A minimal Fedora install has no serif font, and fontconfig then answers
# "serif" with Standard Symbols PS: serif text was drawn in Greek letters.
Requires:       default-fonts-core-sans
Requires:       default-fonts-core-serif
Requires:       default-fonts-core-mono
Recommends:     default-fonts-core-emoji
Recommends:     hunspell-en-US
Recommends:     gstreamer1-plugins-bad-free

# QuickJS and Pango are in-tree forks that cannot be replaced by the system
# libraries: the QuickJS fork (src/quickjs-bellard) keeps its heap in a 4 GB
# cage with 32-bit boxed values and carries the browser's hooks, and the Pango
# fork (src/web-text-lib) adds a process-wide shaping cache and is built under
# renamed symbols so it can share a process with the system Pango that GTK
# loads.
Provides:       bundled(quickjs) = 2026.06.04
Provides:       bundled(pango) = 1.59.0
# Wuffs is released as a single generated C file meant to be compiled into
# its user, and is built here with a patch to its JPEG decoder. WAMR is built
# with the patch in subprojects/packagefiles and a fixed feature set. Neither
# is packaged in Fedora.
Provides:       bundled(wuffs) = 0.4.0~alpha.13
%if %{with wasm}
Provides:       bundled(wasm-micro-runtime) = 2.4.6
%endif
# pl_mpeg is a single-header decoder without releases or a library build.
Provides:       bundled(pl_mpeg)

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
%autosetup -p1 -n nordstjernen-sol-browser-%{version}
# CC0-1.0 is not allowed for code in Fedora; FFmpeg decodes MP3 instead.
rm src/audio/minimp3.h src/audio/minimp3_impl.c
# Prebuilt, and only used by the Android build.
rm android/gradle/wrapper/gradle-wrapper.jar
# Stand in for meson's wraps: unpack each source, then add the build file
# and patch its wrap names.
tar -xzf %{SOURCE1} -C subprojects
cp -a subprojects/packagefiles/wuffs/. subprojects/%{wuffs_dir}/
patch -d subprojects/%{wuffs_dir} -p1 < subprojects/packagefiles/wuffs-jpeg-16bit-dqt.patch
tar -xzf %{SOURCE2} -C subprojects
cp -a subprojects/packagefiles/wamr/. subprojects/%{wamr_dir}/
patch -d subprojects/%{wamr_dir} -p1 < subprojects/packagefiles/wamr-nordstjernen.patch
# The licence texts of the statically linked components, under names that
# do not collide.
mkdir bundled-licenses
cp src/quickjs-bellard/LICENSE bundled-licenses/LICENSE.quickjs
cp src/web-text-lib/COPYING bundled-licenses/COPYING.web-text-lib
cp subprojects/%{wuffs_dir}/LICENSE-APACHE bundled-licenses/LICENSE-APACHE.wuffs
cp subprojects/%{wuffs_dir}/LICENSE-MIT bundled-licenses/LICENSE-MIT.wuffs
cp subprojects/%{wamr_dir}/LICENSE bundled-licenses/LICENSE.wasm-micro-runtime

%build
# PDF.js is published as minified script with prebuilt WebAssembly modules,
# and wgpu-native is not packaged in Fedora.
%meson \
    -Dminimp3=false \
    -Dpdfjs=disabled \
    -Dwebgpu=disabled \
    %{!?with_wasm:-Dwasm=disabled -Dwasm_simd=disabled}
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
%dir %{_datadir}/nordstjernen
%license %{_datadir}/nordstjernen/License.md
%license %{_datadir}/nordstjernen/COPYING
%license %{_datadir}/nordstjernen/THIRD-PARTY-LICENSES.md
%license bundled-licenses/*
%{_datadir}/nordstjernen/i18n/
%{_datadir}/nordstjernen/safebrowsing.list
%{_datadir}/nordstjernen/nordstjernen.gif
%{_mandir}/man1/nordstjernen.1*
%{_mandir}/man1/nordstjernen-renderer.1*
%{_mandir}/man1/nordstjernen-audio.1*
%doc README.md
%{_bindir}/nordstjernen
%{_bindir}/nordstjernen-renderer
%{_bindir}/nordstjernen-audio
%{_datadir}/applications/org.nordstjernen.WebBrowser.desktop
%{_datadir}/metainfo/org.nordstjernen.WebBrowser.metainfo.xml
%{_datadir}/icons/hicolor/scalable/apps/nordstjernen*.svg

%changelog
* Mon Dec 21 2026 Andreas Røsdal <andreas.rosdal@gmail.com> - 1.0.59-5
- Drop the open-browser-nordstjernen link: the browser is started as
  nordstjernen.

* Mon Dec 21 2026 Andreas Røsdal <andreas.rosdal@gmail.com> - 1.0.59-4
- Build Wuffs and WAMR from cleaned source archives.
- Mark WAMR's x86-64 call stubs as CET-compatible.
- Install the licence texts of the bundled components.
- Build without WebAssembly where WAMR has no call stub.
- List the Pango fork's LGPL-2.0-or-later, Apache-2.0 and ICU parts in the
  License tag, mark THIRD-PARTY-LICENSES.md as a licence file and list the
  data directory's files once.
- Install the man pages, and the about-page logo in the data directory.
- Exclude s390x: the engine has never been built or run big-endian.

* Mon Dec 21 2026 Andreas Røsdal <andreas.rosdal@gmail.com> - 1.0.59-3
- Require the default sans, serif and monospace fonts, and recommend the
  emoji font.

* Mon Dec 21 2026 Andreas Røsdal <andreas.rosdal@gmail.com> - 1.0.59-2
- Build without minimp3 (CC0-1.0) and without PDF.js (prebuilt).
- Remove the prebuilt Gradle wrapper in prep.
- Licence tag carries the GPL option only; i686 is the one excluded arch.

* Mon Dec 21 2026 Andreas Røsdal <andreas.rosdal@gmail.com> - 1.0.59-1
- Release 1.0.59, the first build in Fedora COPR.
