# Nordstjernen on Fedora — COPR packaging and distribution

This document records how Nordstjernen is packaged for Fedora through
[COPR](https://copr.fedorainfracloud.org), Fedora's build service for
community repositories, and how a release is published there. For plain
build-from-source instructions (any distro) see `Linux.md`; this document
is specifically about the Fedora RPM and COPR.

The build recipe is `data/packaging/nordstjernen.spec`. The openSUSE
package has its own spec at the repository root (see `opensuse.md`);
the two differ in package names, macros and scriptlets, so a change to
one usually needs the matching change in the other.

## Install it (users)

Nordstjernen is built in the COPR project
[`andreasrosdal/nordstjernen`](https://copr.fedorainfracloud.org/coprs/andreasrosdal/nordstjernen/).
Enable the repository and install; updates then arrive through `dnf`:

```sh
sudo dnf copr enable andreasrosdal/nordstjernen
sudo dnf install nordstjernen
```

The project builds for Fedora 44, Fedora 45 and Rawhide, on `x86_64`,
`aarch64` and `ppc64le`. WAMR has call stubs for the first two only, so
`ppc64le` is built without WebAssembly; it is known to compile and has
not been run. `i686` and `s390x` are excluded in the spec; the engine has
never been built or run on a big-endian machine. Each Fedora release gets its own build, because the package
requires that release's FFmpeg sonames.

To remove it again:

```sh
sudo dnf remove nordstjernen
sudo dnf copr remove andreasrosdal/nordstjernen
```

Prefer a one-off install without adding the repository? The Fedora 45
`.rpm` on [GitHub Releases](https://github.com/nordstjernen-web/nordstjernen-sol-browser/releases)
and the nightly
[`nordstjernen-fedora-x86_64.rpm`](https://www.nordstjernen.org/nightly/nordstjernen-fedora-x86_64.rpm)
install with `sudo dnf install ./…rpm`. Those are repackaged release
binaries (`scripts/pack-rpm.sh`), not COPR builds, and do not update
themselves.

## Media codecs

Fedora's FFmpeg is `ffmpeg-free`, which decodes VP9, VP8, Opus, Vorbis
and MP3 but carries no H.264 or AAC decoder. The browser plays H.264 and
AAC through GStreamer, so MP4 video needs a GStreamer decoder at runtime:
`gstreamer1-plugins-bad-free` for VA-API hardware decoding (plus the
GPU's VA driver), which the package recommends, or a software decoder
such as `gstreamer1-plugin-openh264`. See `media.md`.

MP3 is decoded by FFmpeg in the Fedora package, not by the in-tree
minimp3 decoder other builds use: the package is configured with
`-Dminimp3=false` (see Licensing).

## Licensing

Nordstjernen is **dual-licensed**: each recipient may take it under
**either** the Nordstjernen Source License v1.0 (NSL-1.0) **or** the GNU
General Public License version 3 or later, at their option. NSL-1.0 is
not on Fedora's list of allowed licenses, and Fedora's rule for an `OR`
expression is to keep only the allowed operands, so the spec's `License`
tag names `GPL-3.0-or-later` for the browser. It is followed by the
licenses of the statically linked components, each of which is also
declared as a `bundled()` provide with the reason it is bundled:

| Component | License |
|-----------|---------|
| QuickJS (`src/quickjs-bellard/`) | MIT |
| web-text-lib, the Pango fork (`src/web-text-lib/`) | LGPL-2.0-or-later, with LGPL-2.1-or-later, Apache-2.0 and ICU parts |
| Wuffs | Apache-2.0 OR MIT |
| WebAssembly Micro Runtime | Apache-2.0 WITH LLVM-exception |
| pl_mpeg | MIT |
| CLDR locale data | Unicode-3.0 |

Two parts of the upstream build are left out because Fedora does not
accept them:

- **minimp3** is CC0-1.0, which Fedora allows for content but not for
  code in new packages. `%prep` deletes `src/audio/minimp3.h` and the
  build uses `-Dminimp3=false`.
- **PDF.js** is published as minified script with prebuilt WebAssembly
  modules, and Fedora requires program code to be built from source. The
  build uses `-Dpdfjs=disabled`; a PDF then shows a notice with a link
  to the file.

`%prep` also deletes the prebuilt Gradle wrapper of the Android build.

The licence texts are installed with `%license`: the browser's own
`License.md` and `COPYING`, and each bundled component's licence file
under a name that carries the component, such as `LICENSE.quickjs`.

## Sources and the offline build

COPR builders have no network access, so everything the build needs
travels in the source RPM:

- `Source0` — the GitHub archive of the release tag.
- `Source1` and `Source2` — Wuffs and WAMR, as cleaned archives made by
  `data/packaging/clean-sources.sh`. The script fetches the releases
  named in `subprojects/wuffs.wrap` and `subprojects/wamr.wrap`, checks
  them against the wraps' SHA-256, and repacks them without what a Fedora
  source package cannot carry: Wuffs' `test/` (17 MB of sample files with
  no licence statement) and, for WAMR, everything but the interpreter,
  the platform layers the patch touches and the licence files. The rest
  of WAMR holds about 280 prebuilt `.wasm` modules, the unlicensed
  Dhrystone benchmark and CC0-1.0 and BSD code, none of which the
  browser compiles. Two runs give the same bytes. `%prep` then does what
  meson's wraps would: it unpacks each into `subprojects/`, copies the
  build file from `subprojects/packagefiles/` and applies the wrap's
  patch.

When a wrap file moves to a new release, change the `wuffs_dir` or
`wamr_dir` macro and the `bundled()` version, and run the script again. web-text-lib, QuickJS, pl_mpeg and the Rust HTML and URL parsers
are in the tarball and need nothing fetched. SIMDe comes from Fedora's
`simde-devel`.

## Build options and dependencies

The spec configures meson with three features off:

    -Dminimp3=false     # CC0-1.0 code; FFmpeg decodes MP3
    -Dpdfjs=disabled    # prebuilt script and WebAssembly
    -Dwebgpu=disabled   # needs external wgpu-native, not packaged in Fedora

Fedora's `%meson` passes `--auto-features=enabled`, so every `auto`
feature in `meson.options` is required and needs its dependency in
`BuildRequires`; a missing one fails `meson setup`. That is why the
package builds with WebRTC (`libdatachannel-devel`, `opus`, `vpx`), AVIF,
JPEG XL, spell-checking (`enchant-2`), GStreamer and the USDT trace
probes (`systemtap-sdt-devel`) all on.

Rust 1.100 or newer is required for the in-tree parsers; Fedora 44 and
later ship it. The package is built for 64-bit targets only
(`ExcludeArch: %{ix86}`): the Temporal code in the in-tree QuickJS
uses `__int128`.

`%check` validates the desktop file and the AppStream metainfo. The
embedding shared library and its header are removed from the package,
since the browser links the engine statically.

## Publish a release

On a Fedora machine, or in a `fedora:45` container, with `copr-cli`,
`rpmdevtools` and `rpm-build` installed:

1. In `data/packaging/nordstjernen.spec`, set `Version` to the release
   tag and add a `%changelog` entry. Update `wuffs_dir` and `wamr_dir` if a
   wrap moved, and drop a `Patch` line once the release contains it.
2. Download the sources and build the source RPM:

   ```sh
   rpmdev-setuptree
   sh data/packaging/clean-sources.sh ~/rpmbuild/SOURCES
   spectool -g -R data/packaging/nordstjernen.spec
   rpmbuild -bs data/packaging/nordstjernen.spec
   ```

3. Optionally build and install the binary RPM locally first; it takes
   about ten minutes and catches a missing `BuildRequires` before COPR
   does:

   ```sh
   sudo dnf builddep data/packaging/nordstjernen.spec
   rpmbuild -bb data/packaging/nordstjernen.spec
   ```

4. Submit it; COPR builds every enabled chroot:

   ```sh
   copr-cli build nordstjernen ~/rpmbuild/SRPMS/nordstjernen-<version>-*.src.rpm
   ```

`copr-cli` reads its API token from `~/.config/copr`. Copy it from
<https://copr.fedorainfracloud.org/api/> while signed in; it expires
after a few months and is then renewed on the same page. An account must
sign in to the COPR web interface once before the API accepts it.

## New Fedora releases

A new Fedora release needs its chroots in the project before it gets a
build. Check the chroot list under the project's **Settings** when
Fedora branches: add the new release's chroots there if COPR has not
(its "Follow Fedora branching" setting does so for projects that build
Rawhide), or use `copr-cli modify nordstjernen --chroot …`, which
replaces the whole list, so name every chroot to keep. Then rebuild the
current source RPM. COPR disables the chroots of end-of-life releases
and removes their packages after a grace period.

## Troubleshooting

* **`Dependency "…" not found` or `… needs …: install them` at
  `meson setup`** — an `auto` feature gained a dependency that
  `BuildRequires` does not list; add it, or disable the feature.
* **A subproject download fails** — a `subprojects/*.wrap` moved to a
  release whose tarball is not among the spec's sources.
* **Sandbox warnings at runtime** (`seccomp: load failed`) — harmless
  outside a confined environment; see `security-model.md`.
