# Nordstjernen — Claude operating guide

Nordstjernen ("Nordstjernen Web Navigator") is a web
browser written in **C**, using **GTK 4** for the UI and
**libcurl** for networking. Targets Linux, macOS, and Windows.

See `README.md` for the product vision. Nordstjernen is a fresh
implementation — there is no upstream browser engine, no fork,
nothing imported.

Update Changelog.md

## Design constraints

- Minimalistic, compact, secure. Source should be readable and
  maintainable by a single human.
- HTML5 + modern CSS + modern JavaScript, supported pragmatically as
  far as is feasible without bloat.
- **No** AI-style web APIs. WebGL **is** supported: a working, minimalist
  WebGL 1 / 2 over OpenGL ES (`src/webgl.c`, see `docs/webgl.md`). It is
  enabled by default and can be disabled globally in Settings. Every
  shader is validated by the Khronos glslang front end
  (`src/glsl_validate.c`) before it reaches the driver, and the GL context
  is created with robust buffer access or not at all; glslang is therefore
  a required desktop dependency (`-Dglslang=disabled` drops WebGL). The `WebGLRenderingContext` /
  `WebGL2RenderingContext` interface objects also carry the GL enum
  constants so feature code resolves them without a live context.
- **WebGPU** (`navigator.gpu`) is an **experimental** feature that layers
  `src/webgpu.c` over the external
  [wgpu-native](https://github.com/gfx-rs/wgpu-native) library (the
  `webgpu.h`/`wgpu.h` headers are vendored in-tree under
  `third_party/wgpu-native/`). Like WebGL it is a **required** part of the
  build on glibc Linux, macOS and Windows (x86_64/aarch64): meson takes
  wgpu-native from its pkg-config file, from `-Dwgpu_native_root`, or else
  fetches the pinned release through `subprojects/wgpu-native-<platform>.wrap`
  and links it statically. On the BSDs, musl and Android — where
  wgpu-native publishes no release — it stays optional, and `-Dwebgpu=disabled`
  drops it anywhere. WebGPU is **on at runtime** by default, like WebGL; it
  can be switched off in Settings (the `webgpu` config key), and
  `--enable-webgpu` (which sets `NS_WEBGPU_ALLOW=1`, inherited by the
  sandboxed renderer) turns it on even when Settings has it off. When off,
  `navigator.gpu.requestAdapter()` resolves to `null`. The library is
  fetched, never committed. See `docs/webgpu.md`.
- **WebRTC** (`RTCPeerConnection`, data channels) layers `src/webrtc.c`
  and the engine script `data/js/webrtc.js` over the external
  [libdatachannel](https://github.com/paullouisageneau/libdatachannel)
  library (ICE, DTLS, SRTP, SCTP). Call audio (`src/webrtc_media.c`) is
  Opus over RTP through the system libopus, captured and played through
  SDL; call video (`src/webrtc_video.c`) is VP8 through the system
  libvpx, which is optional. The feature is optional and auto-detected
  (`-Dwebrtc`, `-Ddatachannel_root`); the libraries are system
  dependencies that are never vendored or committed, and without them
  the inert placeholder stays. See `docs/webrtc.md`.
- The **one vendored, in-tree** video codec is MPEG-1, decoded by the
  vendored MIT-licensed [pl_mpeg](https://github.com/phoboslab/pl_mpeg)
  single-file decoder (`subprojects/plmpeg/`, wrapped by
  `src/video_decode.c`). A `<video>` whose source is an `.mpg`/`.mpeg`/`.m1v`
  stream plays **inline** — frames are decoded in the sandboxed renderer
  and advanced off the animation tick (`src/video.c`), honouring
  `autoplay`/`loop`/`muted`/`poster` and click-to-play/pause. Audio plays
  via the unsandboxed `nordstjernen-audio` helper (`src/audio/main.c`),
  which decodes in-tree — pl_mpeg for the MPEG-1/MP2 track, the vendored
  CC0 [minimp3](https://github.com/lieff/minimp3) (`src/audio/minimp3.h`)
  for standalone `.mp3` files — and outputs through SDL3's audio device
  (WASAPI/CoreAudio/ALSA), mixing and resampling the streams itself. The
  renderer emits `open`/`play`/`pause`/`seek`/`stop`/`loop`/`volume`
  commands that ride the render-response `X-Audio` side-channel to the
  shell, which spawns and pumps the helper (`src/gtk/procview.c`).
  MSE video frames decode in the sandboxed renderer too (`src/video.c`):
  it keeps the appended segments in memory with their time ranges and
  feeds the decoder the contiguous buffered range around the playhead,
  so playback starts on the first media segment and a seek rebuilds the
  decoder at the segment holding the target (see `docs/media.md`). The
  in-tree decoders stay pl_mpeg (MPEG-1 video + MP2) + minimp3 (MP3) — don't
  vendor further single-file codecs. **WebM is the one FFmpeg-backed
  extension**, over `libav\*` (`libavformat`/`libavcodec`/`libavutil`/
  `libswscale`/`libswresample`, system packages — never vendored): the
  `libav` build path (`-DNS_HAVE_LIBAV`) adds inline
  **VP9/VP8 video** (libav demux+decode → swscale → texture, in
  `src/video_decode.c`) and **Opus/Vorbis audio** (decoded in the helper,
  `src/audio/main.c`) for `.webm`/`.opus`/`.ogg` sources. It is **required on
  Linux and Windows** (`libav_required` in `meson.build` — YouTube and most
  modern sites serve VP9/WebM, so the external-player fallback there is
  unacceptable; the Windows CI/packaging builds a minimal LGPL FFmpeg via
  `scripts/build-ffmpeg-lgpl.sh` and the `--werror` build fails without it)
  and **auto-detected on macOS** (a stock build there without libav carries no
  libav symbol or dependency and behaves exactly as before). The version floor
  is FFmpeg 6.0's library sonames (libavcodec ≥ 60, libavutil ≥ 58, …) — the
  oldest release carrying the `AVChannelLayout` API this code uses. Android
  stays on the external-player path — its dependency sysroot does not
  cross-build FFmpeg. **H.264 video and AAC audio are decoded by the
  operating system, never by a bundled decoder** (`src/media_os.h`): Media
  Foundation on Windows (`media_os_mf.c`, mfplat loaded at runtime),
  VideoToolbox/AudioToolbox on macOS (`media_os_vt.c`), MediaCodec on
  Android (`media_os_android.c`) and GStreamer on Linux/BSD
  (`media_os_gst.c`, required on Linux, optional on the BSDs, `-Dgstreamer`;
  it also takes VP9/AV1/HEVC when a hardware decoder exists). On Windows and
  macOS, VP9/AV1 decode on the GPU through FFmpeg's D3D11VA/VideoToolbox
  hwaccels (`src/video_decode.c`, gated by `ns_os_gpu_decodes`). libav only demuxes MP4
  for them (builds without libav use the in-tree `src/mp4.c` +
  `src/video_mp4.c` instead); don't add an H.264/AAC decoder to the LGPL FFmpeg build. Encrypted
  media (EME/Widevine) is out of scope. Other `<audio>` and other `<video>`
  codecs render a
  poster and play overlay; clicking resolves the media URL in the renderer
  (`ns_browser_media_at`) and reports it over the renderer protocol for
  embedders — the GTK shell does not launch an external player.
- UI strings are English-source and translated to the operating-system
  language at startup through the in-tree catalogue lookup (`src/i18n.c`,
  `data/i18n/*.lang`); English is the fallback for any string a catalogue
  does not cover. No gettext dependency.
- The JavaScript heap lives in a cage, in both engines: `JS_NewRuntime()`
  reserves one 4 GB address range per process (`quickjs-cage.c`) and
  `JSValue` holds a 32-bit offset into it (`JS_CAGE_BOXING` in
  `quickjs.h`). Browser code creates runtimes through `ns_js_runtime_new`
  / `ns_js_runtime_free` (`src/js_cage.c`) and takes ArrayBuffer backing
  memory it hands the engine from `ns_js_cage_shared_malloc`, never from
  `g_malloc`. The staged V8-style heap hardening plan, its invariants (no
  allocator bookkeeping inside the cage, no raw host or code pointers in
  heap objects) and its benchmarks live in `docs/heap-hardening.md`; keep
  engine changes for it small and grouped so upstream fixes keep merging.
  The machinery lives in `quickjs-cptr.h`, `quickjs-hardening.h` and
  `quickjs-cage.c` in `src/quickjs-bellard/`; after touching engine
  pointer fields run `scripts/quickjs-cage-rewrite.py --check`.
- Does not phone home, does not telemeter the user.
- Make good descriptive commit messages always

## Comments policy

**The code is self-explaining. Don't write code comments.**

- Each source file gets exactly one short header comment at the top
  naming the file and (at most) one sentence on what it does. That's
  it.
- No inline `/* … */` or `//` comments inside functions, in struct
  declarations, around tricky branches, or anywhere else. Rename a
  variable or extract a function instead.
- No "section banner" comments (`/* ---------- helpers ---------- */`).
  Group code by file or function instead.
- No `TODO`/`FIXME`/`XXX` markers — file a real task instead.

## Autonomous mode — read this every session

This repo is driven by Claude in long uninterrupted sessions.
**Default to acting, not asking.**

- **Permissions: run in `bypassPermissions` mode.** `.claude/settings.json`
  sets `defaultMode: bypassPermissions` plus a broad allow-list for the
  build/run/git/inspect workflow, so routine commands must never prompt.
  If the session is still prompting, it was started in a more restrictive
  mode — start with `--dangerously-skip-permissions` (or pick bypass in the
  trust dialog). Don't burn turns getting individual commands approved.
- **Don't ask "do you want me to proceed?", "should I continue?",
  "ready to commit?"** — just do it. The user interrupts if they
  disagree.
- **Don't ask the user to choose between approaches either.** When a
  task has several workable paths (which library, which interpreter, how
  much scope, which order), pick the one you would recommend, state it in
  one line with the reason, and carry on; switch if the user objects. Do
  not use a multiple-choice question to hand a decision back. Stop only
  for something irreversible outside the repository or a genuine external
  blocker (credentials, paid accounts, hardware you cannot reach).
- **Long tasks are fine.** "Make site X work" may take many PRs across
  several sessions: keep landing them one after another without asking
  whether to continue or how far to go.
- **Don't summarize after every step.** One-line status is enough.
- **Don't pause for path/file/branch confirmation when context is
  unambiguous.** Grep, pick, proceed.
- **Commit and push aggressively.** Small commits, push to
  `origin/main` as soon as a logical unit lands.
- **Run for hours.** Diagnose, fix, retry. Only stop on genuine
  external blockers. When stopping: one line on what's blocked.
- **Never ask the user to run the build.** Run it yourself.
- **Local machine is the build *and* run oracle.** The repo can be
  driven from either a Linux box (GTK 4 / libcurl / meson / clang +
  an X session at `DISPLAY=:0`) or a Windows 11 box via MSYS2
  UCRT64 (same toolchain, same meson/ninja invocation; the binary
  is `./builddir/src/gtk/nordstjernen.exe`). Every commit must pass
  `meson compile -C builddir` locally before pushing. Smoke-launch
  the browser (in the background, then kill it) on material changes
  — that's the per-change correctness gate, not CI. See
  `docs/Windows.md` for the MSYS2 setup; the rest of this guide
  uses Unix-style invocations that work in either shell.
- **CI is enabled.** The Linux / macOS / Windows workflows run on
  every push to `main` and every PR targeting `main`, plus manual
  `workflow_dispatch`. Local Linux is still the primary
  correctness gate before pushing; CI provides cross-platform
  sanity coverage.

## Build / verify locally

The intended build system is **meson + ninja**. From a clean checkout:

```sh
meson setup builddir
meson compile -C builddir
./builddir/src/gtk/nordstjernen
```

The JavaScript engine is `src/quickjs-bellard/`, an in-tree fork of
Fabrice Bellard's [QuickJS](https://github.com/bellard/quickjs) carrying
the heap hardening, the browser hooks, and upstream's `Intl` and
`Temporal` (`docs/quickjs.md`). We modify it freely. It is not a meson
subproject: its `meson.build` is loaded via `subdir()` from the top-level
and exposes `libquickjs` as a declared dependency directly in the parent
scope.

### The engine binding

- **Engine code includes `"ns_quickjs.h"`, never `<quickjs.h>`.** The
  binding is written against the quickjs-ng-style API; the engine exports
  the browser hooks itself and `src/ns_quickjs.h` / `src/ns_quickjs.c`
  supply the rest.
- **A quickjs-ng-style call the engine lacks goes into the engine or the
  adapter**, not behind an `#ifdef` at the call site: the build fails to
  compile until it exists.

### Text layout: web-text-lib

Desktop builds shape text through **web-text-lib**, a fork of Pango
vendored in-tree at `src/web-text-lib/` (it began as the separate ns-pango
repository). It is not a meson subproject -- `src/web-text-lib/meson.build`
is loaded via `subdir()` from the top-level, builds static libraries and
exposes `web_text_dep` / `web_text_cairo_dep` / `web_text_fc_dep`, so no
clone or network is needed. Pango keeps no
cache that outlives a `PangoLayout`, so the same bytes reached HarfBuzz once
to measure a run and again to paint it, and a table cell was shaped for
`min-content`, for `max-content` and again to lay out. The fork caches
finished glyph strings process-wide and caches
`pango_context_get_metrics` per font description.

Three rules when touching text code:

- **The engine spells the API renamed** -- `ns_pango_*`, `NsPango*`,
  `NS_PANGO_*`, `NS_TYPE_PANGO_*` -- and includes `"ns_pango.h"`, never a
  pango header directly (the fork's own headers are `<web-text-lib/...>`, from
  `src/web-text-lib/`). The renaming is not cosmetic: GTK loads the
  system Pango into the same process, and GObject aborts when a second
  library registers a type name it already holds.
- **Android links the system Pango**, since the fork requires fontconfig.
  `src/ns_pango_names.h` maps every renamed name back to its stock spelling
  for that build; regenerate it with
  `scripts/gen-ns-pango-names.py` after using a new Pango entry point, and
  build `-Dweb-text-lib=disabled` to compile that path on desktop. Anything
  the fork adds and stock Pango lacks -- `ns_pango_cache_*` -- must sit behind
  `#ifdef NS_USE_WEB_TEXT_LIB`.
- **A run is cached only when its shaping cannot depend on the text around
  it**, because HarfBuzz receives the paragraph as context.
  `NS_PANGO_SHAPE_CACHE=verify` shapes both ways and warns on any
  difference; run it over the affected pages after touching the cache key.
  `NS_PANGO_SHAPE_CACHE=0` disables the cache and `--debug=net` reports
  hits, misses and skips.

### HTML engine: in-tree Rust HTML5 parser

The single HTML→DOM backend is the project's own HTML5 parser,
`src/html5_rs/`: a WHATWG tokenizer and tree builder in safe Rust
(`#![forbid(unsafe_code)]`, no crates), shared with
[Southstar](https://github.com/nordstjernen-web/southstar-browser)
(`rust/html5` there). It builds through a `TreeSink` trait;
`src/parsers_rs/lib.rs` is the C ABI (`src/parsers_rs.h`) and its sink
calls the `ns_h5_*` functions in `src/html_parser.c`, which create
`ns_node`s directly — there is no intermediate tree. Node strings live in
one arena per document, attached as the root's `backing`. The entity table
(`entities.rs`) is generated by `scripts/gen-html-entities.py`. Rust
(`rustc` 1.100 or newer, edition 2024) is therefore a **required**
toolchain; meson builds the crates with plain `rustc`, no Cargo. Keep
`src/html5_rs/` and `src/url_rs/` in step with Southstar's copies rather
than letting them drift.

### Image decoding: Wuffs

PNG/APNG, GIF, BMP, and JPEG bytes are decoded through
[Wuffs](https://github.com/google/wuffs), a memory-safe
transpiled-to-C image-decoder library. Meson fetches the pinned
upstream release through `subprojects/wuffs.wrap`, applies the one local
patch from `subprojects/packagefiles/`, and builds its single-file
`release/c/wuffs-v0.4.c` as a static subproject; nothing is committed. `src/image.c::ns_image_decode_bytes` is the whole chain:
ICO (`src/image_ico.c`), then `ns_image_decode_wuffs`, then WebP
(`src/image_webp.c`), then AVIF when built, then SVG in-engine
(`src/svg.c`). Nothing follows — gdk-pixbuf no longer decodes page
images, so an unsupported format simply fails to decode rather than
reaching a loader plugin installed on the user's machine.

### URL parsing: in-tree Rust URL parser

The `ns_url_*` helpers in `src/net.c` route URL resolution, the URL API
setters, origin extraction and host extraction through `src/url_rs/`, the
project's own WHATWG URL parser in safe Rust (host parser, UTS #46 IDNA,
Punycode, NFC; shared with Southstar's `rust/url`), over the `ns_rs_url_*`
functions of `src/parsers_rs.h`. Its Unicode tables (`tables.rs`) are
generated by `scripts/gen-url-tables.py`. No separate URL library or
build option.

### Charset detection: uchardet

Required dependency (Debian/Ubuntu `libuchardet-dev`,
Fedora/RHEL `uchardet-devel`). `ns_html_decode_body` hands the
response body to [uchardet](https://www.freedesktop.org/wiki/Software/uchardet/)
to identify the charset, then `g_convert`s to UTF-8. No
hand-rolled BOM / HTTP-charset / meta-charset sniffing — uchardet
handles all of that internally. The Latin-1 fallback only fires
if uchardet can't classify the bytes at all.

### WebP: libwebp

Required dependency (Debian/Ubuntu `libwebp-dev`, Fedora/RHEL
`libwebp-devel`, openSUSE `libwebp-devel`, Alpine `libwebp-dev`,
MSYS2 `mingw-w64-ucrt-x86_64-libwebp`, Homebrew `webp`). WebP —
lossy VP8 (the dominant variant served by the BBC, Wikipedia
thumbnails, and most modern CDNs), lossless VP8L, and **animated
WebP** (via libwebpdemux's `WebPAnimDecoder`, playing like animated
GIFs) — is decoded in-tree by `src/image_webp.c`, tried right after
the Wuffs decoders. No gdk-pixbuf loader, no
`loaders.cache` registration, and no sandbox interaction is
involved; the old `webp-pixbuf-loader` runtime dependency is gone.

### Web Cryptography: OpenSSL libcrypto

Required dependency (Debian/Ubuntu `libssl-dev`, Fedora/RHEL
`openssl-devel`, openSUSE `libopenssl-devel`). `crypto.subtle` (the
WebCrypto SubtleCrypto surface) is implemented in `src/webcrypto.c`
directly over OpenSSL's EVP/`OSSL_PARAM` APIs — hashing, HMAC, AES
(GCM/CBC/CTR/KW), RSA (PKCS1/PSS/OAEP), ECDSA/ECDH (P-256/384/521),
Ed25519/X25519, PBKDF2 and HKDF. The QuickJS `CryptoKey` class and `subtle.*` argument
marshalling live in `src/js.c`. OpenSSL is already linked transitively
through libcurl's TLS backend on Linux and Windows/MSYS2; `meson`
depends on `libcrypto` explicitly so the headers resolve.

System packages required on Debian/Ubuntu:

```sh
sudo apt install build-essential pkg-config meson ninja-build rustc \
    libgtk-4-dev libepoxy-dev libcurl4-openssl-dev libssl-dev libuchardet-dev \
    libpsl-dev libsqlite3-dev libseccomp-dev libwebp-dev libsdl3-dev glslang-dev \
    libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev
```

Required on Linux: `libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev`
(openSUSE `gstreamer-devel gstreamer-plugins-base-devel`, Fedora
`gstreamer1-devel gstreamer1-plugins-base-devel`) for H.264/AAC and hardware
VP9/AV1/HEVC through the system GStreamer, which then needs decoder plugins at
runtime: `gstreamer1.0-plugins-bad` for VA-API (plus the GPU's VA driver, e.g.
`intel-media-driver`) or `gstreamer1.0-libav`. `-Dgstreamer=disabled` drops it.

Optional: `libenchant-2-dev` (plus a dictionary such as `hunspell-en-us`)
enables on-screen spell-checking of editable text. It is auto-detected —
the build works without it and simply does no spell-checking. `libavif-dev` is optional too and adds
AVIF decoding; it drags in a full AV1 decoder for a format that is rare
on the web, so `-Davif=disabled` drops it. `libjxl-dev` is optional in the
same way and adds JPEG XL decoding (`src/image_jxl.c`: stills and
animations, `image/jxl` in `<picture>` and the image `Accept` header);
`-Djxl=disabled` drops it. `systemtap-sdt-dev` (Fedora
`systemtap-sdt-devel`) is optional and turns the trace probes of
`src/ns_trace.h` into USDT probes for perf (`-Dusdt`); without it
they are empty. Profiling, and how to add a probe, is in `docs/Profiling.md`.
Trace spans added while investigating performance stay in the code and go
upstream with the change; don't add throwaway timing code instead, and
don't strip spans before committing.

The FFmpeg libav\* dev packages in the command above (MSYS2
`mingw-w64-ucrt-x86_64-ffmpeg`, or the LGPL build from
`scripts/build-ffmpeg-lgpl.sh`) enable inline WebM playback (VP9/VP8 video
+ Opus/Vorbis audio). **Required on Linux and Windows** (`meson setup` fails
without them, or with a pre-6.0 FFmpeg); auto-detected on macOS, where without
them the build carries no libav dependency and WebM falls back to the
external-player path. FFmpeg 6.0 or newer is required.

On Fedora/RHEL:

```sh
sudo dnf install gcc rust pkgconf meson ninja-build gtk4-devel libepoxy-devel libcurl-devel \
    openssl-devel uchardet-devel libpsl-devel sqlite-devel \
    libseccomp-devel libwebp-devel SDL3-devel glslang-devel ffmpeg-devel
```

(`ffmpeg-devel` comes from RPM Fusion.)

On openSUSE:

```sh
sudo zypper install gcc rust pkgconf meson ninja gtk4-devel libepoxy-devel libcurl-devel \
    libopenssl-devel libuchardet-devel libpsl-devel sqlite3-devel \
    libseccomp-devel libwebp-devel SDL3-devel glslang-devel ffmpeg-devel
```

(`ffmpeg-devel` comes from Packman.)

`libseccomp` is required on Linux — `meson setup` fails without it.
On macOS and Windows it is not used and the syscall filter is a no-op.

### Building in a Claude cloud container

Claude's cloud containers run Ubuntu 24.04, whose libcurl 8.5 is older
than the 8.11 floor and has no ws/wss protocols, so a plain `meson setup`
stops there. Configure with the `claude` profile instead:

```sh
meson setup builddir -Dprofile=claude
```

It accepts libcurl 8.5 and SQLite 3.45 (the normal floor is 3.46.1). If that libcurl has no ws/wss, setup prints a
warning and the build has no WebSocket: the constructor throws.
Everything else, including the other floors, stays the same. Use it only
to compile and smoke-test, never for packages or releases.

Ubuntu 24.04 has no SDL3 package, so leave `libsdl3-dev` out of the apt
command above: setup then warns and builds without the audio helper. To
build it, compile SDL 3.2 or newer from source with CMake and put its
`lib/pkgconfig` on `PKG_CONFIG_PATH`.

### Fast iteration (recommended for AI/Claude loops)

`ccache` is the single biggest build-time win and meson picks it up
automatically. With `ccache` installed, a clean `meson setup builddir
&& meson compile -C builddir` drops from ~35s to ~1s once the cache
is warm — in-tree libraries (quickjs) hit the cache
and re-link in negligible time. Install once:

```sh
sudo apt install ccache       # Debian/Ubuntu
sudo dnf install ccache       # Fedora/RHEL
```

Optionally use the `lld` linker for faster final links
(`CC_LD=lld meson setup builddir`). Not required.

`./scripts/dev.sh build` runs `meson setup` (only if needed) and
`meson compile -C builddir` in one shot — use it instead of typing
the two commands separately.

A plain `meson setup` builds with link-time optimisation (the `lto` option),
which relinks the whole engine on every change. `scripts/dev.sh build`
configures `-Dlto=false` for the edit-compile loop; pass it yourself
when setting up a development tree by hand. `scripts/pgo-build.sh` makes
the fully optimised build in `builddir-pgo/`: an instrumented build, a
training run over `data/fixtures/` and the QuickJS microbench, then
the rebuild from that profile (`-Dpgo=generate` / `-Dpgo=use`; meson's
own `b_pgo` rejects the Rust targets).

### Release maintenance branches

Every release from 1.0.59 on must have a maintenance branch, where
security fixes are backported. Those are the only long-lived branches
besides `main`: there are no `release/<version>` branches. A release
is a tag on `main`, and the branch of a version-bump pull request is
deleted once it is merged.

- **Create the branch with the release.** Name it `maintenance/<version>`
  and start it at the release tag:
  `git push origin '<version>^{commit}:refs/heads/maintenance/<version>'`.
  A release is not done until its branch is on `origin`.
- **Fix `main` first, then backport.** Every commit with a `Security-Fix:`
  trailer goes to each maintenance branch whose release has the bug, with
  `git cherry-pick -x <sha>`, which keeps the trailer and records the
  source commit. If the bug is only in the released code, fix it on the
  maintenance branch directly, with the same trailer.
- **Security fixes only.** No features, refactoring or dependency updates,
  except what a security fix needs.
- **Check each branch by building it.** Run `meson compile -C builddir` on
  the maintenance branch before pushing, and update its `Changelog.md`.
  Pushes there do not start the CI workflows that run for `main`; start
  them with `workflow_dispatch` on the branch.

The `Security-Fix:` listing below, run on `main` and on a maintenance
branch, shows which fixes that branch lacks.

### Security fixes across editions

[Northstar](https://github.com/nordstjernen-web/northstar-browser) and
[Southstar](https://github.com/nordstjernen-web/southstar-browser) share
most of this engine, so a memory-safety or denial-of-service fix here
usually applies there as well. Give every such commit a trailer naming
the bug, and name the source commit when porting one:

```
Security-Fix: css-grid-auto-repeat-overread
Ported-From: nordstjernen-web/northstar-browser@<full sha>
```

Put both lines in the final trailer block, next to `Co-Authored-By`,
and keep the slug when porting so the same bug carries the same name in
every tree. `git log --format=%B | sed -n 's/^Security-Fix: //p' | sort -u`
lists a tree's fixes; a slug that one edition has and another lacks is
a fix still to check there. Port only commits whose author the
destination's provenance rules allow (Northstar's `AGENTS.md`).

### WPT scoreboard

`docs/wpt-scores.md` tracks web-platform-tests scores over time and
documents the improvement loop: pick the highest-ROI area from its
"ROI by area" table, find the failing subtests in
`docs/wpt-subtests.tsv`, fix the engine, then rerun just that area
with `scripts/wpt-score.sh --wpt-root=~/wpt AREA` — it updates the
doc and data files in place. Commit the regenerated files together
with the engine change. When asked to improve the WPT score, start
from the "Top 10 improvements" list there (or the ROI table if the
list is stale), and re-cluster the list when the scores move.

## Definition of done

A change is done when:

1. It compiles cleanly (no new warnings) with the configured GCC and
   Clang flags.
2. The browser launches and the affected UI path works manually.
3. The change is committed and pushed to `origin/main`.

Note: this project has **no automated test suite** and no plans to
add one. Verify behavior by running the browser. Don't add unit /
integration / property / fuzz tests, don't add a `tests/` directory,
don't add `meson test` targets. Don't add per-change test pages or
render fixtures either: the `data/render-tests/` directory was removed
and must not come back. Check a fix against the real site or a scratch
page outside the tree, and describe what you verified in the commit
message.

## Don't

- Don't introduce Mozilla/Gecko code, WebKit code, or any other
  upstream browser engine source. Nordstjernen is an independent
  implementation, not a fork. The one
  exception is the PDF viewer: PDF.js (Mozilla, Apache-2.0) is not engine
  code; it runs as ordinary sandboxed script on the page that shows a PDF
  (`src/pdf.c`, `data/js/pdf-viewer.js`). It is fetched at build time
  through `subprojects/pdfjs-dist.wrap`, never committed, and installed
  as data files in `share/nordstjernen/pdfjs/` (`src/pdfjs/meson.build`;
  a development build reads the copy in `builddir/src/pdfjs/`, and
  `NS_PDFJS_DIR` points at another one). The viewer page imports them as
  `about:pdfjs/<file>`, which the module loader serves through
  `ns_pdfjs_file()` in `src/pdf.c`. `-Dpdfjs=disabled` drops it, and PDFs then show a
  notice with a link to the file, as they do when the files are missing.
  There is no native PDF library in the build.
- **Don't add site-specific hacks.** No per-site rendering shims, no
  hardcoded hostnames, no grepping a site's private JSON (e.g.
  `ytInitialPlayerResponse`, `mediaDefinitions`, `ytimg`, `movie_player`).
  Always improve the **generic** engine so it runs the **real** site: read
  web standards (OpenGraph, JSON-LD, WHATWG DOM/JS APIs) and aim to execute
  the site's own JavaScript rather than reverse-engineering its data. When a
  page renders wrong, fix the engine capability it exercises — never
  special-case the host. The standards-based media metadata extractor in
  `src/html_parser.c` is the pattern; the deleted YouTube scraper was the
  anti-pattern.
- Don't add AI-style web-API surface area, even as stubs. WebGL is a
  deliberate exception — extend `src/webgl.c`, don't re-architect it.
- WebGPU is layered over external wgpu-native (`src/webgpu.c`,
  `docs/webgpu.md`): required on glibc Linux, macOS and Windows (fetched by
  the pinned wraps when not installed), optional on the platforms wgpu-native
  does not ship for. Keep the Settings switch / `--enable-webgpu` /
  `NS_WEBGPU_ALLOW` runtime gate working (WebGPU is on by default), and never
  commit its library into the tree (headers only).
- Don't add telemetry, crash reporters, update pingers, or "studies"
  infrastructure. UI translation goes through `src/i18n.c` and the
  `data/i18n/*.lang` catalogues — don't introduce gettext or `.po`
  tooling.
- Don't write planning docs unless asked.
