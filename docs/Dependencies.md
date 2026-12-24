# Dependencies

What a Nordstjernen build is made of: the code vendored in the tree, the
sources meson downloads, and the system libraries it links. The per-platform
package names are in [Linux.md](Linux.md), [Windows.md](Windows.md) and
[macOS.md](macOS.md).

Nordstjernen is an independent engine — no upstream browser code.

The HTML5 parser (`src/html5_rs/`) and the WHATWG URL parser (`src/url_rs/`)
are the project's own, in safe Rust with no crates, shared with Southstar.
Building therefore needs `rustc` 1.100 or newer; meson compiles the crates
with plain `rustc`, no Cargo.

**Vendored in-tree**, with no submodules:
[QuickJS](https://github.com/bellard/quickjs) (fork of
Bellard's engine, no JIT), [pl_mpeg](https://github.com/phoboslab/pl_mpeg)
(MPEG-1 video and MP2 audio), [minimp3](https://github.com/lieff/minimp3)
(MP3) and web-text-lib (the Pango fork).

**Downloaded by meson.** Unless they are installed, the first `meson setup`
fetches pinned upstream releases through the wraps in `subprojects/` and
checks their SHA-256; Wuffs and WAMR get their local patches from
`subprojects/packagefiles/`. They are [Wuffs](https://github.com/google/wuffs)
(memory-safe image decoding, always needed),
[WAMR](https://github.com/bytecodealliance/wasm-micro-runtime) (the
WebAssembly interpreter; `-Dwasm=disabled` drops it),
[PDF.js](https://mozilla.github.io/pdf.js/) (`-Dpdfjs=disabled`),
[wgpu-native](https://github.com/gfx-rs/wgpu-native) for WebGPU, linked
statically (`-Dwebgpu=disabled`), and the header-only
[SIMDe](https://github.com/simd-everywhere/simde) for WebAssembly SIMD
(`-Dwasm_simd=disabled`). For a build without network, fetch the Wuffs,
WAMR and PDF.js tarballs ahead of time with
`scripts/fetch-wrap-sources.sh subprojects/packagecache`.

**Required system libraries:**

| Library | Min version | Role |
|---------|-------------|------|
| GTK 4 | **≥ 4.22.1 on Windows** (MSYS2 stock), ≥ 4.14 elsewhere (≥ 4.22 preferred) | UI toolkit, GSK renderer |
| GLib / GModule, Pango, cairo, HarfBuzz, FriBidi, fontconfig | (ship with GTK; web-text-lib needs GLib ≥ 2.80, cairo ≥ 1.18, HarfBuzz ≥ 8.3, FriBidi ≥ 1.0.6, fontconfig ≥ 2.15) | core types, dynamic module loading, text shaping, 2D drawing |
| libepoxy | — (with EGL on Linux) | OpenGL/ES function dispatch for WebGL |
| glslang | — (desktop; `-Dglslang=disabled` drops WebGL) | validates every WebGL shader before it reaches the GPU driver |
| libcurl | ≥ 8.11, built with the `ws`/`wss` protocols | HTTP/2 networking, HSTS, native WebSocket (cookies are handled by the browser, see [cookies.md](cookies.md)) |
| OpenSSL (libcrypto) | — | WebCrypto (`crypto.subtle`) |
| uchardet | — | charset detection |
| libpsl | — | public-suffix list for cookie scoping |
| SQLite | ≥ 3.46.1; 3.51.3 or newer (or 3.50.7) recommended, which fix a WAL corruption bug, and setup warns below that | IndexedDB, cookies, history, HTTP cache index |
| libwebp, libwebpdemux | — | extended (alpha and animated) WebP decoding |
| zlib | — | `CompressionStream` / `DecompressionStream` |
| FFmpeg libav\* | ≥ 6.0 (Linux, Windows; optional on macOS and the BSDs) | inline WebM/Ogg (VP9/VP8/Theora video, Opus/Vorbis audio) |
| libseccomp | — (Linux only) | renderer syscall sandbox |
| GStreamer | ≥ 1.20 (Linux; optional on the BSDs) | H.264/AAC, and VP9/AV1/HEVC in hardware through VA-API |
| SDL3 | ≥ 3.2 (desktop; optional on Android and with `-Dprofile=claude`) | audio output and microphone capture; `-Daudio=disabled` builds a silent browser |

**Optional libraries**, auto-detected or selected at build time:

| Library | Build switch | Role |
|---------|--------------|------|
| FFmpeg libav\* | `-Dlibav` (macOS and the BSDs) | inline WebM/Ogg where it is not required |
| GStreamer | `-Dgstreamer` (the BSDs) | H.264/AAC where it is not required |
| brotli | auto | `br` content encoding and WOFF2 fonts |
| zstd | auto | `zstd` content encoding |
| FreeType | auto | WOFF/WOFF2 unpacking |
| libavif | `-Davif` | AVIF images |
| libjxl | `-Djxl` | JPEG XL images |
| sys/sdt.h (systemtap-sdt-dev) | `-Dusdt` (Linux, header only) | USDT trace probes for profiling ([Profiling-Linux.md](Profiling-Linux.md)) |
| Enchant | `-Denchant` | spell checking of editable text |
| pdfjs-dist | `-Dpdfjs` (fetched by a meson wrap, installed to `share/nordstjernen/pdfjs`) | the PDF viewer |
| libdatachannel | `-Dwebrtc` (pkg-config, CMake package or `-Ddatachannel_root`) | WebRTC peer connections and data channels (`docs/webrtc.md`) |
| libopus | with `-Dwebrtc` (pkg-config `opus`) | Opus encode and decode for WebRTC call audio |
| libvpx | optional with `-Dwebrtc` (pkg-config `vpx`) | VP8 encode and decode for WebRTC call video |
| wgpu-native | `-Dwebgpu` (the BSDs, musl, Windows on Arm) | WebGPU where wgpu-native publishes no release; not built for Android |
