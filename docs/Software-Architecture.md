# Software architecture

How Nordstjernen is built, from the process model down to each engine
subsystem, and how those choices compare with Firefox (Gecko), Chrome
(Blink), and Ladybird (LibWeb).

Snapshot: **1.0.51-dev**, 2026-11-22. This is a living map of the codebase;
the source is the source of truth. File references name the file and the
function; grep for the function to find it. The direction the
structure is being moved in, and who it is for, is in
[Direction.md](Direction.md); the shell/renderer contract is in
[engine-protocol.md](engine-protocol.md).

[![Software architecture diagram](software-architecture-diagram.png)](software-architecture-diagram.png)

The diagram is layered top to bottom: the engine-free browser shell, the
boundary between the shell and the renderer (the engine
protocol, the shared-memory framebuffer and process supervision, with the
persistent profile and the media helpers at its sides), the renderer's
subsystems from the protocol server down to the sandbox, and finally the
in-tree and system libraries, one box each. Numbered badges trace a page
load through the engine. Regenerate it with
`scripts/arch-diagram/build_diagram.py` (Pillow only; it reads line counts
and the version from the tree).

---

## 1. What Nordstjernen is

Nordstjernen is a web browser **written in C**, using GTK 4
for its desktop shell and libcurl for networking. It is an **independent
engine**: there is no Gecko, WebKit, or Blink lineage, no forked layout
or CSS code, nothing imported from another browser. The JavaScript engine
(an in-tree fork of Bellard's QuickJS), the image decoders (Wuffs,
libwebp), and the WebAssembly runtime (WAMR) are proven third-party
code; the HTML and URL parsers (safe Rust, `src/html5_rs/` and
`src/url_rs/`), the DOM, the CSS
cascade and selector engine, layout, paint, the media pipeline, and all
of the Web-platform bindings are original code.

The whole engine is roughly **290,000 lines of C** (`src/*.c`; the
QuickJS and web-text-lib forks and the GTK shell are not counted), small
enough for a single person to read and audit end to end. That constraint drives most of the
architecture below.

### Guiding constraints

- **Minimal, compact, auditable.** One human should be able to read the
  source. This rules out a code-generated binding layer, a GPU
  compositor, and a multi-megabyte dependency tree.
- **Secure by construction.** Each tab's engine runs in its own
  sandboxed OS process (seccomp + Landlock on Linux). There is **no
  JIT** anywhere — neither for JavaScript (QuickJS is a bytecode
  interpreter) nor for WebAssembly (WAMR runs its fast interpreter),
  so the browser's own code never generates executable code at runtime.
  With WebGL and WebGPU switched off the renderer's seccomp filter refuses
  executable mappings outright; with either on it has to allow them,
  because GPU drivers compile shaders to machine code
  ([security-model.md](security-model.md)).
- **Standards-first, not browser-mimicking.** Behaviour is measured
  against the WHATWG/W3C/TC39 spec text section by section (see
  [HTML-compatibility.md](HTML-compatibility.md),
  [CSS-compatibility.md](CSS-compatibility.md)), not against another
  browser's quirks.
- **No telemetry.** The browser does not phone home. Safe browsing checks
  pages on-device against a local blocklist and Google Safe Browsing's
  hash-prefix lists; only a 4-byte prefix of a matching address is ever sent.
- **Reuse proven libraries, write the browser.** Hard, well-solved
  problems (a conformant JS interpreter, memory-safe image decoding,
  charset detection, HTTP and TLS) are delegated to existing libraries;
  the browser-specific parts are written in-house.

---

## 2. Process model

A running Nordstjernen desktop session is a small tree of processes,
not one monolith. From the top:

```
nordstjernen (GTK shell — thin, engine-free UI)
├── nordstjernen-renderer   (tab 1 — sandboxed engine)
├── nordstjernen-audio      (tab 1 — lazy, spawned by the shell)
├── nordstjernen-renderer   (tab 2 — sandboxed engine)
└── …
```

The shell is the top of the tree, as the browser process is in Chrome
and Firefox: it restarts a crashed renderer per tab, and nothing
restarts the shell itself.

**After a crash.** Nothing restarts a crashed shell, and its tabs are not
reopened. Each running shell holds an exclusive lock on its own
`running-<id>` file in the configuration directory for as long as it runs
(`flock`, or a file opened without read or write sharing on Windows) and
deletes the file when it exits normally (`src/gtk/crashmark.c`). At
start-up, a `running-<id>` file whose lock can be taken was left by a shell
that crashed, was killed or lost its display: the new shell deletes it,
opens the start page (or the URL given on the command line) as usual and
shows a short note over the page that the browser crashed the last time it
ran. A page that takes the browser down therefore cannot do it again at
the next launch.

**GTK shell.** The shell (`src/gtk/appmain.c`, `src/gtk/procview.c`) is
deliberately thin and **engine-free**: with GTK 4.22 or newer it does not
even link the engine, only the small `libns-platform` library (settings,
i18n, sandbox, history, bookmarks, the profile databases). It owns windows, tabs, the
address bar, and input, but it never parses HTML, runs CSS, or executes
JavaScript. Each tab (`NsProcView`) blits a shared-memory framebuffer
and forwards input to its renderer.

**Per-tab renderer.** The engine — HTML parse, CSS cascade, layout,
Cairo/Pango paint, the QuickJS runtime, networking — runs inside one
sandboxed `nordstjernen-renderer` process **per tab**
(`src/renderer_http.c`, spawned by the per-view worker thread in
`src/gtk/procview.c`). A renderer crash is contained to its tab and
transparently restarted, up to `NS_PROC_MAX_RESTARTS` (3) times. A tab
also changes renderer when it navigates to another **site** (scheme plus
registrable domain), keeping the one it left for two minutes so Back
resumes it from its back/forward cache, so top-level pages of different
sites never share a process. Iframes still run in their parent's
renderer, and renderers are not yet confined to their site's data (see
"Site-locked renderers" and "Known gaps" in
[security-model.md](security-model.md)).

**Audio helper.** Video is decoded inside the sandboxed renderer; sound
is decoded and played by a `nordstjernen-audio` helper process the shell
spawns per tab — see [§12](#12-media-audio-and-video).

**Single-tab mode.** `--single-process` (or `NS_SINGLE_PROCESS=1`)
limits the browser to one tab, served by one ordinary sandboxed renderer
process; the shell does not run the engine in any mode. **Headless** modes
(`--headless`/`--dump`/`--eval`/`--inspect`/`--wpt`/`--act`) are a
separate path again: the shell hands the command line to
`nordstjernen-renderer --headless-host …` and waits for it, and the
renderer executable runs the engine with no shell and no IPC at all
(`ns_headless_main`, `src/headless_main.c`). See
[single-process-mode.md](single-process-mode.md).

---

## 3. IPC: an HTTP/JSON control channel + a shared-memory framebuffer

The shell↔renderer boundary is one of Nordstjernen's more distinctive
choices. Rather than a bespoke binary protocol, every control message is
a **plain HTTP/1.1 POST with a small JSON body**, and only the rendered
pixels travel through shared memory (see [Rendering.md](Rendering.md)).

- **Transport.** An `AF_UNIX` `socketpair` on POSIX (the child end is
  `dup2`'d to fd 3, `src/rproc_http.c`, which the renderer reads and
  writes, `src/renderer_http.c`), inherited stdio pipes on Windows, or a `stdio` mode for JVM/Android embedders. Framing is
  minimal HTTP/1.1 in `src/ipc_http.c` (`http_write_request`,
  `http_read_head`), the only implementation of it.
- **Messages are POST paths**, all dispatched in `ns_renderer_session_handle`
  (`src/renderer_serve.c`): `/open`, `/render`, `/tick`, `/link`,
  `/click`, `/key`, `/hover`, `/scroll`, `/select`, `/find`, `/viewport`,
  `/eval`, `/console`, `/media`, `/print`, `/export`, `/quit`, and others. The client-side
  wrappers live in `src/rproc_http.c`.
- **Frames are shared memory.** The shell backs the framebuffer with an
  anonymous `memfd_create` (Linux) or an immediately-unlinked `shm_open`
  segment (other Unix), passes the descriptor to the renderer over
  `SCM_RIGHTS` (`http_send_fd`, `src/ipc_http.c`), and the renderer
  wraps it directly as a Cairo ARGB32 surface. Windows creates an
  unnamed inheritable file mapping and passes the handle. A full-frame
  `/render` reply carries only geometry in `X-*` headers (`X-W`, `X-H`,
  `X-Stride`, `X-Anim`, `X-PageW`, `X-PageH`, `X-ScrollY`) and an empty
  body; a tiled reply lists its layers and tiles in the body (see
  [Rendering.md](Rendering.md)).
- **Renderer→shell side-channels** ride the `/render` reply as extra
  headers drained from the engine's pending queues: `X-Nav` (a
  script-initiated navigation), `X-Audio` (media-helper commands),
  `X-WebGL` (WebGL activity), `X-Capability` (a capability request the
  page is suspended on; see §10), `X-Download` (a download offer),
  `X-Window-Action` (a script-requested window action), and others listed
  in [engine-protocol.md](engine-protocol.md).

The protocol is readable in a trace and trivial to extend, which is the
whole point: a browser's process boundary is normally the least
inspectable part of the system. It is versioned: the shell's first request
to a new renderer is `/hello`, and a renderer whose
`NS_ENGINE_PROTOCOL_VERSION` (`src/engine_protocol.h`) differs from the
shell's is refused at spawn. The endpoint-by-endpoint reference is
[engine-protocol.md](engine-protocol.md).

---

## 4. The rendering pipeline

Inside a renderer, a page moves through a fixed sequence. `src/engine.c`
orchestrates the synchronous form used by headless/export; `src/render.c`
is the reusable style→layout core that both `engine.c` and the live
browser share.

```
network bytes
  → charset decode        (src/html.c — uchardet, WHATWG label table)
  → HTML parse            (src/html_parser.c — Rust HTML5 tokeniser + tree builder)
  → DOM tree              (ns_node, src/dom.c)
  → CSS cascade + style   (src/css.c — ns_node* → ns_style*)
  → layout                (src/layout.c — the ns_box tree)
  → paint                 (src/paint.c — Cairo + Pango)
  → shared-memory framebuffer → shell blit
```

The same tree feeds paper. `ns_browser_print_pages`
(`src/libnordstjernen.c`, paginating through `src/print.c`) lays
the document out at the sheet size `@page` asks for, cuts it into sheets
at the breaks `break-before`/`break-after`/`break-inside` allow, renders
one cairo recording surface per sheet and restores the on-screen layout.
Across the process boundary the renderer's `/print` handler rasterises each
sheet to a PNG in the runtime directory and the shell loads them back
(`ns_rproc_http_print`), and `src/gtk/procview.c` hands the sheets
to `GtkPrintOperation` and the platform's own print dialog. See
[printing.md](printing.md).

**Charset decode.** `ns_html_decode_body_full` (`src/html.c`) applies
BOM sniffing, then the declared charset, then UTF-8 validation, then
**uchardet** detection, then a Windows-1252 fallback. Dangerous
encodings (UTF-7, HZ, ISO-2022-CN and the like) are rejected
(`charset_is_dangerous`).

**HTML parse.** `ns_html_parse` (`src/html_parser.c`) drives the
in-tree **Rust HTML5 parser** (`src/html5_rs/`, a WHATWG tokeniser and
tree constructor; scripting flag on) through the C ABI in
`src/parsers_rs/lib.rs`. Its tree sink calls the `ns_h5_*` functions in
`src/html_parser.c`, which create the native DOM directly — there is no
intermediate tree — preserving quirks mode, declarative shadow
DOM, and standards media-metadata extraction. Node strings live in one
arena per document, kept alive as backing store on the DOM root.

The parser also takes its input in pieces. In the Rust crate a
`Parser` is fed with `feed`, driven with `advance` and ended with
`finish`; the tokenizer suspends wherever a token could still change with
more input and resumes there, and the tree it builds is the same for every
way of cutting the input. With `pause_at_scripts` set, `advance` returns
at each `</script>` so the embedder can run the script, hand back what it
wrote with `write` (inserted at the insertion point and tokenized before
the rest of the document) and continue with `resume`. On the C side
`ns_html_stream_new` / `_feed` / `_finish` (`src/html.h`) build a document
from chunks without pausing for scripts. `NS_HTML_PARSE_CHUNK=N` in the
environment routes every document parse through the streaming path in
N-byte chunks, which is how that path is checked against real pages.

A navigation parses its document while the body downloads. The blocking
navigation fetch (`engine_request_blocking` in `src/engine.c`) asks the
network layer for the body in chunks and hands each to an `ns_html_load`
(`src/html.c`), which feeds an `ns_html_stream`. It streams `text/html`
responses that are UTF-8: it looks at the `Content-Type` header, a byte
order mark and the first 1024 bytes for a declared charset, as the decoder
does, and checks the bytes as they arrive, carrying a multi-byte sequence
that a chunk boundary splits; after a redirect it starts over with the new
response. A response that declares another charset, or turns out not to be
valid UTF-8, or comes from the cache or is rewritten into a viewer page, is
parsed the old way from the complete body, which is kept in any case; the
load sites take the streamed tree with
`ns_html_take_loaded_document` only when it covers exactly the bytes of the
final response. Scripts still run after the document is complete, and
nothing is laid out or painted before then, so this moves the parse into
the download rather than showing a page sooner. `NS_HTML_STREAM_LOAD=0`
turns it off. Script-created markup still goes through the `document.write`
code in `src/js.c`.

The tree builder stops nesting at `NS_DOM_MAX_DEPTH`: once the stack of
open elements is that tall, further elements become children of the
element at the limit, the way Blink and Gecko cap parser depth.

**Style + layout core.** `ns_render_relayout_profile` (`src/render.c`)
sets the viewport, runs `ns_css_compute` to produce the `ns_node* →
ns_style*` table, builds the `ns_box` layout tree with `ns_layout_build`,
and — only if the page uses container queries — measures containers and
runs a second cascade+layout pass. It then publishes the style table and
layout root to the JS engine so scripts see live computed styles and
geometry.

A second cascade can reuse the previous one: the incremental pass keeps
the prior style table and recomputes only the subtrees marked dirty by
`ns_css_mark_restyle_dirty`. Eligibility is decided by a signature over
the participating stylesheets, taken from each sheet's **serial** — a
monotonic id stamped at parse time. Identity by address would be wrong
here, because a reparsed `<style>` routinely lands on the freed block of
the sheet it replaced.

**Forced synchronous reflow.** Script reads that depend on style or
geometry (`getComputedStyle`, `getBoundingClientRect`, `offsetWidth`,
`scrollIntoView`, `checkVisibility`, `elementFromPoint`, `innerText`)
call `ns_js_flush_layout`, which relayouts whenever the document is
dirty. There is no per-task or wall-clock throttle on this path — CSSOM
requires the read to observe every mutation that precedes it. The
rendering tick throttles independently (an interval derived from the
measured relayout cost, plus an oscillation dampener); that is where
throttling belongs. The cost of the guarantee is that, with no
incremental layout invalidation, a write/read thrash loop pays a full
cascade and box-tree rebuild per iteration.

**Paint.** `ns_paint` (`src/paint.c`) walks the box tree into a
Cairo surface. See [§7](#7-paint-text-and-fonts).

---

## 5. The DOM

The DOM is a hand-rolled tree of `ns_node` (`src/dom.h`), not a
wrapper over a parser library's tree. Each node carries its `kind`
(document/doctype/element/text/comment), tag name, text, a
singly-linked attribute list, and parent/child/sibling pointers. Per
document, `ns_node` maintains **id, class, and tag indexes** (hash
tables built in bulk in document order, `ns_doc_id_index_build` and its
siblings in `src/dom.c`) plus an attribute Bloom filter for fast selector
rejection, so `getElementById` and selector matching don't rescan the
tree.

A node is 112 bytes. Fields that only a few nodes use live in an
`ns_node_extra` that is allocated on first use: a document root's indexes
and parser string arena, a `<template>`'s content fragment and a
`<script>`'s source position. Read them through the inline accessors in
`src/dom.h` (`ns_node_tpl_content`, `ns_node_id_index`, …), which return
NULL or 0 when the node has none; set them with `ns_node_extra_get` or
the setters next to it. A node that the JS binding tracks carries the
`NS_NODE_JS_ARMED` flag instead of a function pointer, and
`ns_node_free` calls the one invalidator the binding registered with
`ns_node_arm_invalidator`.

An element also carries `tag`, the id of its name in the table of tags the
HTML parser knows (`src/tag_names.h`, generated from
`src/html5_rs/tags.rs` by `scripts/gen-tag-names.py`; run it after
adding a tag there), or `NS_TAG_UNKNOWN`. The parser passes the id it
already has; `ns_node_new_element` and the `ns_node_set_name_*` setters
look it up, so `tag` always matches `name` exactly. `ns_node_is_tag(n,
NS_TAG_DIV)` compares the id; `ns_node_is_html_tag` also requires the HTML
namespace. SVG and MathML elements are marked by the `NS_NODE_SVG_NS` and
`NS_NODE_MATHML_NS` flags; only an element in another namespace keeps its
namespace URI in the internal `data-nd-ns-uri` attribute.
`ns_element_namespace_uri` returns the URI either way.

The bridge from the HTML parser to `ns_node` is the `ns_h5_*` sink
(`src/html_parser.c`), which sets attributes (including namespaced
ones), tags SVG/MathML nodes with their namespace, and routes
`<template>` content. Node→JS wrapper identity is cached on the node
itself (see [§8](#8-the-javascript-engine)).

---

## 6. The CSS engine

`src/css.c` (~41,000 lines) is a full cascade and selector engine with
its own data model in `src/css.h`: 240+ longhand properties, a tagged
value union (keyword/length/color/calc/shadow/gradient/grid-tracks/
transform/…), specificity-carrying selectors, and a computed `ns_style`
record that holds a `values[]` array plus sub-styles for each supported
pseudo-element and a custom-property (`--var`) map.

- **Cascade.** `ns_css_compute` parses and caches the
  UA sheet once, builds per-sheet rule indexes, computes cascade-layer
  ranks, registers `@property` defaults, and walks the DOM. Layer ranks
  come from the layer *tree*, not declaration order: every registered
  name is expanded into its ancestor paths and sorted so that sublayers
  fall inside their parent and a layer's own declarations act as its
  implicit final sublayer (`css_layer_ranks_finalize`). Per element,
  matches are gathered from the UA sheet, presentational hints, and
  author sheets, then sorted by origin → layer → specificity → source
  order, with `!important`, `revert`, `inherit`/`initial`, and inherited
  fill-down resolved in `cascade_for` (`src/css.c`). Font-relative
  and viewport/container units are resolved during the cascade.
- **Lazy declarations.** Author sheets from `<style>`, `<link>`,
  `@import` and adopted sheets (`ns_css_stylesheet_parse_author`) parse
  selectors up front but keep each rule's declaration block as text
  (`ns_css_rule.lazy_decls`) until a selector first matches; the block is
  then parsed and its URLs resolved against the sheet's base. Large sites
  ship CSS for their whole app (3.7 MB on YouTube), and most rules never
  match the page. A block whose parentheses or brackets do not balance
  is parsed at once, because its end is only known by parsing it.
- **Selectors.** `ns_css_selector_matches` (`src/css.c`) matches
  the rightmost compound then walks combinators right-to-left (child,
  `+`, `~`, descendant). The pseudo-class/element coverage is broad,
  including `:has()`, `:is()`/`:where()`, structural, state, and the
  HTML-connected pseudo-classes.
- **UA stylesheet.** The `kUa` literal (`src/css.c`) supplies the
  default rendering (display types, heading scale, list markers, form
  controls, `[hidden]`, `dialog`, popover). It is the browser's
  implementation of the HTML Rendering section — the sections/grouping
  elements have no element-specific code path, only UA CSS.
- **Media & container queries.** `ns_css_media_query_matches`
  (`src/css_media.c`) evaluates width/height/aspect-ratio/resolution/
  orientation/`prefers-color-scheme`/`prefers-reduced-motion`/pointer/
  hover and range syntax.

---

## 7. Layout, paint, text, and fonts

**Layout** (`src/layout.c`, ~23,500 lines) builds the `ns_box` tree from
the style table. `layout_box` (`src/layout.c`) dispatches by box
kind into the implemented formatting contexts:

| Context | Entry | Notes |
|---------|-------|-------|
| Block | `layout_block` | margin collapsing, multicol |
| Inline | `inline_layout` | Pango-shaped runs, atomic inlines |
| Flex | `layout_flex_row`/`layout_flex_column` | `order`, wrapping |
| Grid | `layout_grid` | track sizing, spans, named areas |
| Table | `layout_table` | colspan/rowspan, border models |
| MathML | `ns_math_measure` | presentation MathML |

**Paint.** Page painting is **entirely Cairo software rendering** —
there is no GPU compositor for page content. `ns_browser_render_argb32`
(`src/libnordstjernen.c`) wraps the shared-memory buffer directly as
a Cairo ARGB32 surface and calls `ns_paint` (`src/paint.c`), whose
recursive `paint_walk` culls hidden/offscreen boxes, applies
opacity/blend/mask groups, sticky offsets, 2D and 3D transforms, and
clip-paths, and paints positioned/z-indexed children in stacking order.

**Text** is shaped with **Pango** — on desktop through the **web-text-lib**
fork vendored in-tree at `src/web-text-lib/` (loaded via `subdir()`,
included as `"ns_pango.h"`), which caches shaped glyph strings across layouts;
Android links the system Pango. `@font-face`
fonts are fetched, converted from WOFF and WOFF2 to SFNT through FreeType
(`src/font.c`) -- or, when FreeType predates 2.10.2 or was built without
Brotli, from WOFF2 by the in-tree decoder over libbrotlidec (`src/woff2.c`,
compiled only then) -- and registered with Fontconfig so the Pango-FC
fontmap can use them.

**Animation.** `src/anim.c` tracks CSS transitions and `@keyframes`.
The per-frame pump `ns_browser_tick` (`src/libnordstjernen.c`)
advances the animator, dispatches transition/animation events, runs
`requestAnimationFrame` callbacks, pumps the GLib main context, and
relayouts on mutation. `ns_browser_animating` gates whether the shell
runs a continuous frame loop or renders on demand.

**Images** are decoded by `ns_image_decode_bytes` (`src/image.c`),
which tries decoders in a fixed content-sniffed order and returns a
texture: **ICO/CUR → Wuffs** (memory-safe: PNG/APNG, GIF, BMP, JPEG)
**→ libwebp** (WebP, still and animated) **→ libavif** (if built)
**→ libjxl** (if built) **→ SVG**, rendered in-engine (`src/svg.c`). Nothing follows: a format none of
these cover fails to decode rather than falling through to a
plugin-loaded decoder.

---

## 8. The JavaScript engine

The engine is an in-tree fork of Fabrice Bellard's **QuickJS**
(`src/quickjs-bellard/`), a compact **bytecode interpreter with no JIT**.
The binding is written against the quickjs-ng-style API, which the
engine gets from its own browser hooks and the `src/ns_quickjs.h` adapter
([quickjs.md](quickjs.md)). Each top-level document gets one
`JSRuntime`, created in `ns_js_new` (`src/js.c`) with a 2 GB memory cap
(`js_memory_cap_mb`) and a 5 MB stack; the document and each of its
frames is a realm (`JSContext`) in that runtime, and a cross-origin
frame's realm shares no objects with its embedder. The JavaScript heap
lives in a 4 GB cage ([heap-hardening.md](heap-hardening.md)).

**DOM bindings.** All DOM node types share **one** `JSClassID`
(`ns_element_class_id`); the C `ns_node *` is the JS object's opaque
pointer, and node→wrapper identity is cached on the node so the same
node always yields the same JS object. Types are distinguished by
**per-kind prototypes**, and `instanceof` is driven by a custom
`[Symbol.hasInstance]` over a tag→constructor table covering ~70 HTML
element interfaces. Genuinely dynamic surfaces (Window named properties,
`CSSStyleDeclaration`, `DOMTokenList`, live collections, `dataset`) use
QuickJS **exotic objects**. `src/js.c` is the single largest file in the
tree (~79,000 lines) because it hosts essentially the whole Web-platform
binding surface.

**Event loop.** The engine has no internal loop; JS work is **pumped
from the host render loop**. Microtasks (promises, `queueMicrotask`)
drain via `JS_ExecutePendingJob`; timers are GLib sources; `requestAnimationFrame`
callbacks are drained each frame with a clamped high-resolution
timestamp. A per-invocation soft budget and a hard **60-second wall-clock
monitor** are enforced through `JS_SetInterruptHandler`
(`ns_js_interrupt_cb`, `src/js.c`); time spent blocked in a nested
main loop (a synchronous fetch) or executing WebAssembly is credited back,
so neither I/O nor a long wasm initialisation burns the budget.

**Web-platform APIs** implemented over this engine include `fetch`/XHR
(driving the C networking layer), **WebCrypto** (`crypto.subtle` over
OpenSSL libcrypto, `src/webcrypto.c`), **IndexedDB** (a low-level
SQLite-backed native backend with the W3C object model built in
`data/js/indexeddb.js`, which every window, frame and worker realm runs
for itself; realms of one page share only the connection queues), **WebSocket** (over libcurl's native WS API, `src/ws.c`),
**EventSource**, **Web Workers** (each a separate `GThread` with its own
runtime, cross-thread messaging by structured clone; in a cross-origin
isolated page a `SharedArrayBuffer` is shared with them instead of
copied), `localStorage`/
`sessionStorage`, Canvas 2D (Cairo, `src/js_canvas.c`), an ICU-free
**Intl** generated from CLDR (in the engine, `src/quickjs-bellard/intl/`),
**Temporal** (in the engine, `src/quickjs-bellard/temporal/`), and the
observer APIs.

**WebAssembly** runs on **WAMR** (`subprojects/wamr.wrap`, the fast interpreter
with reference types, bulk memory, SIMD, threads and the original
exception-handling proposal, no JIT/AOT); `src/wasm.c` binds the
`WebAssembly` JS API over it. See [webassembly.md](webassembly.md).

**Polyfills.** A ~725 KB `data/js/polyfills.js` bundle is embedded at
build time and evaluated after the native bindings install, in every
window, frame and worker realm. Native builds embed it (and
`data/js/streaming.js`) as bytecode compiled at build time by the
engine's `bcgen` tool (`src/meson.build`), so a new process reads
bytecode instead of parsing the source, and a syntax error fails the
build. Cross builds embed the source and compile it on first use in each
process. It builds
higher-level spec object models over thin native backends, and adds faithfulness shims (making
patched methods report `[native code]`).

Some surfaces live **entirely** in the bundle rather than in `js.c` —
the CSSOM rule model (`CSSRule`/`CSSStyleRule`/`CSSGroupingRule`,
`document.styleSheets`, `style.sheet`), `NodeIterator`/`TreeWalker`/
`Range`/`NodeFilter`. Because the bundle runs last, whatever it defines
wins, so a half-finished C implementation of the same API is not
harmless: it is dead code that can still shadow the real one if it
installs on a nearer prototype. Extend the bundle for these APIs, and
delete rather than keep stubs on the C side.

**Bytecode cache.** `src/bytecode_cache.c` caches compiled QuickJS
bytecode in an in-memory LRU per process (1/64 of system memory, between
32 MiB and 512 MiB), keyed by SHA-256 of the
script's URL, position, compile flags and source, so large scripts skip
recompilation across loads. It is never written to disk: QuickJS does not
verify bytecode it reads, and every sandboxed renderer can write the cache
directory, so a shared on-disk cache would let one compromised renderer
plant code that renderers for other sites run.

---

## 9. Networking

Networking is built on **libcurl** (`src/net.c`, ~7,000 lines):

- **HTTP/2 by default** (`CURL_HTTP_VERSION_2TLS`); curl's **HTTP/3** is
  opt-in (`NS_FORCE_HTTP3`, when libcurl is built with it).
- **One hop at a time.** A single hop goes through `ns_hop_transport()`,
  which drives a libcurl easy handle on the shared multi-handle thread.
  Redirects, HSTS, referer, cache, and cookie partitioning stay above the
  hop in `src/net.c`.
- **WHATWG URL** parsing, resolution, origin/host/site extraction all
  route through the in-tree Rust URL parser (`src/url_rs/`, behind
  `ns_url_*`), so there is no separate URL library.
- **Same-origin / same-site** are computed with `ns_url_same_origin` and
  `ns_url_is_same_site` (the latter using the **Public Suffix List** via
  libpsl for the registrable domain).
- **Fetch metadata & client hints.** Navigations send the full
  `Sec-Fetch-*` set, `Sec-CH-UA*` under a Chrome identity,
  `Upgrade-Insecure-Requests`, and a compat-mode-selectable User-Agent
  (Chrome/Firefox/Ladybird presets).
- **HSTS** and an **HTTPS-first** upgrade path (on by default, the
  `https_first` config key). Loopback hosts and URLs with an explicit
  non-default port are not upgraded, as in other browsers' HTTPS-First
  modes. When the HTTPS attempt fails, the navigation falls back to
  plain HTTP without a warning page, as Firefox does.
- **HTTP cache**: a **SQLite-indexed** cache with on-disk bodies
  (`src/cache.c`), honouring ETag/Last-Modified.
- **Cookies** partitioned per top-level site in one SQLite database
  per profile (`src/cookies.c`), with the in-memory set as the source of
  truth and write-behind flushes; the browser builds the `Cookie` header
  and parses `Set-Cookie` itself, libcurl's cookie engine is unused. See
  [cookies.md](cookies.md).

The renderer performs its own fetching, cookie, and cache I/O; there is
no browser-process network broker (see "Known gaps" in
[security-model.md](security-model.md)).

---

## 10. Security and sandboxing

Confinement is layered, and the **out-of-process renderer is the real
boundary** (`src/security.c`).

- **Linux — Landlock + seccomp.** The renderer seals a **Landlock**
  filesystem ruleset (`ns_security_sandbox_init`, `src/security.c`):
  read+exec on system library dirs, read-only on config/certs/proc/sys,
  and read-write only on its own cache, data and cookie directories. It
  then loads a **seccomp-bpf** filter
  (`ns_security_seccomp_init`) whose default action is
  fail-with-`EPERM`, allowing ~260 named syscalls and **denying `execve`,
  `ptrace`, `mount`, `setuid`, `bpf`, and other escape primitives by
  omission**. Both are sealed before the renderer opens any page
  (`ns_browser_sandbox`, called from `src/renderer_http.c`). The shell
  gets Landlock only (it must `fork`/`execv` renderers, which the
  no-`execve` filter would block).
- **macOS** applies a Seatbelt filesystem-write-confinement profile;
  **Windows** applies `SetProcessMitigationPolicy` (DEP, ASLR,
  strict-handle, image-load, child-process restrictions). Other
  platforms are unsandboxed no-ops.
- **Same-Origin Policy / CORS.** Enforced through `ns_url_same_origin`;
  `fetch`/XHR responses are gated by a CORS check
  (`cors_allows`, `src/js.c`).
- **CSP** (`src/csp.c`) parses and enforces 14 source directives
  including `frame-ancestors`, with source-list matching, nonces, and
  sha-256/384/512 inline hashes, plus `upgrade-insecure-requests`.
- **No JIT** means no runtime code generation for JS or wasm; runaway
  scripts are bounded by the 60-second interrupt monitor rather than a
  kill.
- **Cross-origin isolation.** `Cross-Origin-Resource-Policy` is enforced
  on every page, and `SharedArrayBuffer` is exposed only to a document
  that is cross-origin isolated through COOP and COEP.
- **Safe browsing** (`src/safebrowsing.c`) checks each top-level navigation
  and redirect against a local SHA-256 host blocklist, then against Google
  Safe Browsing v5 (`src/safebrowsing_google.c`): the renderer keeps the
  `se-4b`, `mw-4b` and `uws-4b` hash-prefix lists in the cache directory,
  updates them in the background under a cross-process file lock, and asks
  `hashes:search` for full hashes only on a prefix match. The API key comes
  from `NS_SAFE_BROWSING_API_KEY` at build time; without one only the local
  list is used.
- **Capabilities.** What a page may do beyond rendering its own content
  is a capability defined once in `src/capability.h` (name, label,
  prompt, default state, revoke action) and compiled into both the shell
  and the engine. A gate in the engine (`ns_camera_permission` for
  `getUserMedia`) suspends the operation without a decision and reports it
  as an `X-Capability` event; the shell's ledger (`src/gtk/permissions.c`,
  `permissions.ini`) or its prompt bar answers through `/permission`, and a
  later revocation is pushed to every tab the same way. The renderer never
  decides a capability for itself. See
  [engine-protocol.md](engine-protocol.md), "Capabilities".

See [security-model.md](security-model.md).

---

## 11. Threading model

A renderer is **single-main-thread**: DOM, CSS, layout, Cairo/Pango
paint, and page JavaScript all live on one thread running a GLib main
loop. Background threads exist only for inherently blocking or
self-contained work — network I/O, image decoding,
WebSocket/EventSource pumps, and Web Workers (each its own runtime) —
and every off-thread result is handed back through a GLib main-context
invocation before it touches shared state. The invariant: **nothing
outside the main thread ever touches an `ns_node`, a layout box, or a
live page `JSContext`.** See [threading.md](threading.md).

---

## 12. Media: audio and video

Video decodes inside the sandboxed renderer; sound plays in a helper
process the shell spawns per tab and drives with the commands the
renderer emits on the `X-Audio` side-channel (see [media.md](media.md)):

- Video, MSE streams included, decodes inside the sandboxed renderer
  (`src/video.c`, `src/video_decode.c`) and is painted into the page like
  any other replaced element.
- **`nordstjernen-audio`** (`src/audio/main.c`) decodes to PCM — pl_mpeg
  (MPEG-1/MP2), minimp3 (MP3), libav (Opus/Vorbis) and the operating
  system's AAC decoder — and plays through SDL3. It speaks a
  one-command-per-line text protocol over stdin/stdout. Its `main` only
  initialises the output and then the decoder, through one
  implementation of `src/audio/audio_output.h` chosen at build time by
  platform, which decides what processes exist and how they are
  confined: on Linux `audio_output_sandbox.c` splits
  the helper into a decoding process and a process that owns the sound
  device, both under the renderer's sandbox (`audio_sandbox_linux.c`);
  elsewhere, where the helper is not sandboxed, `audio_output_inline.c`
  opens the device inside the helper. Either falls back to
  `audio_output_null.c`, which paces the mixer on a timer when no sound
  device opens.

The always-on, in-tree codecs are **pl_mpeg** (MPEG-1) and **minimp3**
(MP3). **WebM (VP9/VP8 + Opus/Vorbis)** is the one FFmpeg-backed
extension over the system `libav*` libraries — required on Linux/Windows,
auto-detected on macOS. **H.264 and AAC** go to the operating system's
decoders (Media Foundation, VideoToolbox/AudioToolbox, MediaCodec,
GStreamer; `src/media_os.h`), never to a bundled one. Nordstjernen
deliberately ships **no general media stack**.

---

## 13. Graphics APIs

- **WebGL 1/2** (`src/webgl.c`) maps the API more or less directly onto
  OpenGL ES through a toolkit-independent offscreen GL context
  (`src/glctx.c`) and libepoxy — a surfaceless EGL context on Linux, CGL
  on macOS, WGL on Windows. There is no ANGLE layer and no command-stream
  validator; shaders are validated by glslang before the driver sees them,
  draw calls are checked against the buffer ranges they read, and storage
  a page can read back starts as zeros.
  It is enabled by default, globally switchable in Settings, and announced
  in the status bar when a page uses it. The result renders into an FBO, is
  read back, and composited into the Cairo scene like any other image.
- **WebGPU** (`src/webgpu.c`) is **experimental**, layered over the
  external wgpu-native library (headers vendored, library never
  committed). It is a required part of the build on glibc Linux, macOS,
  and Windows — fetched through a pinned meson wrap when not installed —
  and optional elsewhere; `-Dwebgpu=disabled` drops it. It is on at
  runtime by default, can be switched off in Settings (the `webgpu`
  config key), and `--enable-webgpu` turns it on even when Settings has
  it off.
- **Canvas 2D** (`src/js_canvas.c`) is Cairo+Pango backed.

See [webgl.md](webgl.md), [webgpu.md](webgpu.md).

---

## 14. Storage, i18n, and the local start page

- **Storage backends.** SQLite backs the HTTP cache (`src/cache.c`) and
  IndexedDB (`src/idb.c`); `localStorage`/`sessionStorage` are per-origin
  partitioned maps flushed to disk; config is a plain key-file under the
  user config dir.
- **i18n.** UI strings are English-source and translated at startup
  through an in-tree catalogue lookup (`src/i18n.c`, `data/i18n/*.lang`).
  There is no gettext dependency.
- **Start page.** `about:start` is a compact search-focused home page.
  Nordstjernen contains no built-in AI assistant and exposes no AI-style
  Web APIs to pages.

---

## 15. Build, embedding, and platforms

- **Build system:** meson + ninja. Optional features (`gtk`, `wasm`,
  `wasm_simd`, `audio`, `libav`, `gstreamer`, `glslang`, `webgpu`, `avif`,
  `jxl`, `pdfjs`, `enchant`, `web-text-lib`) are meson feature flags
  (`meson.options`); ccache is picked up
  automatically. The in-tree QuickJS and web-text-lib forks are loaded
  via `subdir()` and expose declared dependencies directly, not as
  subprojects; WAMR, Wuffs, SIMDe, PDF.js and wgpu-native are fetched as
  pinned releases through `subprojects/*.wrap`. The Rust parser crates (`src/html5_rs/`, `src/url_rs/`)
  are compiled by meson with plain `rustc` (1.100 or newer, required);
  no Cargo, no crates.
- **Embedding:** the engine is exposed as a shared library
  `libnordstjernen` with a plain-C API (`src/libnordstjernen.h`,
  `ns_browser_*`) that carries no GLib or GTK types — the same
  synchronous pipeline the headless driver uses. See
  [Embedding.md](Embedding.md).
- **Platforms:** Linux, macOS, Windows (MSYS2/MinGW), plus Android and a
  JVM binding (`java/`, JNI over the same C API). Desktop uses
  GTK 4; the engine core is GTK-optional.
- **License:** Nordstjernen Source License v1.0 or GNU GPL version 3 or
  later, at your option (`LicenseRef-NSL-1.0 OR GPL-3.0-or-later`).

---

## 16. Comparison with Firefox, Chrome, and Ladybird

Nordstjernen sits in a specific corner of the design space: an
**independent** engine like Ladybird and (historically) Gecko, but
written in **C** with **no JIT** and an unusually **small, reuse-heavy**
codebase. The table summarises; the notes explain.

| Dimension | Nordstjernen | Firefox (Gecko) | Chrome (Blink) | Ladybird (LibWeb) |
|-----------|--------------|-----------------|----------------|-------------------|
| Language | C (HTML and URL parsers in Rust) | C++ and Rust | C++ (some Rust) | C++ (moving to Swift) |
| Engine lineage | Independent | Independent (Gecko) | Blink, forked from WebKit ← KHTML | Independent |
| CSS engine | Own (`src/css.c`) | Stylo (Rust, from Servo) | Blink style + LayoutNG | Own (LibWeb CSS) |
| Layout | Own (`src/layout.c`) | Reflow frame tree | LayoutNG | Own (LibWeb) |
| JS engine | QuickJS (fork of Bellard's) | SpiderMonkey (own) | V8 (own) | LibJS (own) |
| JIT | **None** (interpreter) | Multi-tier JIT | Multi-tier JIT | Interpreter (bytecode) |
| WebAssembly | WAMR interpreter | SpiderMonkey (JIT) | V8 (JIT) | LibWasm |
| HTML parser | Own (Rust, `src/html5_rs/`) | Own | Own | Own (LibWeb) |
| Page compositing | Cairo software; GPU only for WebGL/WebGPU | WebRender (GPU) | Viz/cc (GPU) | CPU paint (LibGfx/Skia) |
| Networking | libcurl | Necko (own) | Chromium net service (own) | RequestServer (libcurl) |
| Process model | Process-per-tab, site-locked top-level pages | Process-per-site (Fission) | Process-per-site (site isolation) | Process-per-tab + service processes |
| IPC | HTTP/JSON + shm framebuffer | IPDL | Mojo | Own IPC compiler over sockets |
| Sandbox | Landlock + seccomp (Linux) | seccomp + namespaces; Fission | seccomp + namespaces; site isolation | Process isolation (evolving) |
| Dependency stance | Reuse proven libs, write the browser | Mostly in-house | Mostly in-house | In-house core, some third-party |
| Approx. size | ~290 K lines C | tens of millions | tens of millions | ~1M+ lines |
| Telemetry | None | Optional | Yes | None |

### Firefox (Gecko)

Gecko is a mature, independent engine in **C++ and increasingly Rust**:
the CSS engine (**Stylo**) and the compositor (**WebRender**) are Rust
components adopted from Servo, and **SpiderMonkey** is a
multi-tier JIT. Firefox's process model has moved to **Fission** —
site-isolated content processes plus dedicated GPU, socket, and media
(RDD) processes — coordinated over the **IPDL** message system. It is a
GPU-composited, JIT-driven browser optimised for full web performance at
the cost of an enormous, multi-language codebase.

Nordstjernen shares the *independent-engine* stance but inverts almost
every implementation choice: almost entirely one language (C), no JIT, no Rust
concurrency machinery, software page compositing, and a codebase two
orders of magnitude smaller. Nordstjernen's per-tab renderer with a
seccomp+Landlock sandbox is conceptually similar to a Firefox content
process. Nordstjernen gives each tab its own renderer and changes it on
a cross-site navigation, but cross-site iframes stay in their parent's
renderer, whereas Fission isolates every frame per **site**.

### Chrome (Blink)

Blink descends from **WebKit** (itself from KHTML), so unlike
Nordstjernen it is *not* a from-scratch engine, but it is the reference
point for the modern browser architecture: **V8** with a full JIT tier
stack (Ignition → Sparkplug → Maglev → TurboFan), **LayoutNG**, a
Skia-based GPU compositor (**Viz**/cc), a separate **network service**, a
**GPU process**, and strict **site isolation** with one renderer per
site-instance, all wired together with **Mojo** IPC. It is the most
capable and the largest of the four.

Every one of those choices is a scale/performance trade Nordstjernen
declines on purpose. There is no JIT (security and size), no GPU
compositor (a page paints in Cairo; the GPU is used only by the
WebGL/WebGPU producers, which hand back CPU-side pixels), no code-generated
binding layer (bindings are hand-written C in `js.c`), and no Mojo-style
typed-interface IPC (the boundary is human-readable HTTP/JSON). Where
Chrome sends `Sec-CH-UA`/`Sec-Fetch-*`/`Upgrade-Insecure-Requests` to
present a consistent client, Nordstjernen sends the same header set under
a selectable Chrome/Firefox/Ladybird identity so pages that gate on a
mainstream browser environment still run.

### Ladybird (LibWeb / LibJS)

Ladybird is Nordstjernen's closest architectural relative: a **truly
independent, from-scratch engine** (LibWeb + LibJS), originally from
SerenityOS, now cross-platform, and — like Nordstjernen — with **no JIT**
(LibJS is a bytecode interpreter) and a multi-process model that runs the
engine in a dedicated **WebContent** process per tab alongside separate
**RequestServer**, **ImageDecoder**, and **WebWorker** processes.
Ladybird, too, has adopted third-party libraries after going
cross-platform (it uses **libcurl** in RequestServer, plus Skia and
HarfBuzz).

The differences are language and reuse philosophy. Ladybird is **C++**
(with new work moving to Swift) and writes its **JS engine, CSS engine,
and layout all from scratch**, including LibJS. Nordstjernen is **C** and
takes a more pragmatic middle line: it writes its own HTML parser, DOM, CSS, layout,
and paint, but **reuses** a proven JS interpreter (a fork of QuickJS),
image decoders (Wuffs/libwebp), and wasm runtime (WAMR)
rather than reimplementing them. The result is a much smaller codebase
(~290 K lines of C versus Ladybird's 1M+), a deliberate non-goal of a
from-scratch JS engine, and the distinctive HTTP/JSON+shared-memory IPC
boundary. Both projects share the same north star — a readable,
independent, standards-first browser that is not a rebrand of an existing
engine.

### Where Nordstjernen is deliberately different

- **C, not C++/Swift.** Unusual among modern browsers; keeps the
  toolchain and the mental model small. Rust is used only for the HTML
  and URL parsers.
- **No JIT anywhere.** A security-first choice (no runtime codegen, no
  W^X surface) accepted at the cost of peak JS/wasm throughput. Ladybird
  shares the no-JIT-JS property; Chrome and Firefox do not.
- **Software page compositing.** The whole page paints in Cairo; the GPU
  is confined to WebGL/WebGPU. No retained-mode GPU compositor.
- **Reuse over reimplementation.** QuickJS, Wuffs and WAMR
  instead of in-house image decoders and a from-scratch JS engine — the opposite
  of Ladybird's write-everything approach, and unlike Chrome/Firefox's
  fully in-house engines.
- **Inspectable IPC.** A readable HTTP/JSON control channel plus a
  shared-memory framebuffer, versus the typed binary IPC (Mojo/IPDL/
  Ladybird's IPC compiler) the others use.
- **Auditability as a hard constraint.** ~290 K lines of C is the design
  budget, not an accident. It is what makes one-person review of the
  whole engine feasible, and it is the reason the browser reuses proven
  libraries and declines a GPU compositor and a JIT.

---

## See also

- [HTML-compatibility.md](HTML-compatibility.md) — §1–§16 spec walk-through
- [CSS-compatibility.md](CSS-compatibility.md) — CSS coverage
- [Rendering.md](Rendering.md) — render path and the IPC framebuffer
- [security-model.md](security-model.md), [threading.md](threading.md),
  [single-process-mode.md](single-process-mode.md),
  [heap-hardening.md](heap-hardening.md) —
  process, threading, isolation
- [engine-protocol.md](engine-protocol.md) — the shell/renderer protocol
- [media.md](media.md), [webgl.md](webgl.md), [webgpu.md](webgpu.md),
  [webassembly.md](webassembly.md) — media and accelerated content
- [Embedding.md](Embedding.md) — the C embedding API
