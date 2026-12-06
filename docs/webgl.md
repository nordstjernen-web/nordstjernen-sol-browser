# WebGL

Nordstjernen ships a **minimalist WebGL implementation**. It maps
the WebGL API more or less directly onto GL through a toolkit-independent
**offscreen GL context** (`src/glctx.c`) and **libepoxy** for GL dispatch.
The backend is platform-specific: on Linux it is a surfaceless EGL context
bound to the OpenGL ES API (preferring `EGL_MESA_platform_surfaceless`),
and on Windows it is a desktop-OpenGL context created via WGL on a hidden
popup window. WebGL renders into an FBO and the result is read back and
composited by the page painter, so on the EGL path it needs no window, no
display server, and no GTK — it works in the out-of-process renderer and in
GTK-less builds. There is no ANGLE layer and no GL
command-stream validator between the page and the driver: WebGL calls
become GL calls.

Because that is a deliberately thin bridge to the GPU driver, WebGL can be
disabled globally in Settings. Shaders are validated before the driver
sees them, draw calls and data transfers are bounds-checked, and storage a
page can read back is zero-initialised (see [Security](#security)).

## Availability and control

The first time a page calls `canvas.getContext("webgl")` (or `"webgl2"` /
`"experimental-webgl"`), Nordstjernen creates the context immediately when
WebGL is globally enabled and the site is not blocked. There is no
permission dialog.

Turn off **Enable WebGL** on `about:settings` to make subsequent
`getContext("webgl")` and `getContext("webgl2")` calls return `null`
everywhere. To block a single site, click the lock icon in the address bar
and set **WebGL (3D graphics)** to **Block**. The choice is stored in the
shell's permission ledger (`permissions.ini` in the user config directory),
applies to every tab, survives restarts, and reloads open pages of that site
so the change takes effect at once. Hosts embedding `libnordstjernen` can use
`ns_browser_set_permission()` (or the older `ns_browser_resolve_webgl()`) to
allow or deny an origin for the current renderer.

## Config

`webgl_enabled` (boolean, default `true`) lives in the normal flat config
file alongside the other preferences (see `ns_config`). It is the global
kill switch for WebGL context creation.

## How it works

`src/webgl.c` is the whole implementation; it is compiled into the engine
only when `NS_ENABLE_WEBGL` is defined (every desktop build — Linux, macOS,
Windows — that found the glslang shader validator, `-Dglslang`; see
[Security](#security)), and runs in the engine wherever it is hosted, including the
out-of-process renderer. The Android engine build does not define
it, so `getContext("webgl")` returns `null` there. The status-bar activity indicator belongs to the GTK shell; the GL
implementation itself contains no toolkit UI code.

1. **Context** — `ns_gl_context_create()` (`src/glctx.c`) creates the
   offscreen GL context. On Linux this is a surfaceless **EGL** context
   bound to the OpenGL ES API, preferring `EGL_MESA_platform_surfaceless`
   so it needs no display server, with a 1×1 pbuffer fallback where
   surfaceless current is unsupported; GLES is requested so GLSL ES shaders
   (`#version 100` / `#version 300 es`) compile natively, no translation.
   The context is always created with `EGL_EXT_create_context_robustness`
   (robust buffer access, lose-context-on-reset); a driver without that
   extension gets no WebGL context. Windows asks for
   `WGL_ARB_create_context_robustness` and uses an ordinary context when
   the driver lacks it (AMD's driver, for one).
   On Windows it is a desktop-OpenGL context created via **WGL** on a
   hidden popup window, where GLSL-ES shaders rely on the desktop driver
   accepting them. On macOS it is a **CGL** context on the GL 4.1 core
   profile (Metal-backed): its compiler accepts GLSL-ES `#version 100`, so
   `src/webgl.c` prepends `#version 100` when a shader omits a version
   directive, and `glctx.c` binds a default vertex array because the core
   profile has no usable object 0 — together these give working **WebGL 1**.
   WebGL 2 is not advertised on macOS (`getContext('webgl2')` returns `null`,
   so pages fall back to WebGL 1): Apple's OpenGL caps at 4.1 and lacks the
   ES-3 shader compatibility WebGL 2 requires.
2. **Offscreen render target** — the context renders into an offscreen
   framebuffer object (FBO) sized to the canvas, with a colour texture and,
   when requested, a depth/stencil renderbuffer.
3. **Antialiasing** — when `antialias` is requested (the default) and the
   driver supports multisampling, drawing goes to a 4× multisample FBO that
   is resolved with `glBlitFramebuffer` before readback.
4. **Compositing** — when the page draws, the FBO is read back with
   `glReadPixels`, flipped vertically, alpha-premultiplied, and written into
   a Cairo image surface. The existing canvas paint path
   (`src/paint.c`) blits that surface like any other canvas. Readback only
   happens after the page actually draws (a dirty flag), so a static
   one-shot render stays on screen and `requestAnimationFrame` loops update
   every frame.

WebGL objects (`WebGLBuffer`, `WebGLTexture`, `WebGLProgram`,
`WebGLShader`, `WebGLFramebuffer`, `WebGLRenderbuffer`, vertex arrays,
samplers) are thin JS wrappers around the underlying GL integer name.
`WebGLUniformLocation` wraps the `GLint` location.

## Supported API

This is a pragmatic core, not a conformance-complete implementation.

### WebGL 1

- Context attributes: `alpha`, `depth`, `stencil`, `antialias`,
  `premultipliedAlpha`, `preserveDrawingBuffer` (parsed and honoured),
  plus `getContextAttributes()`.
- State: `enable`/`disable`/`isEnabled`, `clearColor`/`clearDepth`/
  `clearStencil`/`clear`, `viewport`, `scissor`, `colorMask`, `depthFunc`/
  `depthMask`/`depthRange`, `blend*`, `stencil*`, `cullFace`/`frontFace`,
  `lineWidth`, `polygonOffset`, `hint`, `pixelStorei` (including
  `UNPACK_FLIP_Y_WEBGL` / `UNPACK_PREMULTIPLY_ALPHA_WEBGL`), `finish`,
  `flush`, `getParameter`, `getError`.
- Shaders & programs: `createShader`, `shaderSource`, `compileShader`,
  `getShaderParameter`/`getShaderInfoLog`/`getShaderSource`,
  `createProgram`, `attachShader`/`detachShader`, `linkProgram`,
  `useProgram`, `validateProgram`, `getProgramParameter`/
  `getProgramInfoLog`, `bindAttribLocation`, `getAttribLocation`,
  `getUniformLocation`, `getActiveAttrib`/`getActiveUniform`.
- Buffers: `createBuffer`, `bindBuffer`, `bufferData`, `bufferSubData`,
  `deleteBuffer`, `getBufferParameter`, `isBuffer`.
- Vertex attributes: `enableVertexAttribArray`,
  `disableVertexAttribArray`, `vertexAttribPointer`, `vertexAttrib[1-4]f`,
  `vertexAttrib[1-4]fv`, `getVertexAttrib`, `getVertexAttribOffset`.
- Uniforms: `uniform[1-4]f`, `uniform[1-4]i`, `uniform[1-4]fv`,
  `uniform[1-4]iv`, `uniformMatrix[2-4]fv`.
- Drawing: `drawArrays`, `drawElements`.
- Textures: `createTexture`, `bindTexture`, `activeTexture`,
  `texParameteri`/`texParameterf`, `generateMipmap`, `texImage2D`,
  `texSubImage2D` — from a typed array, from `ImageData`, and from an
  `<img>` / `<canvas>` / `ImageBitmap` source.
- Framebuffers / renderbuffers: full `*Framebuffer*` and `*Renderbuffer*`
  set, `checkFramebufferStatus`, `readPixels`. Binding framebuffer `null`
  binds the canvas drawing buffer (our FBO), not GL's default framebuffer.
- Queries: `isProgram`, `isShader`, `isTexture`, `isFramebuffer`,
  `isRenderbuffer`, `getTexParameter`, `getRenderbufferParameter`,
  `getFramebufferAttachmentParameter`.

### WebGL 2 (when `getContext("webgl2")`)

Everything above, plus:

- Vertex array objects (`createVertexArray` …), instanced drawing
  (`drawArraysInstanced`, `drawElementsInstanced`, `vertexAttribDivisor`),
  `drawBuffers`, `drawRangeElements`, `vertexAttribIPointer`,
  `vertexAttribI4{i,ui,iv,uiv}`.
- Unsigned-integer uniforms (`uniform[1-4]ui` / `uniform[1-4]uiv`) and
  non-square matrices (`uniformMatrix{2x3,3x2,2x4,4x2,3x4,4x3}fv`).
- 3D / 2D-array textures: `texImage3D`, `texSubImage3D`, `texStorage2D`,
  `texStorage3D`, `copyTexSubImage3D`; plus `copyTexImage2D` /
  `copyTexSubImage2D`.
- Framebuffers: `renderbufferStorageMultisample`, `blitFramebuffer`,
  `framebufferTextureLayer`, `invalidateFramebuffer`, `readBuffer`.
- Buffers: `copyBufferSubData`, `getBufferSubData` (via `glMapBufferRange`),
  `clearBuffer{fv,iv,uiv,fi}`, `bindBufferBase`, `bindBufferRange`.
- The overloads that take a view plus `srcOffset` (and a length):
  `uniform*v` and `uniformMatrix*fv` (which also honour `transpose`),
  `bufferData`, `bufferSubData`, `getBufferSubData`, `texImage2D/3D`,
  `texSubImage2D/3D`, `readPixels` and the compressed texture uploads. A
  range outside the view is `INVALID_VALUE`. Emscripten builds pass the
  whole wasm heap with an offset and depend on these.
- Sampler objects, uniform-block introspection / binding
  (`getUniformBlockIndex`, `uniformBlockBinding`, `getActiveUniforms`,
  `getActiveUniformBlockParameter`, `getActiveUniformBlockName`),
  `getFragDataLocation`, `getInternalformatParameter`.
- Query objects (`createQuery`, `beginQuery`/`endQuery`,
  `getQueryParameter`, …), transform feedback (`createTransformFeedback`,
  `transformFeedbackVaryings`, `begin`/`end`/`pause`/`resume`), and sync
  objects (`fenceSync`, `clientWaitSync`, `waitSync`, `getSyncParameter`).
- The WebGL 2 enum constants.

### Extensions

`getExtension()` returns one cached object per extension and context;
extensions that depend on the driver are advertised only when the GL context
can honour them (desktop GL always can).

- WebGL 1 only: `ANGLE_instanced_arrays`, `OES_vertex_array_object` (not on
  macOS), `OES_element_index_uint`, `OES_standard_derivatives`,
  `OES_texture_float`, `OES_texture_half_float`,
  `OES_texture_half_float_linear`, `WEBGL_depth_texture`, `EXT_blend_minmax`,
  `WEBGL_color_buffer_float`. Because the context underneath is GLES 3 or
  desktop GL, WebGL 1 float, half-float and depth uploads with an unsized
  internal format are mapped to the matching sized format (`RGBA32F`,
  `RGBA16F`, `DEPTH_COMPONENT16/24`, `DEPTH24_STENCIL8`) and `HALF_FLOAT_OES`
  to `HALF_FLOAT`.
- WebGL 2 only: `EXT_color_buffer_float`, and `EXT_texture_norm16` (the
  `R16`/`RG16`/`RGB16`/`RGBA16` formats and their `_SNORM` forms) when the
  driver has 16-bit normalized textures.
- Compressed textures, each offered when the driver can decode the format:
  `WEBGL_compressed_texture_s3tc`, `WEBGL_compressed_texture_s3tc_srgb`,
  `EXT_texture_compression_rgtc`, `EXT_texture_compression_bptc`,
  `WEBGL_compressed_texture_etc` and `WEBGL_compressed_texture_astc`.
  `compressedTex(Sub)Image2D/3D` check that the data is exactly the size the
  format and dimensions require (or read from a bound unpack buffer in
  WebGL 2), and `COMPRESSED_TEXTURE_FORMATS` lists the formats of the enabled
  extensions.
- Both: `EXT_color_buffer_half_float`, `EXT_float_blend`,
  `OES_texture_float_linear`, `EXT_texture_filter_anisotropic`,
  `KHR_parallel_shader_compile` (compilation is synchronous, so
  `COMPLETION_STATUS_KHR` is always true), `WEBGL_debug_renderer_info` and
  `WEBGL_lose_context` (`loseContext()` / `restoreContext()` flip
  `isContextLost()` and fire `webglcontextlost` / `webglcontextrestored` on
  the canvas).
- Both: `EXT_clip_control` (`clipControlEXT(origin, depth)`), offered on
  OpenGL 4.5, `GL_ARB_clip_control` or `GL_EXT_clip_control`. three.js
  needs it for its reversed depth buffer.

## Security

WebGL is a thin bridge to the GPU driver, so the mitigations focus on
the parts a hostile page can actually reach.

- **Global control.** The Settings switch can prevent all new context
  creation.
- **Shader validation ahead of the driver.** `shaderSource()` never hands
  page GLSL to the GPU driver unchecked. `src/glsl_validate.c` first applies
  the WebGL source rules — the GLSL ES source character set (other bytes
  only inside comments and in the message of an `#error` line), identifiers of at most 256 characters, no
  `webgl_`/`_webgl_` names, a nesting cap, only the standard preprocessor
  directives, `#version 100` (or `300 es` on a WebGL 2 context), and an
  `#extension` directive that `require`s an extension the browser does
  not expose is an error (`enable`, `warn` and `disable` pass, as GLSL ES
  specifies) — then parses and links the shader with
  the Khronos [glslang](https://github.com/KhronosGroup/glslang) front end
  as GLSL ES 1.00 or 3.00. For ES 1.00 the Appendix A limits apply (no
  `while` loops, inductive `for` loops only, constant-index-expressions for
  uniform, varying, sampler and attribute arrays). A rejected shader never
  reaches the driver: it is given a one-line `#error` source instead, so
  `COMPILE_STATUS` is false and `getShaderInfoLog()` returns the validator's
  message; `getShaderSource()` returns the page's original text. glslang is
  therefore a build requirement for WebGL (`-Dglslang`); without it WebGL is
  not built rather than built unvalidated.
- **Buffer ranges are checked by the browser.** Every draw call is checked
  before it reaches the driver: each vertex attribute array the program
  reads must cover the vertices and instances drawn (instance divisors
  included, in WebGL 1 through `ANGLE_instanced_arrays` as well), the
  largest index in an element range is read from a copy of the index
  buffer, and in WebGL 2 every uniform block must have a bound buffer range
  at least its data size. A draw that would read past a buffer is an
  `INVALID_OPERATION` and is not issued.
- **Robust buffer access contexts.** In addition, the GL context is created
  with `EGL_EXT_create_context_robustness` (Linux and the BSDs) or
  `WGL_ARB_create_context_robustness` (Windows) and lose-context-on-reset,
  so out-of-range reads return defined values and a reset takes down only
  that context. On Linux and the BSDs a driver without it gets no WebGL
  context. On Windows, where AMD's OpenGL driver lacks the extension, an
  ordinary context is used and the checks above are what bound buffer
  reads; a GPU reset is then not confined to the WebGL context. macOS's CGL
  has no robustness extension.
- **No JS-heap out-of-bounds.** Every pixel-transfer entry point validates
  the caller-supplied `ArrayBufferView` against the exact number of bytes
  GL will touch — computed from width/height/depth, format, type and the
  live `PACK`/`UNPACK` pixel-store state. That byte count is computed with
  overflow-checked arithmetic, so hostile width/height/depth or `pixelStorei`
  (`UNPACK_ROW_LENGTH`, `UNPACK_IMAGE_HEIGHT`, `SKIP_*`) values can't wrap it
  to a small number that slips past the bounds check. `readPixels` into an
  undersized buffer is skipped (no write past the view); `texImage2D` /
  `texImage3D` / `texSubImage*` from an undersized array are skipped (no read
  past it).
- **One place for the arithmetic.** The byte counts above, the vertex
  attribute and index range checks of draw calls and the uniform buffer
  ranges are computed in `src/webgl_validate.c`, which takes every input as
  a parameter and calls neither GL nor QuickJS; `src/webgl.c` reads the GL
  state and passes it in, so the checks can be audited apart from the
  bridge to the driver.
- **No uninitialized GPU memory disclosure.** Every allocation a page can
  read back starts as zeros, so it cannot see stale VRAM: `bufferData(size)`
  and `texImage2D/3D(…, null)` upload zero-filled storage; `texStorage2D/3D`
  uploads zeros to every level, face and layer (in bands of at most 4 MiB)
  and accepts only the sized and compressed formats it knows how to fill;
  `renderbufferStorage[Multisample]` clears the new storage through a
  scratch framebuffer; and the canvas drawing buffer has its colour, depth
  and stencil cleared whenever it is allocated or resized.
- **Buffer-range checks on raw copies.** `bufferSubData` (JS → buffer) and
  `getBufferSubData` (buffer → JS, via `glMapBufferRange`) validate that
  `srcByteOffset + length` lands inside the bound buffer — offset
  non-negative, the add overflow-checked in 64-bit, the sum within
  `GL_BUFFER_SIZE` — before touching GPU memory. This doesn't trust the
  driver to reject an out-of-range map/copy, so a hostile offset can't be
  used to write past or read stale bytes beyond the buffer.
- **Index-buffer bounds on indexed draws.** `drawElements`,
  `drawElementsInstanced` and `drawRangeElements` validate that the index
  range (`offset + count × index-size`) fits inside the currently bound
  `ELEMENT_ARRAY_BUFFER`, with the multiply/add done in overflow-checked
  64-bit. A draw with no index buffer bound, a bad index type, or a range
  that runs off the end of the buffer is dropped instead of handed to the
  driver, so a hostile `count`/`offset` can't make the GPU read indices
  past the buffer. Negative `first`/`count`/`instanceCount` on any draw
  call are likewise rejected.
- **Memory-safe texture decoding.** Texture uploads from a DOM source
  (`<img>` / `<canvas>` / `ImageBitmap`) decode through the same
  Wuffs-first image path as the rest of the engine
  (`ns_image_decode_bytes`): Google's memory-safe Wuffs decoder handles
  PNG/GIF/BMP/JPEG, libwebp handles WebP and libavif AVIF; there is no
  GDK-Pixbuf fallback. The untrusted image bytes never touch a hand-rolled
  decoder before becoming texels. Raw typed-array uploads stay bounds-checked as above.
- **Shader source size cap.** `shaderSource` is bounded (4 MiB) and the
  source is handed to the driver with an explicit length, so an embedded
  NUL can't truncate the shader and a pathologically large string can't be
  used to exhaust memory in the driver's compiler.
- **Allocation + context caps.** A single buffer/texture upload is capped
  (1 GiB) and the number of simultaneous live contexts is capped (32) to
  bound memory and FD/context exhaustion. Canvas dimensions are clamped.
- **Reduced fingerprinting.** `getParameter(VENDOR)` and `RENDERER` return
  fixed compatibility strings, while `VERSION` and
  `SHADING_LANGUAGE_VERSION` return WebGL-style versions rather than the raw
  driver strings. `WEBGL_debug_renderer_info` is present for compatibility,
  but its unmasked vendor and renderer values are fixed strings rather than
  the host GPU's identity. The numeric capability limits that fingerprinting
  libraries probe — `MAX_TEXTURE_SIZE`,
  `MAX_VIEWPORT_DIMS`, `MAX_VERTEX_ATTRIBS`, the uniform/varying/texture-unit
  maxima, the WebGL 2 block and component limits, and the aliased
  line/point-size ranges — are clamped to fixed common values
  (`wgl_param_cap` in `src/webgl.c`), so high-end and exotic GPUs report the
  same numbers as the mainstream. `COMPRESSED_TEXTURE_FORMATS` lists only the
  formats of the compressed-texture extensions the page has enabled. Clamping
  only ever lowers a reported limit, so it never makes the
  driver promise capacity it does not have.
- **No JS-controlled stack write in `getParameter`.** An unrecognised
  `pname` falls through to `glGetIntegerv` into a fixed stack buffer; that
  buffer is sized with generous headroom (32 ints) so a caller-supplied
  enum that returns a multi-valued result can't write past it.
- **No raw GPU handles in JS.** Sync objects (`GLsync` pointers) are handed
  out as opaque session ids via an indirection table, not pointer values.

What is **not** done: there is no full GL command-stream validator (the
ANGLE model). Shaders are validated before compilation, and vertex, index
and uniform buffer ranges are checked at every draw (see above). Two
findings of the 2026-11-21 source review in that draw-call validation are
open: WebGL 2 index validation uses a stale copy of the element buffer, and
buffer sizes are tracked by GL name, so a deleted buffer still attached to a
vertex array keeps its old size.
Resources are initialised eagerly,
when they are allocated, rather than lazily on first use as ANGLE does.
Users who do not want pages to reach the native GL stack can disable WebGL
globally in Settings.

## Planned GPU process

WebGL runs GL in the renderer today, so the renderer's sandbox has to allow
the GPU device while WebGL or WebGPU is on. The plan is to move GL into a
separate GPU process: the renderer records its WebGL calls as commands in
shared memory, and the GPU process checks and replays them. The renderer's
seccomp and Landlock policy can then drop GPU access altogether.

`src/gpu_wire.c` is the command format for that, with no GL or JS
dependency:

- A **record** starts at a multiple of 16 bytes with a 16-byte header: the
  command type (`uint16_t`), two reserved bytes, the payload size
  (`uint32_t`, at most 64 MiB) and eight more reserved bytes. Every
  reserved byte must be zero.
- The **payload** is the command's fixed-size struct, followed, at the next
  multiple of 16 bytes, by its inline data. A struct refers to its data
  through `ns_gpu_wire_span` fields (`offset`, `size`, from the start of
  the payload). The writer zero-fills the header and all padding, so no
  stale memory of one process reaches the other.
- The **reader** treats every byte as hostile. A short header, a reserved
  byte that is not zero, an empty or oversized payload, or a record that
  runs past the end stops the reader for good. Structs are copied out of
  the payload, never read in place. A span is used only if it lies inside
  its payload, with overflow-safe arithmetic; an element span must hold
  exactly `count` elements at their natural alignment, a string span must
  end in a NUL, and a boolean byte must be 0 or 1.

The GPU process has to copy the records out of shared memory before it
decodes them, so that the renderer cannot change a struct or a span
between its check and its use.

## Limitations

- `texImage2D` from a DOM source decodes through the same surface path the
  2D canvas `drawImage` uses, so cross-origin restrictions and decode
  support match the rest of the engine.
- Context loss is only ever simulated: `webglcontextlost` /
  `webglcontextrestored` fire through `WEBGL_lose_context`, never because the
  driver lost the context.
- Antialiasing depends on the driver advertising `GL_MAX_SAMPLES > 1`.
- On Linux and the BSDs WebGL needs a driver that can create a
  robust-access context (`EGL_EXT_create_context_robustness`); Mesa's
  drivers, llvmpipe included, do. Windows uses an ordinary context when the
  driver lacks `WGL_ARB_create_context_robustness`, and macOS's CGL has no
  such extension; buffer ranges are checked by the browser on all three.
- WebGL 2 is not available on macOS (see [How it works](#how-it-works)).

These are deliberate: the goal is a small, readable bridge that runs the
common WebGL content, not a full conformance suite.

## Trying it

Open the page from a local server (or render it with `--headless`, which
also accepts file paths):

```sh
meson compile -C builddir
python3 -m http.server 8000 &
./builddir/src/gtk/nordstjernen http://localhost:8000/your-webgl-page.html
```

A minimal smoke test page is a hello-triangle: create a vertex + fragment
shader, link a program, upload three vertices, and call
`drawArrays(gl.TRIANGLES, 0, 3)`.

## Workers and `transferControlToOffscreen`

A WebGL context can be created on an `OffscreenCanvas` in a dedicated
worker. The context table and the "current context" cache in
`src/webgl.c` are per thread, so a worker's contexts live and die on the
worker's thread with their own GL context; the per-origin permission
table is shared behind a lock.

`canvas.transferControlToOffscreen()` creates an `ns_offscreen_link`
(`src/offscreen_link.c`) owned by the canvas element and returns an
`OffscreenCanvas` holding a reference to it. `postMessage` carries the
link's id; the receiving thread looks the link up and attaches it to a
new `OffscreenCanvas`. Whenever script on that thread draws, an idle
source copies the canvas (WebGL readback or 2D surface) and pushes the
copy into the link, which wakes the owning page to repaint; the painter
shows the latest frame scaled to the element's box. The element's own
`width`/`height` attributes are not changed by the worker resizing its
canvas.
