# Benchmarking Nordstjernen on Speedometer 3.1

The official [Speedometer 3.1](https://browserbench.org/Speedometer3.1/)
harness loads every workload inside an `<iframe>` and drives it through
`frame.contentDocument` / `frame.contentWindow` after `frame.onload`.
Nordstjernen now supports this: setting an iframe's `src`/`srcdoc`
fetches and parses the document, splices it under the iframe node so it
styles, lays out, and runs its own scripts, marks the iframe
`data-nd-frame-loaded` so the UA stylesheet renders it, and dispatches
`load`. `HTMLIFrameElement` exposes `contentDocument` (documentElement /
body / head / getElementById / querySelector / querySelectorAll /
defaultView) and a scoped `contentWindow` facade with frame-local
`location` and `history`. Individual official suite runs produce scores.

Multi-suite aggregate runs now drive to a geomean score as well — the
runner reloads its one test iframe per suite/iteration and the engine
keeps up. (Earlier these appeared to hang; that was the per-reload
document-index and orphan/pinned-wrapper growth turning each reload
O(n^2), since fixed, plus the headless settle running ~2x the
`--settle-ms` budget, so a too-short timeout killed the run before it
finished.) Example aggregate over the eleven light TodoMVC frameworks
(ES5, ES6-Webpack, WebComponents, React, React-Redux, Backbone, Vue,
jQuery, Preact, Svelte, Lit), `iterationCount=1`:

```sh
./builddir/src/gtk/nordstjernen \
  'http://localhost:8124/index.html?suite=TodoMVC-JavaScript-ES5,TodoMVC-JavaScript-ES6-Webpack,TodoMVC-WebComponents,TodoMVC-React,TodoMVC-React-Redux,TodoMVC-Backbone,TodoMVC-Vue,TodoMVC-jQuery,TodoMVC-Preact,TodoMVC-Svelte,TodoMVC-Lit&startAutomatically=true&iterationCount=1'
```

`window` is still the one shared global, so cross-suite state (framework
globals, window listeners) can still leak between suites in a single
aggregate run; treat the aggregate as indicative, and prefer per-suite or
fresh-process runs when comparing the engine over time.

```sh
# Serve the harness and run it headless to a score:
git clone --depth 1 --branch release/3.1 \
    https://github.com/WebKit/Speedometer.git /tmp/spdm
( cd /tmp/spdm && python3 -m http.server 8124 & )
./builddir/src/gtk/nordstjernen --headless --dump=text --settle-ms=60000 \
    'http://localhost:8124/index.html?suite=TodoMVC-JavaScript-ES5&startAutomatically=true&iterationCount=1'
```

For per-suite engine tracking we still also drive each Speedometer 3.1
*workload* directly via `scripts/speedometer-bench.sh`, which fetches
Speedometer's `release/3.1` sources at runtime, generates a page driver
from them, replays Speedometer's own per-suite interaction steps against
the top-level document, and times each suite. Nothing third-party is
vendored into this repository.

## Running

```sh
scripts/dev.sh build
scripts/speedometer-bench.sh            # every loadable TodoMVC suite
scripts/speedometer-bench.sh complex    # only paths containing "complex"
```

Each suite is run `NS_ITERS` times (default 3) and the median total is
reported. Per phase the driver records `sync` time (the interaction loop) plus
`async` time (a forced layout flush on the next frame), matching the real
runner's `measurementMethod = "raf"` measurement. `domNodes` is the live
element count at the end of the run.

Other environment overrides: `NS_SETTLE` (headless settle budget in ms,
default 8000), `NS_BIN` (browser binary), `NS_PORT` (local HTTP port,
default 8123), and `NS_SPEEDOMETER_DIR` (scratch checkout of the
Speedometer sources). `scripts/speedometer4-bench.sh` is the equivalent
driver for the Speedometer `main` (4.0-alpha) workloads.

## What runs

Suites that drive end to end and produce a score in the **official iframe
harness** (run individually, `?suite=<name>&startAutomatically=true`):

- All seven light-DOM TodoMVC frameworks and their `-Complex-DOM` variants:
  vanilla JS (ES5, ES6-Webpack), React, Angular, Vue, Preact, Svelte.
- **React-Redux** and **WebComponents** — after the window-event-handler and
  custom-element fixes (`src/js.c`); WebComponents builds its list with `new
  TodoItem()` into shadow roots, which now yields real element instances.
- The non-TodoMVC **Charts-chartjs**, **Charts-observable-plot**,
  **Editor-CodeMirror**, **Editor-TipTap**, and **NewsSite-Nuxt** suites.
- **Lit** - after custom-element construction stopped reusing the upgrading
  element for ordinary `EventTarget` subclasses created inside custom element
  constructors.
- **jQuery** and **Backbone** — after giving iframe scripts their own scoped
  `document` (`src/js.c`), running an iframe's classic scripts in one shared
  scope (so Backbone's cross-file `var app` is shared), and serializing
  `<script>` innerHTML unescaped (`src/dom.c`) so Handlebars/Underscore
  templates compile to real markup.

Each iframe's classic `<script>`s run concatenated inside one
`(function(document){...})` wrapper, with `document` bound to a facade scoped
to the iframe's subtree (a per-call current-document swap); module scripts
keep their own scope. `window` is still the shared global.

## Snapshot (release build, Windows 11, 2026-11-28)

Official Speedometer 3.1 harness, each of the 20 default suites in a fresh
headless process with `iterationCount=1`: all 20 score, geomean **3.0**.
The slowest are NewsSite-Next (0.74), NewsSite-Nuxt (0.81), Perf-Dashboard
(1.27), Editor-TipTap (1.57) and TodoMVC-jQuery (1.87).

JetStream (WebKit `main`), one test per fresh process: 72 of 83 tests
score. (The first count here was 64: the checkout had CRLF line endings,
which fails the start-up workloads' own source check. Clone JetStream with
`core.autocrlf=false` on Windows.) The whole-suite page does not get past
preloading (it stops at resource 508 of 677). The scores are those of an
interpreter: richards 39, splay 44, Babylon 87, raytrace 17,
typescript-octane 3.8.

Page loads, headless, private mode: google.com paints in 0.3 to 0.4 s;
youtube.com in 2.1 to 2.9 s, of which 1.5 to 2.2 s is script.

A gdb sampling profile of the news-site and editor suites pointed at four
costs, fixed in this pass:

- **`elementFromPoint` shaped every inline box.** The form-control hit
  walk built a text layout for each inline box with any attribute, then
  asked it for the point. It now builds one only for a box that holds a
  form control.
- **`for-in` and `Object.keys` walked the realm list.** Hiding the engine's
  own globals from enumeration looked the object up among all realms on
  every call; a non-global object is now rejected by its class first.
- **A full collection every 250 ms.** Retiring a frame's realm and sweeping
  orphaned nodes each force a collection. The wait before the next forced
  one is now 20 times what the last one took, 250 ms at least.
- **The Windows heap.** A quarter or more of the samples were inside
  `RtlAllocateHeap` and `RtlFreeHeap`, reached through `g_malloc`. The
  renderer now carries a manifest that selects the segment heap.

Serial runs, median of three, score (higher is faster):

| Suite                       | before | fixes | + segment heap |
|-----------------------------|-------:|------:|---------------:|
| NewsSite-Next               |  0.752 | 0.815 |          0.845 |
| NewsSite-Nuxt               |  0.782 | 0.866 |          0.912 |
| Editor-TipTap               |  1.751 | 1.871 |          1.889 |
| TodoMVC-Angular-Complex-DOM |  4.890 | 5.247 |          5.513 |
| TodoMVC-jQuery              |  1.875 | 1.889 |          1.948 |
| Perf-Dashboard              |  1.501 | 1.373 |          1.531 |
| geomean                     |  1.556 | 1.619 |          1.698 |

JetStream and the two page loads did not move outside run-to-run noise.

A second pass the same day looked at runs of several iterations, which is
what the official harness does, and at where a single iteration spends its
time:

- **The first iteration is the slow one.** Editor-TipTap scores 1.9 with
  `iterationCount=1` and 12.6 with six: its first iteration lays out about
  800 KB of French prose twice, 160 to 170 ms each, and every later layout
  of the same text takes 4 to 7 ms from the shaping and measurement caches.
  A page of 180,000 unique words lays out cold in 410 ms, about 2.3 µs a
  word, so this is shaping throughput and not a stall.
- **A style not seen before costs about a millisecond.** On a cold font
  map each new font size or weight adds 1.1 to 1.3 ms to the first layout
  and each new family about 3.2 ms.
- **Retiring a frame's realm walked every wrapper.** With 40 iterations a
  profile put 12% of the time in `ns_js_retire_realms`, most of it asking
  each detached node wrapper which realm its prototype's constructor
  belongs to. The walk now remembers the answer per prototype, so the
  property lookup runs once per prototype instead of once per wrapper.
  Six-iteration runs of four suites: geomean 4.125 to 4.200.
- **Start-up.** A headless run of a one-paragraph page takes about 380 ms
  of wall time, of which the page itself is 36 ms and `--version` alone is
  125 ms. The rest is process and library start-up and was not broken down.

What remains, largest first:

- **Layout is rebuilt whole on every flush.** NewsSite-Next forces 163
  layouts of about 8 ms each on a 1,000-node page where 13 nodes were
  restyled; that is most of the suite's time. Reusing the box tree for
  subtrees whose style and content did not change is the largest lever.
- **Allocation churn in layout.** Each of those layouts allocates and frees
  the whole box tree, its attribute lists and font descriptions.
- **Script speed.** JetStream and youtube.com are bound by the interpreter.
- **JetStream coverage.** 11 tests fail, and the whole-suite preload
  stalls. Nine are limits of the WebAssembly runtime:
  Dart-flute-complex-wasm, Dart-flute-todomvc-wasm, j2cl-box2d-wasm and
  Kotlin-compose-wasm need WasmGC; sqlite3-wasm puts a function of a second
  instance into the first one's table, which `Table.set` refuses;
  dotnet-interp-wasm and dotnet-aot-wasm stop at "unknown value type" when
  the module loads; transformersjs-bert-wasm and transformersjs-whisper-wasm
  stop at "failed to link import memory". The other two, cdjs and mandreel,
  run one task for longer than the 60 s script budget
  (`js_eval_budget_ms`), and ML passes close to it.

## Profiling

Layout-heavy suites spend most of their time in the cascade. An unchanged
element reuses the computed style of the previous pass (`cascade_walk` in
`src/css.c`); set `NS_NO_INCR_RESTYLE=1` to force a full cascade when
checking whether a difference comes from that reuse.

To reproduce the profile:

```sh
meson setup builddir-prof --buildtype=debugoptimized -Dlto=false
meson compile -C builddir-prof
# in one shell, start a long-settle run of a complex-DOM suite, then:
scripts/sample-profile.sh <pid> 150
```
