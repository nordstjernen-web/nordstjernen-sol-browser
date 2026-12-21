# Nordstjernen documentation

Index of the docs in this directory. The short introduction is the
top-level [README.md](../README.md), and [Overview.md](Overview.md) has the
feature list, the standards and security summary, the browser variants and
the install and build notes; the development plan is
[NORDSTJERNEN.md](../NORDSTJERNEN.md); the AI working rules are in
[CLAUDE.md](../CLAUDE.md) (Claude) and [AGENTS.md](../AGENTS.md) (Codex).
Release notes are in [Changelog.md](../Changelog.md), vulnerability
reporting in [SECURITY.md](../SECURITY.md), the threat model and defences in
[security-model.md](security-model.md), and licensing in
[License.md](../License.md) and
[THIRD-PARTY-LICENSES.md](../THIRD-PARTY-LICENSES.md).

## Using the browser

- [Controls.md](Controls.md) — keyboard, mouse, and touch controls.
- [printing.md](printing.md) — printing to paper or PDF, and the CSS that paginates it (`@page`, `@media print`, `break-*`).
- [media.md](media.md) — how `<video>`/`<audio>` play (MPEG-1, WebM via FFmpeg, H.264/AAC through the operating system's decoders, MSE, the audio helper process, WebVTT `<track>` captions).
- [Proxy.md](Proxy.md) — proxies and VPNs.
- [privacy-policy.md](privacy-policy.md) — what the browser does and does not collect.
- [remote-control.md](remote-control.md) — let a local agent such as Claude Code drive the browser through the built-in MCP server (`nordstjernen --mcp`).
- [webdriver.md](webdriver.md) — drive the browser from Selenium, WebdriverIO and other WebDriver clients (`nordstjernen --webdriver`).

## Install, build & packaging

- [Dependencies.md](Dependencies.md) — vendored code, downloaded sources, and required and optional libraries with their minimum versions.
- [Linux.md](Linux.md) — build, run, and package on Linux.
- [Windows.md](Windows.md) · [windows-store.md](windows-store.md) — Windows build and the Microsoft Store package.
- [macOS.md](macOS.md) — macOS install (first-launch quarantine step, troubleshooting), build, `.app`/`.dmg`, and distribution (Developer ID notarisation, Mac App Store).
- [Android.md](Android.md) — Android build and Google Play release.
- [Debian.md](Debian.md) · [Fedora.md](Fedora.md) · [opensuse.md](opensuse.md) · [Arch.md](Arch.md) · [Alpine.md](Alpine.md) — per-distro packaging: the Debian package and where its submission to Debian stands, the Fedora COPR repository, OBS, the AUR recipe and the APKBUILD.
- [npm.md](npm.md) · [pip.md](pip.md) — the `nordstjernen-browser` packages on npm and PyPI, which install a release build or build from source.
- [Nightly.md](Nightly.md) — the nightly build server and artifact matrix.
- [Embedding.md](Embedding.md) — embedding the engine in a C application.
- [engine-protocol.md](engine-protocol.md) — the versioned shell/renderer contract: handshake, endpoints, side channels.
- [Direction.md](Direction.md) — who the browser is for, what sets it apart, and the architectural commitments.
- [quickjs.md](quickjs.md) — the in-tree JavaScript engine, a fork of Fabrice Bellard's QuickJS: its local changes, browser hooks, the adapter, how to pull in a newer upstream commit (with the refresh log) and how to check a change.
- [quickjs-vs-quickjs-ng.md](quickjs-vs-quickjs-ng.md) — upstream QuickJS and quickjs-ng measured side by side: speed, memory, size, language features, test262, embedding API and project health.

## Architecture & internals

- [Software-Architecture.md](Software-Architecture.md) — the whole system, from the process model down to each engine subsystem.
- [Rendering.md](Rendering.md) — rendering and scrolling.
- [preloading.md](preloading.md) — the speculative preload scan, the request key that identifies a fetch, and the four layers that keep a subresource from being fetched twice.
- [cookies.md](cookies.md) — the browser-owned SQLite cookie store: one database per profile, in-memory set as the source of truth, write-behind flushes, libcurl kept out of cookies.
- [single-process-mode.md](single-process-mode.md) — the one-tab `--single-process` mode.
- [threading.md](threading.md) — the threading model.
- [heap-hardening.md](heap-hardening.md) — the JavaScript heap cage, compressed pointers and pointer tables: design, status, open items and benchmarks.

## Web platform & standards

- [HTML-compatibility.md](HTML-compatibility.md) — section-by-section WHATWG HTML coverage.
- [CSS-compatibility.md](CSS-compatibility.md) — CSS feature coverage.
- [webgl.md](webgl.md) — WebGL 1/2 over OpenGL ES, enabled by default.
- [webgpu.md](webgpu.md) — experimental WebGPU over wgpu-native, on at runtime by default.
- [webassembly.md](webassembly.md) — the WebAssembly JS API over WAMR.
- [extensions.md](extensions.md) — WebExtensions support: content scripts, background scripts, popups and options pages, content blocking with `declarativeNetRequest` and filter lists, and the supported part of `browser.*`.
- [games.md](games.md) — which well-known browser games play, which do not, the engine bugs behind them, and how to re-check with `scripts/games-check.sh`.
- [ublock-origin-lite.md](ublock-origin-lite.md) — how to install uBlock Origin Lite and check that it blocks, with a screenshot (`ublock-origin-lite.png`).
- [webauthn.md](webauthn.md) — Web Authentication (passkeys and security keys).
- [i18n.md](i18n.md) — rendering text in any script, and UI translation through the in-tree catalogue (no gettext).

## Testing & benchmarks

- [wpt.md](wpt.md) — running web-platform-tests against the browser (`--wpt`, `scripts/wpt-run.sh` and friends).
- [wpt-scores.md](wpt-scores.md) — tracked WPT scores over time and the improvement loop (generated by `scripts/wpt-score.sh`, with per-subtest state in `wpt-subtests.tsv`).
- [wpt-full-report-2026-12-10.md](wpt-full-report-2026-12-10.md) — the latest whole-suite run through WPT's own runner (`wpt run nordstjernen`), every test type, with memory tracking and the leak fixes that came out of it.
- [wpt-full-report-2026-12-08.md](wpt-full-report-2026-12-08.md) — the first run through wptrunner, the baseline the 2026-12-10 run compares against.
- [wpt-full-report-2026-12-05.md](wpt-full-report-2026-12-05.md) — the last whole-suite run with the in-tree driver (`scripts/wpt-full.py`, testharness tests only): regressions confirmed by a rerun, the 18 files that hang the browser and the largest gaps.
- [Profiling.md](Profiling.md) — agent-run performance investigations on any platform: CPU samples and trace spans, how to add a span, and how to write a platform page.
- [Profiling-Linux.md](Profiling-Linux.md) — the Linux commands for it, with perf and the engine's USDT probes.
- [Profiling-Windows.md](Profiling-Windows.md) — the Windows commands for it, with logman and the engine's TraceLogging events, and WPR for CPU samples.
- [Benchmarking.md](Benchmarking.md) — Speedometer 3.1 / 4.0-alpha benchmarking and the engine performance work it drove.
- [sitebench.md](sitebench.md) — the site benchmark: the most visited sites in Chrome and Nordstjernen, visual parity and load performance side by side.

## Other files

- `screenshot.png` — the screenshot shown in the top-level README, the npm and pip package pages and the AppStream metainfo.
- `software-architecture-diagram.png` — the diagram in [Software-Architecture.md](Software-Architecture.md), drawn by `scripts/arch-diagram/build_diagram.py`.
- `best-viewed-in-nordstjernen-badge.svg`, `best-viewed-in-nordstjernen.{svg,png,gif}`, `nordstjernen-now.{svg,png,gif}` — web badges; the top-level README shows the badge and the two GIFs.
- `demos/selectors-2026-07-14.html` — a demo page of selector and attribute features; `scripts/pgo-build.sh` renders `demos/*.html` as part of its training run.
- `wpt-subtests.tsv` — the data file of [wpt-scores.md](wpt-scores.md), written by `scripts/wpt-score.sh`.
