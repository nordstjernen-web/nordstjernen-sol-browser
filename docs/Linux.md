# Nordstjernen on Linux — build, run, package

This document records the working setup for building and packaging
Nordstjernen on Linux. The primary supported targets are Debian /
Ubuntu, Fedora / RHEL, and openSUSE on `x86_64`. Local Linux is the
correctness gate: every commit must pass `meson compile -C builddir`
locally before pushing.

## Build dependencies

On Debian / Ubuntu, install the full build dependency list from
`debian/control` (run in the source tree):

    sudo apt build-dep .

On Fedora / RHEL:

    sudo dnf install gcc rust pkgconf meson ninja-build gtk4-devel libepoxy-devel libcurl-devel \
        openssl-devel uchardet-devel libpsl-devel sqlite-devel libseccomp-devel \
        libwebp-devel SDL3-devel glslang-devel

On openSUSE:

    sudo zypper install gcc rust pkgconf meson ninja gtk4-devel libepoxy-devel libcurl-devel \
        libopenssl-devel libuchardet-devel libpsl-devel sqlite3-devel libseccomp-devel \
        libwebp-devel SDL3-devel glslang-devel

The Fedora and openSUSE lists are not complete on their own: add the
GStreamer and FFmpeg development packages named below, both of which
`meson setup` requires on Linux.

GStreamer is required on Linux (H.264/AAC, and VP9/AV1/HEVC in hardware):
`libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev` on Debian/Ubuntu,
`gstreamer1-devel gstreamer1-plugins-base-devel` on Fedora,
`gstreamer-devel gstreamer-plugins-base-devel` on openSUSE. At runtime install
`gstreamer-plugins-bad` and the GPU's VA-API driver (`intel-media-driver` on
Intel) for hardware decoding. SDL3 3.2 or newer is required for audio (`libsdl3-dev`, `SDL3-devel`);
`-Daudio=disabled` builds without sound.

Rust is a required build toolchain (`rustc` 1.100 or newer): meson compiles
the in-tree HTML and URL parsers (`src/html5_rs/`, `src/url_rs/`) with plain
`rustc`, with no Cargo and no crates. The package is `rustc` on
Debian/Ubuntu and `rust` on Fedora, openSUSE, Arch, Alpine and FreeBSD.
Where the distribution's `rustc` is older than that, `scripts/ensure-rust.sh`
installs the stable toolchain with rustup into `~/.cargo/bin`; put that
directory first on `PATH` before running `meson setup`. On Alpine it
installs the `rust` package from the Alpine 3.25 release instead:
rustup's musl toolchain builds a browser whose renderer fails at startup.

On Arch Linux (packaging and the AUR: `Arch.md`):

    sudo pacman -S --needed base-devel rust meson gtk4 libepoxy curl uchardet \
        libpsl sqlite libseccomp libwebp sdl3 glslang ffmpeg gstreamer \
        gst-plugins-base-libs

On Alpine (musl libc):

    sudo apk add build-base linux-headers pkgconf rust meson ninja gtk4.0-dev \
        libepoxy-dev curl-dev openssl-dev uchardet-dev libpsl-dev sqlite-dev \
        libseccomp-dev libwebp-dev sdl3-dev glslang-dev ffmpeg-dev \
        gstreamer-dev gst-plugins-base-dev

Alpine builds against musl rather than glibc, so the resulting binary
is not interchangeable with the glibc portable zip — run a musl build
on a musl system. Add `clang git zip` if you are packaging with
the nightly scripts.

**Required** on Linux, for inline **WebM** playback (VP9/VP8 video +
Opus/Vorbis audio): the FFmpeg `libav*` development packages, version 6.0 or
newer. `meson setup` fails without them — YouTube and most modern sites serve
VP9/WebM, which would otherwise not play inline.

    sudo apt install libavformat-dev libavcodec-dev libavutil-dev \
        libswscale-dev libswresample-dev                       # Debian / Ubuntu
    sudo dnf install 'pkgconfig(libavformat)' 'pkgconfig(libavcodec)' \
        'pkgconfig(libavutil)' 'pkgconfig(libswscale)' \
        'pkgconfig(libswresample)'                              # Fedora (its own ffmpeg-free, or RPM Fusion's ffmpeg-devel)
    sudo zypper install ffmpeg-9-libavformat-devel ffmpeg-9-libavcodec-devel \
        ffmpeg-9-libavutil-devel ffmpeg-9-libswscale-devel \
        ffmpeg-9-libswresample-devel                            # openSUSE Tumbleweed (OSS)
    sudo apk add ffmpeg-dev                                     # Alpine

PDFs are shown by PDF.js, which meson fetches through
`subprojects/pdfjs-dist.wrap` and installs as data files in
`share/nordstjernen/pdfjs/`, which the browser reads when a PDF opens
(`-Dpdfjs=disabled`, or a build with `--wrap-mode=nodownload` and no cached
copy, leaves it out).

WebAssembly SIMD uses the header-only SIMDe library: the system package
when installed (`libsimde-dev` on Debian/Ubuntu, `simde` on Arch), else the
pinned release fetched by `subprojects/simde.wrap`; `-Dwasm_simd=disabled`
drops it.

Optional, auto-detected:
`libenchant-2-dev` plus a dictionary such as `hunspell-en-us`
(spell-checking), `libavif-dev` (AVIF; `-Davif=disabled` drops it) and
`libjxl-dev` (JPEG XL; `-Djxl=disabled` drops it) and
`systemtap-sdt-dev` (USDT trace probes for profiling; see
[Profiling-Linux.md](Profiling-Linux.md)).

`meson setup` checks version floors up front: libcurl 8.11+ (with WebSocket support), GTK 4.14+,
and — for the default web-text-lib text stack — GLib 2.80+, cairo 1.18+,
HarfBuzz 8.3+, FriBiDi 1.0.6+ and fontconfig 2.15+. Ubuntu 25.04, Debian 13 and Fedora
42 are the oldest releases that ship all of them (Ubuntu 24.04's libcurl 8.5 has no
WebSocket support);
`-Dweb-text-lib=disabled` drops the text-stack floors by shaping through the
system Pango. `-Dprofile=claude` accepts libcurl 8.5 and a libcurl without
ws/wss, for development builds on Ubuntu 24.04 (Claude's cloud containers).
That build has no WebSocket, so never package it.

web-text-lib, the Pango fork that shapes text, is vendored in-tree at
`src/web-text-lib/` and builds with no network. The first `meson setup`
does download the pinned releases of the wraps in `subprojects/`: Wuffs
(image decoders), WAMR (WebAssembly), PDF.js, SIMDe when no system copy is
installed, and, on glibc `x86_64`/`aarch64`, wgpu-native for WebGPU
(`subprojects/wgpu-native-linux-*.wrap`) unless a system `wgpu_native`
pkg-config file or `-Dwgpu_native_root` supplies it. Each download is
checked against the SHA-256 in its wrap file. For an offline build, put the
Wuffs, WAMR and PDF.js archives in `subprojects/packagecache/` beforehand
(`scripts/fetch-wrap-sources.sh subprojects/packagecache`), install the
system SIMDe and pass `-Dwebgpu=disabled`, as the distro packages do.

`ccache` is the biggest build-time win — `meson` picks it up
automatically. With ccache warm, a clean `meson setup builddir &&
meson compile -C builddir` drops from ~35 s to ~1 s. Install once
with the distro package manager.

### rustc from rustup

With rustup but no default toolchain, point meson at one:
`RUSTC=~/.rustup/toolchains/<toolchain>/bin/rustc meson setup ...`.

## Develop

    meson setup builddir
    meson compile -C builddir
    ./builddir/src/gtk/nordstjernen

`./scripts/dev.sh build` runs `meson setup` (only if needed) and
`meson compile -C builddir` in one shot. It configures `-Dlto=false`:
a plain `meson setup` builds with link-time optimisation, which is what
a release wants and makes every relink slow.

## Optimised build — LTO and PGO

Release builds use `-O3`, link-time optimisation and the hardening flags
by default. Profile-guided optimisation needs a training run, so it is a
separate step:

    scripts/pgo-build.sh                 # builds into builddir-pgo/
    BUILDDIR=release-build scripts/pgo-build.sh -Dwebgpu=disabled

The script builds instrumented binaries (`-Dpgo=generate`), renders
`data/fixtures/` headless and runs the QuickJS microbench with them,
then rebuilds from the recorded profile (`-Dpgo=use`). It works with GCC
and with Clang (which also needs `llvm-profdata`). Extra arguments go to
`meson setup`. Only the C code is profiled; the Rust parsers are built as
before.

## Package — portable zip

`./scripts/pack-linux.sh` produces a redistributable, stripped,
LTO-optimised build for the host architecture (it configures a separate
release tree in `release-build/`, or `$BUILDDIR`):

    dist/nordstjernen-<version>-linux-<arch>.zip       # e.g. linux-x86_64
    dist/nordstjernen-<version>-linux-<arch>/          # unpacked bundle

The zip contains the `nordstjernen` shell, the sandboxed
`nordstjernen-renderer`, the `nordstjernen-audio` helper (when SDL3 was
found), the application icons, the desktop entry, `README.md`,
`THIRD-PARTY-LICENSES.md`, `License.md`, `COPYING`, and a generated
`INSTALL.md` listing the runtime requirements. When WebGPU is built,
`libwgpu_native.so` ships beside the binaries, found through an `$ORIGIN`
rpath (`NS_WEBGPU=0` packages without it).

The browser engine — the in-tree Rust HTML and URL parsers and QuickJS,
and the Wuffs and WAMR subprojects — is statically linked. The GTK desktop stack stays dynamic because it
expects to find pixbuf loaders, IM modules, and font/theme data on the
host at runtime; fully-static GTK isn't practical. Runtime requirements:

- glibc at least as new as the build host's (`INSTALL.md` records the
  floor read from the built binary)
- GTK 4.14+ with gio, gobject, pango, cairo
- libepoxy (usually pulled in by GTK 4; WebGL dispatch)
- libcurl 8.11+ with a TLS backend and the ws/wss protocols; OpenSSL 3 (libcrypto)
- libuchardet, libwebp, libpsl, libseccomp, libsqlite3, SDL3, glslang
  (where the distribution ships it as a shared library)
- FFmpeg 6.0+ runtime libraries (libavformat, libavcodec, libavutil,
  libswscale, libswresample)
- GStreamer 1.20+ (core, app and video libraries), plus decoder plugins
  for H.264/AAC playback
- libavif, when the build found it
- fontconfig + a font set, harfbuzz, freetype, libstdc++
- ca-certificates (TLS trust store)
- An X11 or Wayland session

Smoke test the bundled binary headlessly without installing:

    ./dist/nordstjernen-<version>-linux-x86_64/nordstjernen \
        --headless --url=https://example.com --dump=text

## Package — RPM

`./scripts/pack-rpm.sh` repackages the same staged bundle as a
binary RPM. It calls `pack-linux.sh` first if the bundle is missing,
then drives `rpmbuild` against a generated spec under
`dist/rpmbuild/SPECS/`. The resulting RPM lands in `dist/`.

    sudo zypper install rpm-build       # openSUSE
    sudo dnf install rpm-build          # Fedora / RHEL
    sudo apt install rpm                # Debian / Ubuntu (ships rpmbuild)
    ./scripts/pack-rpm.sh

Output:

    dist/nordstjernen-<version>-1.x86_64.rpm

The spec uses `AutoReqProv: yes` so `rpmbuild` extracts the actual
SONAME dependencies (`libgtk-4.so.1`, `libcurl.so.4`,
`libuchardet.so.0`, the GLib stack, etc.) directly
from the binary's ELF dynamic section. The same RPM file therefore
installs on Fedora, RHEL, and openSUSE without per-distro tweaks —
each distro's resolver maps the SONAMEs to its own provider
packages. (Cross-installing into Debian / Ubuntu uses `alien`.)

Install layout (`%{_docdir}` is `/usr/share/doc/packages` on openSUSE,
`/usr/share/doc` on Fedora / RHEL):

    /usr/bin/nordstjernen
    /usr/bin/nordstjernen-renderer
    /usr/bin/nordstjernen-audio                      # when built
    /usr/lib64/nordstjernen/libwgpu_native.so        # when WebGPU is built
    /usr/share/icons/hicolor/scalable/apps/nordstjernen*
    /usr/share/applications/org.nordstjernen.WebBrowser.desktop
    /usr/share/nordstjernen/{License.md,COPYING}
    %{_docdir}/nordstjernen/{README.md,THIRD-PARTY-LICENSES.md}

The desktop file is installed under the application id so Wayland
compositors can match the window (`StartupWMClass`) to it.

Inspect, install, remove:

    rpm -qpi dist/nordstjernen-<version>-1.x86_64.rpm   # metadata
    rpm -qpR dist/nordstjernen-<version>-1.x86_64.rpm   # required SONAMEs
    sudo dnf install ./dist/nordstjernen-<version>-1.x86_64.rpm
    sudo rpm -e nordstjernen

The `%post` / `%postun` scriptlets refresh `gtk-update-icon-cache`
and `update-desktop-database` if those tools are available, so the
application picker picks up the new entry without a re-login.

## Package — Fedora COPR

Fedora users install the browser from the
[andreasrosdal/nordstjernen](https://copr.fedorainfracloud.org/coprs/andreasrosdal/nordstjernen/)
COPR repository, which builds it from source on Fedora's own builders
for x86_64 and aarch64:

    sudo dnf copr enable andreasrosdal/nordstjernen
    sudo dnf install nordstjernen

The package is built from `data/packaging/nordstjernen.spec`. COPR
builders have no network, so the three tarballs meson would otherwise
download (PDF.js, Wuffs and WAMR) are `Source1`..`Source3` of the spec
and `%prep` copies them into `subprojects/packagecache/`; when a wrap
file moves to a new release, change the matching `Source` line. Fedora's
`%meson` macro turns every `auto` feature into a required one, so each
optional library the build can use is a `BuildRequires`; WebGPU is
disabled because Fedora does not package wgpu-native.

To publish a release, set `Version` and add a `%changelog` entry, then
on a Fedora machine or container with `copr-cli` and `rpmdevtools`:

    spectool -g -R data/packaging/nordstjernen.spec
    rpmbuild -bs data/packaging/nordstjernen.spec
    copr-cli build nordstjernen ~/rpmbuild/SRPMS/nordstjernen-<version>-1.*.src.rpm

`copr-cli` reads its API token from `~/.config/copr`; the token comes
from <https://copr.fedorainfracloud.org/api/>.

## Notes

The lower-bound glibc version pinned to `libc.so.6(GLIBC_2.x)` in
auto-generated requires reflects whatever the build host ships. If
you want broader portability than the build host's libc allows,
build inside the oldest base container that still meets the meson
version floors (see *Build dependencies*) and re-run `pack-linux.sh` +
`pack-rpm.sh` from there.

Two more packaging scripts follow the same pattern:
`./scripts/pack-deb.sh` repackages the `pack-linux.sh` bundle as a
`.deb` (`dist/nordstjernen_<version>_[<distro-tag>_]<arch>.deb`; see
`Debian.md` for the source package in `debian/`), and
`./scripts/pack-appimage.sh` builds
`dist/nordstjernen-<version>-<arch>.AppImage` with linuxdeploy and its
GTK plugin, bundling the GTK 4 stack for distros without a modern GTK.

## Fonts and fontconfig

Page text is matched and rasterised through the system fontconfig, so
the rules in `/etc/fonts/conf.d/` and `~/.config/fontconfig/` apply:

- `antialias`, `hinting`, `hintstyle`, `autohint`, `rgba` and `lcdfilter`
  are taken from the matched font pattern. With `rgba` set, text over an
  opaque background is drawn with subpixel antialiasing; text inside a
  translucent or filtered layer, in a `<canvas>`, in headless output and
  in a `--webdriver` session stays grayscale, so screenshots do not
  depend on the machine's subpixel settings.
- The generic `serif` and `sans-serif` families map to Times New Roman
  and Arial, or to their metric-compatible replacements, as in Chrome.
  A fontconfig rule that binds a family to the generic with
  `binding="strong"` or `binding="same"` wins over that default:

      <alias binding="strong">
        <family>sans-serif</family>
        <prefer><family>Noto Sans</family></prefer>
      </alias>

  A plain `<alias>` without a binding is weak, like the lists every
  distribution ships, and does not replace the default. `monospace`,
  `cursive` and `fantasy` always go through fontconfig.
