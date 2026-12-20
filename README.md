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

![Nordstjernen 1.0.58 playing a YouTube video](docs/screenshot.png)

**Current release:** **1.0.58** (December 2026) — see [Changelog.md](Changelog.md).

## Download

| Platform | Download |
|----------|----------|
| Windows 10 (1809 or later), x64 | [Microsoft Store](https://apps.microsoft.com/detail/9nw8t7w5z4pl) |
| Android 14 or later (arm64, x86_64) | [Google Play](https://play.google.com/store/apps/details?id=org.nordstjernen.WebBrowser) |
| macOS (Apple Silicon) | notarised `.dmg` on [GitHub Releases](https://github.com/nordstjernen-web/nordstjernen-sol-browser/releases) |
| Debian 13, Ubuntu 26.04, Fedora 45 (x86_64) | `.deb` and `.rpm` packages and a portable Linux `.zip` on [GitHub Releases](https://github.com/nordstjernen-web/nordstjernen-sol-browser/releases) |
| Other Linux (x86_64, glibc) | `.AppImage` on [GitHub Releases](https://github.com/nordstjernen-web/nordstjernen-sol-browser/releases) |
| openSUSE (x86_64) | [`home:andreasrosdal/nordstjernen`](https://build.opensuse.org/package/show/home:andreasrosdal/nordstjernen) on the openSUSE Build Service |
| npm (Linux, macOS, BSD, Windows) | [`nordstjernen-browser`](https://www.npmjs.com/package/nordstjernen-browser), see below |
| PyPI (Linux, macOS, BSD, Windows) | [`nordstjernen-browser`](https://pypi.org/project/nordstjernen-browser/), see below |
| Java/JVM | [`org.nordstjernen:nordstjernen-java`](https://github.com/nordstjernen-web/nordstjernen-sol-browser/packages) on GitHub Packages (Maven, with the Linux x86_64 JNI libraries); see [java/README.md](java/README.md) |
| Alpine (musl), Arch, FreeBSD, NetBSD | build from source — see [docs/](docs/README.md) |

Packaging scripts for `.deb`, AppImage, RPM, Alpine, the BSDs, the macOS
`.dmg`, MSIX and the Windows installer are in `scripts/`; the Arch `PKGBUILD`
is in `packaging/arch/` and the openSUSE spec in `nordstjernen.spec`.

### Install with npm

```sh
sudo npm install -g nordstjernen-browser
nordstjernen https://nordstjernen.org
```

Use `sudo` on Linux, macOS and the BSDs, where npm's global directory belongs
to root, but not on Windows. Apple Silicon Macs get the notarised release
build; everywhere else the package builds the release source against your
system's libraries (on Windows with MSYS2's UCRT64 toolchain) and first names
any build dependency that is missing. See [npm/README.md](npm/README.md).

### Install with pip

```sh
pip install nordstjernen-browser
nordstjernen https://nordstjernen.org
```

The first `nordstjernen` run puts the browser in place the same way as the
npm package, in your user data directory; `nordstjernen-install --remove`
deletes it again. See [pip/README.md](pip/README.md).

## Standards, security and size

**Standards.** Behaviour is measured against the spec text, section by
section, not against another browser. The walk-through of the in-scope WHATWG
HTML standard (§1–§16) in [docs/HTML-compatibility.md](docs/HTML-compatibility.md)
records **145 spec rows fully implemented, 31 partial, 0 absent** (December 2026),
besides a handful of non-goals by design: `embed`/`object` plugins,
`frame`/`frameset`, `applet`, telemetry, and AI-style web APIs.
The shared test suites, run locally:

| Suite | Passing |
|-------|---------|
| The whole of [WPT](docs/wpt-full-report-2026-12-10.md) through its own runner, `wpt run nordstjernen`: all 73,879 tests (10 December 2026) | wpt.fyi-style score 36,508 (49.4 %); 1,661,183 of 2,176,288 testharness subtests (76.3 %; 55.0 % without the `encoding/` tables); 14,996 of 29,932 reftests; 2,144 of 2,204 crashtests |
| [test262](https://github.com/tc39/test262) on the QuickJS engine (the revision upstream QuickJS pins, November 2026) | 53,003 of 53,021 tests (18 known failures) |

**Security.** Each tab's engine runs in its own renderer process behind an
IPC and shared-memory boundary. On Linux the renderer and the audio helper
are sandboxed with seccomp and Landlock (the UI shell with Landlock); on a
kernel without Landlock the browser starts with seccomp only and warns on
the start page; on macOS the shell and every
renderer run under a Seatbelt profile that denies file writes outside the
browser's own data, cache and temporary directories (the shell may also
write to Downloads), and renderers can neither start programs nor send
AppleEvents; on Windows the shell and the renderers run with process
mitigation policies (forced ASLR, strict handle checks, disabled extension
points, restricted image loads, and no child processes for renderers), but
there is no AppContainer or filesystem sandbox yet. The browser refuses to
run as root on Linux and macOS and drops administrator rights at start-up on
Windows. The FreeBSD and NetBSD builds have no sandbox yet. Neither the JavaScript nor the
WebAssembly engine has a JIT, and each renderer's JavaScript heap is a
4 GB cage with guard regions, holding 32-bit offsets and no host pointers
([docs/heap-hardening.md](docs/heap-hardening.md)). about:nordstjernen shows which sandbox layers
are active. See
[docs/security-model.md](docs/security-model.md); to report a vulnerability,
see [SECURITY.md](SECURITY.md).

**Minimalism.** The browser is about 317,000 lines of project C and headers
(about 294,000 for the engine without the GTK shell) and about 9,000 lines
of Rust for the HTML and URL parsers, excluding vendored libraries and
generated tables — small enough for one person to read and audit end to end.
[docs/Software-Architecture.md](docs/Software-Architecture.md) maps the whole
system.

## Browser variants

| Browser | What it is | Downloads |
|---------|------------|-----------|
| **Nordstjernen Sol** (this repository) | the full browser: tabs in sandboxed renderer processes, builds for desktop and Android | [![GitHub All Releases](https://img.shields.io/github/downloads/nordstjernen-web/nordstjernen-sol-browser/total?style=flat-square&logo=github)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/releases) |
| [Northstar Web Browser](https://github.com/nordstjernen-web/northstar-web-browser) | the GPL-only minimalist edition: one process, one page per window | [![GitHub All Releases](https://img.shields.io/github/downloads/nordstjernen-web/northstar-web-browser/total?style=flat-square&logo=github)](https://github.com/nordstjernen-web/northstar-web-browser/releases) |
| [Southstar](https://github.com/nordstjernen-web/southstar-browser) | this browser rewritten in Rust | [![GitHub All Releases](https://img.shields.io/github/downloads/nordstjernen-web/southstar-browser/total?style=flat-square&logo=github)](https://github.com/nordstjernen-web/southstar-browser/releases) |
| [Weststar](https://github.com/nordstjernen-web/weststar-sdl-browser) | a fork of Northstar on SDL instead of GTK, with its own rasterizer and text layout; runs on Linux and Windows, including Windows XP | [![GitHub All Releases](https://img.shields.io/github/downloads/nordstjernen-web/weststar-sdl-browser/total?style=flat-square&logo=github)](https://github.com/nordstjernen-web/weststar-sdl-browser/releases) |

<img src="docs/nordstjernen-now.gif" alt="Nordstjernen Now!" width="140">

## Browser features

- **HTML and CSS** — HTML is parsed by the project's own HTML5 parser, written in safe Rust; XHTML, SVG
  and other XML documents go through an in-tree namespaced XML parser, and
  JSON and XML responses are shown pretty-printed. The CSS engine covers the
  modern cascade and CSSOM (`@layer`, `@scope`, nesting, `:has()`,
  `@property`), Media Queries Level 4, size container queries, flex, grid
  (with partial subgrid), multi-column, sticky positioning, scroll snap, 2D
  and 3D transforms, filters, masks and blend modes, transitions, animations,
  scroll-driven animations, `@starting-style`, `@counter-style`, CSS Color
  4/5 (`light-dark()` and `contrast-color()` too), anchor positioning,
  variable fonts, `hyphens: auto` and the Custom Highlight API. Not yet:
  `style()` container queries, orthogonal flows in vertical writing modes,
  ruby layout, painting
  `clip-path: path()`/`shape()`, and floats wrapping around `shape-outside`. See
  [docs/CSS-compatibility.md](docs/CSS-compatibility.md).
- **Text layout** — desktop builds shape text with web-text-lib, a Pango fork
  in `src/web-text-lib/` that caches shaped glyph strings, itemisation,
  line-break attributes and font metrics across layouts, so a run reaches
  HarfBuzz once instead of three times; a line break reuses the shaped
  glyphs wherever HarfBuzz marks the cut as safe.
  Android uses the system Pango.
- **JavaScript** — the QuickJS interpreter: an in-tree, heap-hardened fork of
  Fabrice Bellard's QuickJS with `Temporal` and `Intl` without ICU
  ([docs/quickjs.md](docs/quickjs.md)). It runs the DOM, Shadow DOM
  (declarative too), custom elements (including customized built-ins and
  `ElementInternals`), import maps, the Popover API and invoker commands,
  observer APIs, Canvas 2D (`Path2D`, `ImageBitmap`, `DOMMatrix`, and
  `OffscreenCanvas`, also in workers with 2D or WebGL contexts),
  WebCrypto over OpenSSL, the Navigation API, `window.open()` popups that
  message their opener, dedicated, module and shared Web Workers, Service
  Workers, Streams and Compression Streams, IndexedDB over SQLite, the Cache
  API, `cookieStore`, WebSocket, `EventSource`, Web Animations, same-document
  View Transitions (a whole-page cross-fade), Fullscreen, Pointer Lock,
  Trusted Types, Speculation Rules (prefetch and prerender), CSS Typed OM,
  `setHTML()`, `moveBefore()` and `CloseWatcher`.
  Some interfaces exist only so that feature checks pass and do nothing
  yet: WebRTC, Notifications, Geolocation, Gamepad and `getDisplayMedia()`
  among them, and Web Locks grants every lock at once.
  Web Authentication (passkeys and
  security keys) works on Windows through Windows Hello; on other systems
  requests are rejected for now ([docs/webauthn.md](docs/webauthn.md)). Much of the higher-level Web API
  is a JavaScript prelude (`data/js/polyfills.js`) compiled into the binary.
- **Networking** — HTTP/2 over libcurl (HTTP/3 only with `NS_FORCE_HTTP3`
  set) with HSTS, HTTPS-First (on by default), Content Security Policy
  (most of Level 3: nonces, hashes, `'strict-dynamic'` and the
  `-elem`/`-attr` directives, without violation reports), subresource
  integrity for scripts and stylesheets, CORS, COEP and CORP, mixed-content
  blocking, Permissions Policy, Fetch Metadata headers, 103 Early Hints,
  Encrypted Client Hello and post-quantum key exchange where libcurl and
  OpenSSL provide them, Brotli and Zstandard decoding,
  compression dictionary transport (RFC 9842), cookies
  partitioned by top-level site (third-party cookies blocked by default),
  speculative subresource loading and a `Vary`-aware HTTP cache. HTTP, HTTPS
  and SOCKS proxies ([docs/Proxy.md](docs/Proxy.md)) and DNS-over-HTTPS are
  configurable.
- **Images and fonts** — Wuffs decodes PNG/APNG, GIF, BMP, JPEG and simple
  WebP; libwebp handles extended (alpha and animated) WebP; ICO and SVG are
  rendered in-engine, SVG with SMIL animation; AVIF and JPEG XL are optional
  build features (AVIF is not decoded on Windows, and neither is on
  Android). PDFs open in a
  sandboxed PDF.js viewer.
  Web fonts load as TTF/OTF, WOFF and WOFF2.
- **Media** — `<video>` plays inline: MPEG-1 decoded in-tree by
  [pl_mpeg](https://github.com/phoboslab/pl_mpeg), WebM and Ogg (VP9, VP8,
  Theora, Opus, Vorbis) through FFmpeg's libav, and MP4 with H.264/AAC through
  the operating system's decoders (Media Foundation, VideoToolbox, MediaCodec,
  GStreamer), never a bundled one, using the GPU where available; AV1 and
  HEVC play where the system has a decoder for them. Where the system
  decodes H.264 but has no hardware decoder for VP9, VP8 or AV1, MSE codec
  checks report those as unsupported so streaming sites pick H.264
  (`NS_MEDIA_SOFTWARE_CODECS` overrides this). MSE and
  `blob:` streaming, HLS and DASH through a built-in MSE player, and WebVTT
  `<track default>` subtitles work. `<audio>` plays MP3 and, with libav, WebM,
  Ogg, Opus, FLAC, WAV and MP4/M4A (AAC). All audio plays through a separate `nordstjernen-audio` helper
  over SDL3. See [docs/media.md](docs/media.md).
- **Web Audio and capture** — `AudioContext`/`OfflineAudioContext` graphs are
  mixed in-engine by a simplified stereo renderer (no `AudioWorklet`);
  `getUserMedia` reaches the microphone and, on Linux, a V4L2 webcam, behind
  a per-site permission prompt.
- **WebGL, WebGPU and WebAssembly** — on desktop, WebGL 1/2, on by default
  (WebGL 1 only on macOS, over OpenGL 4.1; [docs/webgl.md](docs/webgl.md))
  and experimental `navigator.gpu` over wgpu-native, on by default and
  switchable in Settings ([docs/webgpu.md](docs/webgpu.md)); the core
  WebAssembly JS API (MVP, reference types, bulk memory, SIMD, threads with
  shared memory, and the legacy exception-handling proposal) on the WAMR
  interpreter
  ([docs/webassembly.md](docs/webassembly.md)).
- **MathML** — a minimalist presentation-MathML renderer for fractions,
  roots, scripts, under/over, fences and tables, laid out inline on the text
  baseline.
- **Process per tab** — the GTK app is a thin shell that composites the
  shared-memory tiles each tab's sandboxed `nordstjernen-renderer` paints and
  forwards input over an HTTP/JSON control channel, so a page can't take down
  the UI. A tab changes renderer when it navigates to another site
  ([docs/security-model.md](docs/security-model.md)). `--single-process`
  limits the browser to one tab and one renderer process
  ([docs/single-process-mode.md](docs/single-process-mode.md)). After a
  crash, the next launch opens the start page with a note that the browser
  crashed ([docs/Software-Architecture.md](docs/Software-Architecture.md)).
- **Privacy** — no telemetry or update pings. HTTPS-First, stripping of
  tracking parameters (`utm_*`, `gclid`, `fbclid`, `msclkid`, …) and blocking of
  third-party cookies are on by default; Do Not Track and Global Privacy
  Control are opt-in. Safe browsing blocks known phishing and malware sites
  with Google Safe Browsing and a local blocklist (see
  [Google Safe Browsing](#google-safe-browsing)). Private tabs (`Ctrl+Alt+P`)
  and `--private` windows leave no cookies, HTTP cache, local storage,
  IndexedDB data or HSTS entries behind ([docs/privacy-policy.md](docs/privacy-policy.md)).
- **UI** — tabs, bookmarks, history, downloads, find-in-page, zoom, full
  screen, a chromeless `--kiosk` window, a light or dark theme that follows
  the system (`color_scheme` in the configuration file overrides it), search
  engine presets, per-site permissions (camera and microphone, WebGL,
  downloads, pop-ups, pointer lock, full screen), `view-source:`, printing
  and saving as PDF or PNG, Developer Tools (Console, Network, Performance, Layout and
  Elements), a Task Manager (`Shift+Esc`), optional spell checking through Enchant, and a C embedding API
  ([docs/Embedding.md](docs/Embedding.md)). The UI follows the
  operating-system language: 40 catalogues translate the browser's name and
  13 also cover the core interface ([docs/i18n.md](docs/i18n.md)).
- **Automation** — `--headless` with
  `--dump=text|dom|layout|png:FILE|pdf:FILE|print:FILE`, `--export=pdf:FILE`,
  `--eval=` and `--viewport=` drives the engine from scripts
  (`nordstjernen --help` lists the options). `nordstjernen --mcp` is a
  built-in MCP server that lets a local agent read and drive the browser
  window; it is off until allowed in Settings or with `--remote-control`,
  loopback only and token-authenticated
  ([docs/remote-control.md](docs/remote-control.md)). `nordstjernen
  --webdriver` serves the W3C WebDriver protocol for Selenium, WebdriverIO
  and other test frameworks, one sandboxed renderer per window
  ([docs/webdriver.md](docs/webdriver.md)).
- **Extensions** — WebExtensions (Manifest V2 and V3) from `.xpi`, `.crx`
  and `.zip` packages: content scripts, background scripts and service
  workers, toolbar popups and options pages, `storage`, `runtime` messaging
  (no `runtime.connect` ports yet), `alarms`, `scripting`, part of `tabs`,
  and content blocking through static, dynamic and session
  `declarativeNetRequest` rules and Adblock Plus/EasyList filter lists
  ([docs/extensions.md](docs/extensions.md)).
- **Java/JVM** — `Engine`, `BrowserContext` and `Page` in
  `org.nordstjernen.browser` drive pages in sandboxed renderer processes, so
  an engine crash can't take down the JVM; `org.nordstjernen.agent` adds an
  agent API and an MCP server, and `org.nordstjernen.Nordstjernen` runs the
  engine in-process over JNI. The fat jar is also a Swing
  browser (`java -jar nordstjernen-java.jar <url>`); JDK 21 is required. See
  [java/README.md](java/README.md).

## Ad blocking with uBlock Origin Lite

Nordstjernen runs
[uBlock Origin Lite](https://github.com/uBlockOrigin/uBOL-home). Choose
**Plug-ins** in the toolbar menu (or Settings → Plug-ins) and press
**Install** next to it, or put its
`.xpi` from addons.mozilla.org into `~/.local/share/nordstjernen-extensions/`
(on Windows `%LOCALAPPDATA%\nordstjernen-extensions\`) yourself. New tabs
then block with about 19,000 rules. The Plug-ins page also installs other
extension packages, turns plug-ins off and removes them. The puzzle-piece
button in the toolbar opens uBlock Origin Lite's popup, where the filtering
mode is set per site, and its cog opens the dashboard. Steps and a
screenshot are in [docs/ublock-origin-lite.md](docs/ublock-origin-lite.md).

## Google Safe Browsing

Nordstjernen warns before opening a site that
[Google Safe Browsing](https://safebrowsing.google.com/) lists as phishing,
malware or unwanted software, checking every navigation and redirect.

- **Private by design.** Google's hash-prefix lists are kept on your device.
  Only a 4-byte hash prefix is sent to Google, and only when an address
  matches one, never the address itself.
- **On by default.** Turn it off under Settings → Privacy → "Block dangerous
  sites". about:nordstjernen shows its status and list sizes.
- **Builds without a key** (`NS_SAFE_BROWSING_API_KEY`, at compile time or in
  the environment when the browser starts) use only the local blocklist: the
  list shipped with the browser plus your own
  `~/.config/nordstjernen/safebrowsing.list` (on Windows
  `%LOCALAPPDATA%\nordstjernen\safebrowsing.list`).

## Build

On Debian and Ubuntu, `apt build-dep .` installs everything
`debian/control` lists, so no optional feature (AVIF, JPEG XL, H.264 video,
spell checking, PDF) is silently left out:

```sh
sudo apt install git
git clone https://github.com/nordstjernen-web/nordstjernen-sol-browser.git
cd nordstjernen-sol-browser
sudo apt build-dep .
meson setup builddir && meson compile -C builddir
./builddir/src/gtk/nordstjernen
```

Windows, Fedora, openSUSE, Arch Linux and macOS instructions are in
[docs/](docs/README.md); keyboard, mouse and touch controls are in
[docs/Controls.md](docs/Controls.md).

Nordstjernen is an independent engine with no upstream browser code. A
build needs a C compiler, `rustc` 1.100 or newer, meson, GTK 4 and libcurl
8.11 or newer, among others; [docs/Dependencies.md](docs/Dependencies.md)
lists every vendored, downloaded, required and optional library with its
minimum version and build switch.

Nordstjernen loads all its web content through libcurl, so use the newest
curl your system offers: curl 8.24.0 fixes 19 security vulnerabilities
found in 8.23.0 and earlier ([curl's
advisories](https://curl.se/docs/security.html)). Distributions usually
backport such fixes to the libcurl version they ship, so keeping the
system's `libcurl` package updated is enough there. Where curl comes from
Homebrew or MSYS2, or is built by hand, use 8.24.0 or newer.

`meson install` also installs `open-browser-nordstjernen`, a link to
`nordstjernen`. The `.deb` and `.rpm` packages register it with
`update-alternatives`; on Windows the installer registers it under App Paths
and the MSIX package as an execution alias. It replaces the old `internet-browser` name.

## License

Nordstjernen is dual-licensed: use it under **either** the Nordstjernen
Source License v1.0 **or** the GNU General Public License version 3 or later,
at your option (`LicenseRef-NSL-1.0 OR GPL-3.0-or-later`).

- **GPL-3.0-or-later** — free software: use, modify and redistribute it for
  any purpose, provided derivative works are also released under the GPL. See
  [COPYING](COPYING).
- **NSL-1.0** — use, modify and redistribute freely, except as a competing
  browser; each release becomes MIT after ten years. It is inspired by the
  [Functional Source License](https://fsl.software/).

See [License.md](License.md) for the full terms. Commercial licenses by
agreement. Bundled third-party components keep their own licenses
([THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md)).

# Development team
Nordstjernen is developed by a team located in Norway, Poland and Spain.  

Project home: <https://nordstjernen.org>  

[Join the Discord](https://discord.gg/4W959nW5vF)  

## Builds
[![linux](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/linux.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/linux.yml)
[![macos](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/macos.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/macos.yml)
[![windows](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/windows.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/windows.yml)
[![android](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/android.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/android.yml)
[![java](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/java.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/java.yml)
[![freebsd](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/freebsd.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/freebsd.yml)
[![netbsd](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/netbsd.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/netbsd.yml)
[![musl](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/musl.yml/badge.svg?branch=main)](https://github.com/nordstjernen-web/nordstjernen-sol-browser/actions/workflows/musl.yml)

<img src="docs/best-viewed-in-nordstjernen.gif" alt="Best viewed in Nordstjernen" width="140">

----

Copyright 2026 Andreas Røsdal
