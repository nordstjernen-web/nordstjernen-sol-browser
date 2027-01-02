Nordstjernen web browser
========================

[![Best viewed in Nordstjernen Browser](docs/best-viewed-in-nordstjernen-badge.svg)](https://nordstjernen.org)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-blue?style=flat-square)](COPYING)
[![Latest release](https://img.shields.io/github/v/release/nordstjernen-web/nordstjernen-sol-browser?style=flat-square)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/releases/latest)
[![npm package](https://img.shields.io/npm/v/nordstjernen-browser?style=flat-square&logo=npm)](https://www.npmjs.com/package/nordstjernen-browser)
[![PyPI package](https://img.shields.io/pypi/v/nordstjernen-browser?style=flat-square&logo=pypi&logoColor=white)](https://pypi.org/project/nordstjernen-browser/)

Nordstjernen Sol is an independent web browser in C, started in 2026 and
focused on modern HTML, CSS and JavaScript standards.

**Windows:** install Nordstjernen Web Browser from the [Windows store](https://apps.microsoft.com/detail/9nw8t7w5z4pl).

![Nordstjernen 1.0.63 showing the Wikipedia article on The Blue Marble, a photograph of the Earth](docs/screenshot.png)

**Current release:** **1.0.63** (January 2027) — see [Changelog.md](Changelog.md).

## Download

| Platform | Download |
|----------|----------|
| Windows 10 (1809 or later), x64 | [Microsoft Store](https://apps.microsoft.com/detail/9nw8t7w5z4pl) |
| Android 14 or later (arm64, x86_64) | [Google Play](https://play.google.com/store/apps/details?id=org.nordstjernen.WebBrowser) |
| macOS (Apple Silicon) | notarised `.dmg` on [GitHub Releases](https://github.com/nordstjernen-web/nordstjernen-sol-browser/releases) |
| Debian 13, Ubuntu 26.04, Fedora 45 (x86_64) | `.deb` and `.rpm` packages and a portable Linux `.zip` on [GitHub Releases](https://github.com/nordstjernen-web/nordstjernen-sol-browser/releases) |
| Other Linux (x86_64, glibc) | `.AppImage` on [GitHub Releases](https://github.com/nordstjernen-web/nordstjernen-sol-browser/releases) |
| Fedora 44, 45, Rawhide (x86_64, aarch64) | [`andreasrosdal/nordstjernen`](https://copr.fedorainfracloud.org/coprs/andreasrosdal/nordstjernen/) on Fedora COPR: `sudo dnf copr enable andreasrosdal/nordstjernen` — see [docs/Fedora.md](docs/Fedora.md) |
| openSUSE (x86_64) | [`home:andreasrosdal/nordstjernen`](https://build.opensuse.org/package/show/home:andreasrosdal/nordstjernen) on the openSUSE Build Service |
| npm (Linux, macOS, BSD, Windows) | `npm install -g nordstjernen-browser` — see [npm/README.md](npm/README.md) |
| PyPI (Linux, macOS, BSD, Windows) | `pip install nordstjernen-browser` — see [pip/README.md](pip/README.md) |
| Java/JVM | [`org.nordstjernen:nordstjernen-java`](https://github.com/nordstjernen-web/nordstjernen-sol-browser/packages) on GitHub Packages (Maven, with the Linux x86_64 JNI libraries); see [java/README.md](java/README.md) |
| Alpine (musl), Arch, FreeBSD, NetBSD | build from source — see [docs/](docs/README.md) |

## What it is

- **Independent.** Its own HTML, CSS and layout engine with no upstream
  browser code, and a JavaScript engine built on QuickJS. About 317,000 lines
  of C and 9,000 of Rust: small enough for one person to read and audit.
- **Standards first.** Modern HTML, CSS and JavaScript, measured against the
  specifications and the shared test suites (web-platform-tests, test262).
- **Secure.** Every tab runs in its own sandboxed renderer process, there is
  no JIT, and the JavaScript heap lives in a guarded 4 GB cage.
- **Private.** No telemetry and no update pings; HTTPS-First, tracking
  parameter stripping and third-party cookie blocking are on by default.

The full feature list, the test results, the security summary and the other
browser editions (Northstar, Southstar, Weststar) are in
[docs/Overview.md](docs/Overview.md).

## Build

On Debian and Ubuntu:

```sh
git clone https://github.com/nordstjernen-web/nordstjernen-sol-browser.git
cd nordstjernen-sol-browser
sudo apt build-dep .
meson setup builddir && meson compile -C builddir
./builddir/src/gtk/nordstjernen
```

Other systems: [Linux](docs/Linux.md), [Windows](docs/Windows.md),
[macOS](docs/macOS.md), [Android](docs/Android.md); every library and its
minimum version is in [docs/Dependencies.md](docs/Dependencies.md).

## Documentation

- [docs/Overview.md](docs/Overview.md) — features, standards, security, installing and building in detail.
- [docs/README.md](docs/README.md) — index of all documentation.
- [docs/Software-Architecture.md](docs/Software-Architecture.md) — how the browser is put together.
- [docs/security-model.md](docs/security-model.md) — the threat model; report a vulnerability through [SECURITY.md](SECURITY.md).
- [docs/Controls.md](docs/Controls.md) — keyboard, mouse and touch controls.
- [Changelog.md](Changelog.md) — what changed in each release.

## License

Dual-licensed, at your option, under the GNU General Public License version 3
or later ([COPYING](COPYING)) or the Nordstjernen Source License v1.0
(`LicenseRef-NSL-1.0 OR GPL-3.0-or-later`). See [License.md](License.md);
bundled third-party components keep their own licenses
([THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md)).

## Community

Nordstjernen is developed by a team located in Norway, Poland and Spain.
Project home: <https://nordstjernen.org> · [Join the Discord](https://discord.gg/4W959nW5vF)

## Builds
[![linux](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/linux.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/linux.yml)
[![macos](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/macos.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/macos.yml)
[![windows](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/windows.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/windows.yml)
[![android](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/android.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/android.yml)
[![java](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/java.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/java.yml)
[![freebsd](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/freebsd.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/freebsd.yml)
[![netbsd](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/netbsd.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/netbsd.yml)
[![musl](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/musl.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/musl.yml)

<img src="docs/nordstjernen-now.gif" alt="Nordstjernen Now!" width="140"> <img src="docs/best-viewed-in-nordstjernen.gif" alt="Best viewed in Nordstjernen" width="140">

----

Copyright 2026 Andreas Røsdal
