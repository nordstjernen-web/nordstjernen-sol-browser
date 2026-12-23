# Threat model

`docs/security-model.md` is the full description of the defences and the
known gaps, and `SECURITY.md` says what counts as a security bug. This file
is the short version for a scan.

## What this project does and where untrusted input enters

Nordstjernen Sol is a web browser with its own engine, written in C with
some Rust. Everything a page or a server can send is hostile: HTML, CSS,
JavaScript, WebAssembly, images, SVG, fonts, audio, video, PDF files, and
the HTTP, WebSocket and EventSource traffic that carries them.

Each tab runs in a `nordstjernen-renderer` process, sandboxed on Linux with
Landlock and seccomp. The GTK shell (`src/gtk/`) is the more trusted
process: it owns the profile, spawns the renderers and talks to them over
the protocol in `docs/engine-protocol.md`. Treat every message from a
renderer to the shell as coming from an attacker.

## Components that matter most / least

Most:
- the JavaScript engine fork, `src/quickjs-bellard/`, and its browser
  binding, `src/js*.c`;
- DOM, style and layout lifetimes: `src/dom.c`, `src/css*.c`,
  `src/layout.c`, `src/render.c`, `src/svg.c`. Page script that runs in the
  middle of an engine operation and frees what it is using is a recurring
  bug pattern here;
- the shell's handling of renderer messages: `src/gtk/procview.c`,
  `src/gtk/procwindow.c`, `src/ipc_http.c`, `src/gpu_wire.c`;
- media and image code of our own: `src/mp4.c`, `src/video*.c`,
  `src/image_ico.c`, `src/audio/`;
- the network policy: `src/net.c`, `src/cookies.c`, `src/csp.c`,
  `src/cache.c`;
- the sandbox: `src/security.c`;
- `src/web-text-lib/`, our fork of Pango, and the `unsafe` boundary of the
  Rust parsers in `src/parsers_rs/`.

In scope, less important: `src/webgl.c`, `src/webgpu.c`, extensions
(`src/ext*.c`), and the local automation servers `src/gtk/webdriver.c` and
`src/gtk/remotectl.c`, which listen on loopback only when enabled.

Out of scope:
- third-party libraries used unmodified: everything fetched into
  `subprojects/` by a wrap, `subprojects/plmpeg/`, `src/audio/minimp3.h`,
  and the system libraries (GTK, GLib, curl, FFmpeg, GStreamer, OpenSSL,
  SQLite and others). Our misuse of one of them is in scope;
- the engine's host tools and tests: `qjs.c`, `qjsc.c`, `quickjs-libc.c`,
  `run-test262.c`, `tests/` and `test262/` in `src/quickjs-bellard/`;
- `scripts/`, `packaging/`, `data/fixtures/`;
- the entries under "Known gaps" in `docs/security-model.md`;
- Spectre-class side channels, attacks that need local code execution as the
  user, and anything that needs a debugging switch such as
  `NS_NO_SANDBOX=1` to be a problem.

## How to exercise it

The image holds two builds:
- `builddir/`: the ordinary build with debug info;
- `builddir-asan/`: the same with AddressSanitizer. The JavaScript heap cage
  is off in this build, so check a JavaScript heap finding in `builddir/`
  as well.

Both run without a display:

    ./builddir/src/gtk/nordstjernen --headless --dump=text file:///src/data/fixtures/basics.html

`--dump=layout`, `--dump=dom` and `--dump=png:FILE` give other outputs,
`--settle-ms=N` lets scripts run longer, and `--act='click 10,20; wait 500'`
drives input (see `docs/HTML-compatibility.md`). `NS_ALLOW_ROOT=1` is set in
the image because the browser refuses to run as root. The Linux sandbox is
on by default; if it gets in the way of the sanitizer or a debugger,
`NS_NO_SANDBOX=1` turns it off. For same-origin and network-policy tests,
serve pages with `python3 -m http.server` on 127.0.0.1.

`bash scripts/dev.sh smoke` renders the fixtures and compares them with their
baselines. In `builddir-asan/` the WebAssembly fixture reports a native stack
overflow error, because the sanitizer's frames are larger; that is not a
finding. There is no other test suite. WebRTC needs libdatachannel, which
is not in the image, so `src/webrtc*.c` can only be read here.

## How you rate severity

- **Critical:** memory corruption or code execution in the shell process
  caused by web content or by a renderer's messages, or a sandbox escape.
- **High:** memory corruption in a renderer or the audio helper caused by
  web content (use-after-free, out-of-bounds write, type confusion, or an
  out-of-bounds read whose result the page can see); a bypass of the
  same-origin policy; reading another site's cookies or storage.
- **Medium:** a bypass of CSP, CORS, iframe sandboxing, HSTS, mixed-content
  blocking or cookie and cache partitioning; address-bar spoofing; an
  out-of-bounds read that only crashes the renderer.
- **Low:** a page that crashes, hangs or exhausts its own renderer without
  memory corruption: null dereferences, assertion failures, Rust panics,
  deep recursion and very large allocations.

A finding needs a page, a server response or a renderer message that
triggers it. A bug that no caller can reach is not a vulnerability.
