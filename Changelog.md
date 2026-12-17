Changelog:
==Significant changes in each release:

1.0.58-dev:
======
* SVG elements now expose their attributes the way the SVG DOM
  defines. `x`, `cx`, `r`, `width`, `refX` and the other lengths,
  numbers, integers, enumerations, angles, booleans and strings such
  as `clipPathUnits`, `orientAngle`, `stdDeviationX` and `className`
  return `SVGAnimated*` objects whose `baseVal` reads and writes the
  attribute and whose `animVal` follows SMIL animation. `SVGLength`
  converts between units, `SVGAngle`, `SVGNumber` and `SVGUnitTypes`
  exist, `createSVGLength()`, `createSVGAngle()` and `createSVGNumber()`
  work, and the `SVGFE*` filter element interfaces are available.
  Charting and animation libraries that read `el.x.baseVal.value` no
  longer get `undefined`.
* Calling `document.open()`, `write()` and `close()` on an iframe a
  second time now fires the iframe's `load` event again, as every
  browser does. Pages that rewrite one frame in turn and wait for its
  `onload` between steps no longer stall after the first rewrite.
* `attributeChangedCallback` receives the attribute's namespace as its
  fourth argument: `null` for a plain attribute and the namespace URI
  for one set or removed through the namespaced DOM methods. For a
  namespaced attribute the first argument is its local name, not its
  prefixed name.
* PDFs open and show their first page sooner. The PDF.js worker now
  starts while the viewer's own script is still loading, the visible page
  is drawn before its neighbours instead of alongside them, and a page's
  text and links are prepared while it is being painted. A page that
  scrolls out of range before it is finished is abandoned, so flicking
  through a long document no longer renders every page on the way.
  Sizing the page placeholders no longer lays the document out once per
  page, which took about 0.3 s for a 340-page file. After zooming, the
  old page image stays on screen, stretched, until the sharp one is
  ready. Measured headless on five test files, a document opens 40–47 %
  sooner and its first page is complete 13–49 % sooner.
* JavaScript that is minified onto one very long line compiles faster.
  Working out line and column numbers for each function scanned the
  source a byte at a time; it now runs about a third faster on PDF.js's
  own 1.3 MB worker script, which every PDF loads.
* An `OffscreenCanvas` that the page no longer uses is now freed. Its
  pixels and drawing state were kept until the tab navigated away, so a
  page that made scratch canvases in a loop grew without limit: 3000
  canvases of 256×256 took about 870 MB and now take about 310 MB, and
  the figure no longer rises with the count. The 2D context is also no
  longer held in a way the garbage collector could not see.
* Security hardening from Hüseyin Tunay Çelik. The private-network
  guard now also covers hosts reached directly because of `no_proxy`, and
  a proxy's own address is no longer recorded as a site's address. A
  response with several `Content-Encoding` stages can no longer expand
  without limit inside the decoder. Extension content scripts are started
  through a call the page cannot intercept, so a page that replaces
  `Function.prototype.call` no longer reaches the extension's API object.
  `<audio>` in a frame is checked against that frame's URL and
  Content-Security-Policy, and `upgrade-insecure-requests` now upgrades
  its URL instead of only allowing it. An `https` frame inside an `http`
  page can no longer open `ws://` WebSocket or `http://` EventSource
  connections. The Java shell hands only `http` and `https` media URLs to
  an external player, and the Android renderer keeps its framebuffer
  alive until its thread has stopped.
* Touchscreens now work as touch input. A finger on the page fires
  `touchstart`, `touchmove`, `touchend` and `touchcancel` with real
  `Touch` and `TouchList` objects for every finger that is down, and
  pointer events whose `pointerType` is `"touch"`. A tap is followed by
  the usual mouse events and `click` unless the page cancels the touch,
  and dragging a finger scrolls the page instead of selecting text. On a
  display with a touchscreen `navigator.maxTouchPoints` is 10,
  `ontouchstart` and its siblings exist on windows, documents and
  elements, and `(any-pointer: coarse)` matches; without one they stay
  as before. `new Touch(…)` works as well.
* `navigator.getBattery()` is gone, as in Firefox and Safari. It always
  answered a full, charging battery whatever the machine's state, and a
  real answer would give sites one more way to tell users apart.
* `screen.width` and `screen.height` now give the size of the monitor
  the window is on, on Linux and macOS too. They always said 1920×1080
  there, so pages that size themselves from the screen, and the
  `device-width` media queries, were wrong on every other display.
* `WebSocket` and `CloseEvent` now exist in workers (dedicated, shared
  and service). `new WebSocket()` there used to throw `ReferenceError`.
  Worker sockets deliver `open`, `message`, `error` and `close` on the
  worker's own thread and resolve relative URLs against the worker
  script. The handshake carries the worker owner's origin and cookies,
  also in blob workers and while `importScripts()` runs a script from
  another origin, and the mixed-content and `connect-src` checks use the
  same owner URL.
* A `<track default>` inside a `<video>` or `<audio>` that a script
  created with `document.createElement()` now loads its WebVTT file and
  fires `load`. The hook that watches for such tracks was being
  discarded, so they never loaded and cue parsing tests timed out.
* `getComputedStyle()` reports `transform-origin` and
  `perspective-origin` in pixels against the border box, as Chrome does,
  instead of an internal `translate(…)` form. An element that is not
  rendered keeps the percentages, and an inline box resolves against 0.
* The `text-decoration` shorthand now sets `text-decoration-thickness`
  and resets the style, colour and thickness it leaves out, so
  `text-decoration: underline` after `text-decoration-color: red` draws a
  plain underline. `getComputedStyle()` reports `text-decoration` as
  Chrome does, leaving out default parts, and `outline` as width, style,
  colour.
* `WebSocket` now behaves like the standard interface. Its attributes,
  `send()` and `close()` live on the prototype, so `instanceof
  WebSocket` and subclassing work, and the `on*` handlers start as
  `null`. A bad subprotocol, a duplicate one or an invalid URL throws
  `SyntaxError`, and the option bag with `protocols` is accepted.
  `bufferedAmount` grows on `send()` and drops once the data is written,
  unpaired surrogates in a sent string become U+FFFD, `close()` with no
  code reports 1005, and closing a socket that is still connecting ends
  it with an `error` and a `close` event.
* A page served as `application/xml` or `text/xml` whose root element is
  in the XHTML or SVG namespace now renders as a page, with its styles and
  scripts running, instead of showing as a source listing. Feeds such as RSS
  and Atom, other XML, and malformed XML keep the listing.
* `document.queryCommandIndeterm()` now exists and answers false, and
  `queryCommandValue()` answers a string instead of `undefined`, so editor
  scripts that refresh a toolbar no longer throw or compare against
  `undefined`. `execCommand()` now accepts `styleWithCSS`, `useCSS` and
  `defaultParagraphSeparator` while an editing host has focus, and
  `queryCommandState("styleWithCSS")` and
  `queryCommandValue("defaultParagraphSeparator")` report what was set for
  the document.
* The browser now starts on Linux kernels without Landlock (a kernel
  built without CONFIG_SECURITY_LANDLOCK, or without "landlock" in its
  lsm= boot parameter) instead of refusing to run. Web content is then
  confined by the seccomp syscall filter only, and the start page and
  the terminal show a warning that the filesystem sandbox is missing.
  NS_REQUIRE_SANDBOX=1 keeps the old refusal.
* Fixed pages with very long addresses sending their whole address as
  the Referer. When the referring page's address is longer than 4096
  bytes, the Referer header, and document.referrer in frames, now
  carries only the page's origin, as the Fetch standard requires and
  other browsers do.
* Page text on Linux and the BSDs follows the system fontconfig
  antialiasing settings. The engine forced grayscale antialiasing, so an
  `rgba` (subpixel) setting in /etc/fonts/conf.d was ignored and text
  looked softer than in other applications; text over an opaque
  background is now drawn with subpixel antialiasing when fontconfig
  asks for it. Text in translucent layers, canvases and headless output
  stays grayscale.
* A fontconfig rule that binds a family to the generic `serif` or
  `sans-serif` with a strong or same binding now wins over the built-in
  Times New Roman / Arial defaults (docs/Linux.md).
* `document.getAnimations()` now returns the running CSS and Web
  Animations again. It had been replaced by an empty stub, so scripts and
  tests that wait for all animations on the page to start or finish saw
  none and stalled.
* A canvas no longer stops drawing after a path, rectangle, text or
  transform call with NaN or Infinity. Such calls are now ignored as in
  other browsers, `getImageData`, `putImageData`, `createImageData` and
  the gradient factories throw a `TypeError`, and `setTransform` throws
  when given a wrong number of arguments. Before, one bad `translate`
  or `setTransform` left that canvas blank. `setTransform` and
  `Path2D.addPath` also accept a matrix dictionary with missing members,
  and `Path2D` arcs throw `IndexSizeError` for a negative radius.
* Fixed a crash that could hit a tab after hours of use. The page
  view's reference count was changed from its worker thread and from
  the main thread without atomic operations, so an update could be
  lost and the view freed while it was still on screen. The count is
  now atomic.
* `clip-path: path()` now clips boxes; it was parsed but painted
  unclipped. SVG elements also take `path()` and the basic shapes
  (`circle()`, `inset()`, `polygon()` ...), measured against their
  bounding box, so Google's sign-in button shows its "G" instead of a
  colour square.
* Fixed `min-height` on a wrapping flex container. A `display: flex;
  flex-wrap: wrap` box whose height came from `min-height` laid its
  lines out against the content height, so `align-items: center` or
  `align-content` left the content at the top instead of spreading it
  over the box. Quasar pages (`q-page flex flex-center`) are centred
  again.
* Events from a slotted node now pass through its slot and the shadow
  tree around it, so listeners on a `<slot>` or inside the shadow root
  run and `composedPath()` lists them. Reddit's cookie dialog, whose
  card takes its look from a listener on the dialog's slot, showed its
  buttons stacked and its corners square.
* Security: a renderer that reports ending on another site than the one
  it was asked to load is no longer trusted with that site for long. The
  next navigation starts a fresh renderer, and until then a stored
  "allow" for the camera is asked again instead of applied, since the
  shell cannot check the redirect the renderer claims to have followed.
  Capabilities that every site has by default, such as downloads and
  pop-ups, are not asked again.
* An SVG background image that has a `viewBox` but no `width` or
  `height` is now sized like `contain` when `background-size` is `auto`,
  as CSS requires. It was drawn at 300 by 150 pixels, so Bing's menu
  button showed a white block instead of three lines.
* Settings has a Network section with a proxy address and a "No proxy
  for" list, so a proxy no longer needs the command line, environment
  variables or the config file. The browser asks for confirmation in
  its own dialog before a proxy change is stored.
* Background images are placed on whole device pixels, as in Chrome. A
  centred icon in a box of odd size landed half a pixel off and its
  edges were smeared over two pixel rows.
* The "Cannot read that file" page on Linux now says why a local file
  under the home folder cannot be opened (the sandbox keeps pages away
  from personal files) and how to view it through a local web server,
  instead of blaming the account's permissions.
* Security: an image with `crossorigin="anonymous"` is now requested
  without cookies when it is cross-origin, and one fetched with cookies is
  never treated as an anonymous response. A credentialed image answered
  with `Access-Control-Allow-Origin: *` used to leave a canvas origin-clean,
  so its pixels could be read back.
* `<em>`, `<i>`, `<cite>`, `<dfn>`, `<b>`, `<strong>`, `<u>`, `<ins>`,
  `<s>` and `<del>` now take italics, bold, underline and line-through
  from their computed style only. Text styled `font-style: inherit` (or
  `all: revert` followed by `inherit`) under a parent without a set value
  stayed italic or bold, which made Reddit's post previews italic.
  `getComputedStyle` reports the UA underline and line-through for these
  elements.
* Security: `EventSource` parses a response body only once the stream has
  opened, so the body of a 3xx response that is not followed no longer
  reaches the page as message events without a CORS check.
* `Intl.NumberFormat` with `style: "unit"` keeps the unit under
  scientific, engineering and compact notation ("1E4 bits", "10KB"), and
  knows the English names of all 45 sanctioned units, singular and
  plural. Reddit tests for exactly this before formatting counts, and
  fell back to its own "4.4k" instead of "4.4K".
* Security: a `fetch()` or `XMLHttpRequest` in the default `same-origin`
  credentials mode no longer sends cookies after a redirect takes it to
  another origin. The redirected request used to carry the jar's cookies
  while the CORS check still treated it as uncredentialed, so a response
  with `Access-Control-Allow-Origin: *` was readable.
* `:host-context(X)` in a shadow tree's styles now matches only when the
  host or one of its ancestors matches X. It matched every host, so
  right-to-left and dark-theme rules applied everywhere: Reddit's search
  field put its placeholder at the right edge.
* An inline flex or grid container whose first item has no text, such as
  an icon button, now takes its baseline from the bottom of that item,
  looking into nested flex and grid items, as CSS Flexbox synthesizes
  it. It fell back to its own bottom edge, so a line holding a 32px icon
  button grew to 36px: every post on Reddit was 4px taller than in
  Chrome.
* `Element.animate()` no longer recomputes style for the whole document
  before it starts the animation. Reddit calls it for most components it
  hydrates, and these flushes took about 1.4 s of main-thread time in a
  9 s load of its home page. `getAnimations()` now orders script
  animations by creation across elements, not by a per-element counter.
* A `<video>` that has no video data yet takes its size from its poster,
  as HTML specifies, and the poster is loaded and drawn like an image even
  when the video has no source to play. It was 300x150 with the poster
  shrunk inside: Zoom's home page showed its "My Notes" video as a
  thumbnail.
* A broken image without alt text that has only one of `width` and
  `height` shows a 16px broken-image icon: inline it is 16x16, as a block
  or flex item it keeps its width and is 16px tall. With `alt=""` it is
  empty. It used to become a square of the one size it had.
* `getComputedStyle()` reports `min-width` and `min-height: auto` as
  `auto` for flex and grid items reached through `display: contents`
  parents, and as `0px` for a `display: contents` element itself. It
  looked only at the DOM parent.
* A `calc()` that comes out negative once `em`, `rem` or viewport units
  are known now computes to 0 on properties that cannot be negative, such
  as border widths, `min-*` and `max-*` sizes, `flex-basis`, `line-height`
  and `outline-width`. A negative border shifted the content out of its
  box, and a negative `max-width` was ignored.
* An empty block inside an inline element no longer widens the inline's
  `getBoundingClientRect()` to the full block width: empty fragments are
  left out of the union, as in Chrome.
* Security: a local page can no longer load a file outside its own
  directory through a symbolic link inside it. The check compared only
  the written paths; it now also compares the resolved ones.
* Security: the audio helper starts its output thread after the decoder
  sandbox is in place. On kernels where Landlock cannot be applied to
  threads that already run, that thread stayed outside it.
* Security: microphone capture loads SDL and reads its sample buffer
  under locks, so the page thread and the WebRTC media thread no longer
  race on them.
* Security: a Content Security Policy that forbids inline event handlers
  now also holds for `<div>` elements. An old script-side accessor
  shadowed the engine's `on…` properties on `<div>` and turned the
  attribute into a function without asking the policy, so `onclick` and
  the other handlers still ran there.
* Security: `fetch()` from a frame now decides which response headers
  the script may read from that frame's own origin. It used the top
  document's, so a cross-origin or sandboxed frame could read every
  header of a response from the top page's origin.
* Security: the text of a linked stylesheet is handed to script only
  when the sheet is same-origin with the document asking. A frame was
  compared against the top document, and a sandboxed frame counted as
  same-origin.
* Security: in a Content Security Policy, `script-src-elem` and
  `style-src-elem` no longer stand in for `script-src` and `style-src`
  where they do not apply. Inline event handlers, `eval()`, workers and
  `style` attributes now fall back to `script-src` / `style-src` and
  then `default-src`, so `default-src 'none'; script-src-elem
  'unsafe-inline'` no longer allows them.
* Security: Safe Browsing separates the host, path and query of an
  address before decoding percent-escapes. An escaped `/` in the user
  name part, as in `https://a%2f@host/`, made the check look up the
  wrong host.
* Security: when a site has too many cookies, those without `Secure`
  and `HttpOnly` are dropped first, and a page loaded over http can no
  longer push out a `Secure` cookie. Cookies handed over from a
  private-mode renderer are checked like newly set ones before they are
  stored.
* Security: `XMLHttpRequest` from a frame now sends its request as that
  frame's document, as `fetch()` does. It used the top document's URL, so
  the `Origin` header, CORS and same-site checks of a subframe's request
  were those of its parent.
* Security: the libav demuxer in the renderer refuses to open further
  files and is limited to Matroska/WebM, Ogg and MP4, as the audio helper
  already was. Media Source chunks reached it with every demuxer allowed.
* Security: the WebAuthn request sent to the browser window is written by
  the engine itself, so a page-defined `Object.prototype.toJSON` can no
  longer replace it.
* Security: `Intl` no longer crashes on a `cnr` locale tag with an
  extension or private-use part, such as `cnr-x-abcd`, and `sh` tags no
  longer take a script from inside an extension.
* Security: a basic-shape `clip-path` on an SVG element counts against
  the SVG node budget, so nested `<g>` and `<use>` elements cannot make
  its bounding-box pass run for minutes.
* Security: SVG images decode on the main thread again and the SVG paint
  callbacks are per thread, so a background image decode cannot race with
  painting.
* Security: `about:start` and `about:nordstjernen` fill their templates
  in one pass, so a page title or URL holding a placeholder name is no
  longer expanded into markup.
* Security: turning a plug-in back on from Settings now asks for
  confirmation in the browser window, as installing and removing one
  already did. Before, the settings renderer could switch a turned-off
  plug-in on without the user seeing a dialog, which went against the
  rule that every non-cosmetic settings change is confirmed. Turning a
  plug-in off still happens at once.
* Escapes inside `url()` are decoded as CSS requires: `\00003c` is `<`.
  Only the backslash was dropped, so data URLs written with hex escapes
  failed to decode and their images were missing, such as the icons on
  Google's cookie consent page. `@import` and `@font-face` URLs are
  decoded the same way.
* Security: on Linux the renderer's system call filter no longer allows
  inotify or reading extended attributes. Landlock does not cover
  either, so a compromised renderer could watch a folder it cannot open,
  such as Downloads, for the names of new files, and read the source
  address the browser stores on every finished download in the
  `user.xdg.origin.url` attribute.
* `::slotted()` after a selector for its slot, such as
  `.base ::slotted(.col)` or `slot[name=side]::slotted(*)`, now matches
  the elements assigned to slots that selector picks out. The part
  before `::slotted` was applied to the slotted element's own ancestors,
  so such rules never matched: Microsoft's home page laid out its
  columns at content width.
* `Accept-Language`, `navigator.languages` and the default `Intl` locale
  come from one list built the way Chrome does it, on every platform:
  the primary locale is resolved to the UI locale Chrome would use
  (`de_AT` and `de` both give `de`, `en_AU` gives `en-GB`, `es_MX` gives
  `es-419`, `zh_HK` gives `zh-TW`) and that locale's Chrome list is sent,
  with `q` values dropping by 0.1 per position. A language Chrome has no
  UI locale for gets `<locale>,<language>,en-US,en`. The primary locale is
  the first non-C/POSIX entry of the locale environment on Linux, the
  first preferred language of the system settings on macOS (so an app
  started from the Dock no longer always sends `en-US`; `LC_ALL`, when
  set, takes precedence as on Linux), and the user locale on Windows.
* A shadow tree with two slots of the same name now renders the assigned
  elements only in the first one, and the others show their fallback
  content, as the DOM standard assigns them. The elements were drawn in
  every such slot: Microsoft's home page showed each tab twice.
* Security: a tab always gets a fresh renderer when it enters or leaves
  `about:settings` and `about:config`, also while a download is running
  or when the old renderer does not hand over its state. Before, such a
  load stayed in the web page's renderer, which then counted as the
  settings page. Opening Settings or Plug-ins from the menu while the tab
  is downloading uses a new tab, so the download goes on.
* A module script URL is fetched and evaluated once per document, as
  the module map requires. Each `<script type="module" src>` with the
  same URL ran the module again: Microsoft's home page has 226 module
  script tags for 32 URLs.
* Cookies: a cookie set while the store is being written to disk is no
  longer missing from a page that loads its cookies at that moment, and
  clearing cookies during such a write cannot bring them back. A `Max-Age`
  too large for a 64-bit time no longer expires the cookie at once;
  lifetimes are capped at 400 days, as RFC 6265bis asks.
* Security: WebRTC peer connections can only be used by the frame that
  created them, and closing one no longer leaves libdatachannel callbacks
  or send threads with a freed connection, also when it is closed from
  its own event handler or still has channels the page never took.
* `::part()` rules from outside a shadow tree now beat the tree's own
  rules for the part element whatever their specificity, and the tree's
  `!important` rules beat outside `!important` ones.
* Rules from outside a shadow tree now beat its `:host` and `::slotted()`
  rules for the same element whatever their specificity, and an inner
  `!important` beats an outer one, as the CSS cascade orders shadow
  contexts. Specificity decided before: an outer `x-el { color: green }`
  lost to the component's `:host { color: red }`, and Reddit's search
  chip took its selected colour.
* Audio: the sound device follows the sample rate of what is playing
  instead of always running at 44.1 kHz, so hi-res music reaches the
  sound system at its own rate and 48 kHz video is no longer resampled
  twice.
* Build: the audio helper's sandboxing and sound-device handling are
  chosen per platform at build time, one source file per strategy, so the
  helper's main code no longer carries platform `#ifdef`s and each
  platform's process layout can be read and changed in one place.
* Media: music services that stream through Media Source Extensions play
  reliably. Resuming a track no longer pins the renderer at full CPU, and
  long hi-res tracks keep playing when the page frees already-played audio
  to make room for more.
* Images no longer load from `data-src`, `data-original`, `data-lazy-src`,
  `data-srcset` or `data-lazy-srcset`. These belong to lazy-loading
  scripts, which copy them into `src` when an image comes into view;
  reading them ahead of the script loaded images the page did not ask
  for, gave empty placeholders a size, and preferred `data-src` over a
  real `src`.
* `box-sizing: border-box` now applies to the `width`, `height`,
  `min-height` and `max-height` of images, canvases, videos and inline
  SVG. Their padding and border were added on top, so an avatar with a
  border or a padded logo came out larger than in other browsers.
* Profiling: the engine carries trace spans with named integer fields.
  `src/ns_trace.h` defines BEGIN/END/MARK macros per category (render, js,
  net, media) shaped to fit the platform tracers; on
  Linux with `sys/sdt.h` (`-Dusdt`, auto) they become USDT probes that
  perf attaches to in every browser process at once, with
  arguments computed only while a tracer listens, and elsewhere they compile
  to nothing. The first span replaces the `NS_PROFILE` restyle print in
  `ns_engine_restyle`, which read the clock on every restyle even when
  untraced. The Linux page also shows perf's function probes,
  which record any function's arguments, strings included, with no code
  change.
  `docs/Profiling.md` describes an investigation run by a coding agent on
  a single-user developer machine for every platform, and how to add a
  span; `docs/Profiling-Linux.md` gives the Linux commands, where a person
  gives perf its capabilities once, as root, and the agent then records
  and analyses trace spans on its own, adding CPU samples once the
  question is why a phase is slow.
* Profiling on Windows: the trace spans become TraceLogging events on ETW
  from a provider named `Nordstjernen`, one keyword per category, so WPR,
  WPA and `tracerpt` decode them by name. mingw-w64 has no TraceLogging
  header, so `src/ns_trace_tracelogging.h` builds the event metadata at
  compile time and writes the events through `EventWriteTransfer`.
  `docs/Profiling-Windows.md` has the commands: once the person has added
  the user to Performance Log Users, the agent records the spans with
  `logman` and reads them through `tracerpt`, without administrator
  rights. CPU samples need WPR as administrator and a build with PDB
  symbols, so they stay with the person and WPA for now.
* WebRTC: remote video shows up in Google Meet calls. `getStats()` now
  names the `ssrc`, `mid` and `trackIdentifier` of every RTP stream (Meet
  treated a stream without an `ssrc` as never received), a remote slot
  fires `track` again each time it starts receiving and mutes when it
  stops, tracks of one remote stream share a `MediaStream`, clones of a
  remote track carry its video, and a receive slot that is handed a new
  sender starts from a clean key frame.
* A `<video>` playing a camera or call stream gets its frames, size and
  `loadedmetadata` while it is `display: none`, so a page that reveals
  the element only once it has data no longer waits forever.
* `HTMLMediaElement.requestPictureInPicture` is a writable method, as
  WebIDL operations are; assigning to it used to throw in strict mode.
* WebRTC: calls carry video. The camera is encoded as VP8 with the
  system libvpx and sent over RTP; remote VP8 video is reassembled,
  decoded and painted in the `<video>` that holds the remote track, with
  key-frame requests on loss and video entries in `getStats()`. libvpx
  is optional: without it calls carry audio only.
* Camera and remote video show in a `<video>` whatever stream object
  carries the track: `new MediaStream([track])`, a clone, or a stream
  that gets its track after it was assigned to `srcObject`. Only the
  stream `getUserMedia` itself returned used to work. Such a video now
  reports the real `videoWidth` and `videoHeight`, reaches `readyState`
  4 and fires `loadedmetadata`, `canplay` and `resize` from its frames.
* WebRTC: calls carry audio. The microphone is encoded as Opus and sent
  over RTP, and each remote participant is decoded and played through
  its own SDL stream, with loss concealment and `inbound-rtp` /
  `outbound-rtp` statistics in `getStats()`. In Google Meet the
  microphone stays on and two participants hear each other. WebRTC now
  needs the system libopus next to libdatachannel.
* `MediaStreamTrack.clone()` returns a track that holds the capture
  device itself. A clone used to share nothing with the device, so a
  page that cloned the microphone track and stopped the original (Google
  Meet does) lost the microphone.
* Media devices: `getUserMedia({video})` captures the webcam on Windows
  and macOS, through SDL's camera API; capture was Linux-only (V4L2).
  `enumerateDevices()` lists microphones and speakers as well as
  cameras, with labels once the site has been granted access, so a
  conferencing page no longer reports "Microphone not found" and
  "Speaker not found".
* WebRTC: `RTCPeerConnection` is real. Offer/answer negotiation, trickle
  ICE with STUN and TURN, DTLS and SCTP data channels (text and binary,
  reliable or not, negotiated ids) run over the external libdatachannel
  library, with audio and video sections negotiated as Opus and VP8.
  Google Meet now reaches its lobby and joins a call instead of failing
  with "we encountered a problem joining this video call". The library is
  optional and auto-detected (`-Dwebrtc`, `-Ddatachannel_root`); a build
  without it keeps the inert placeholder. See `docs/webrtc.md`.
* HTTPS-First: a site that does not answer over HTTPS opens over plain
  HTTP directly, as in Firefox. The "This site does not support a secure
  connection" warning page is gone, so sites such as
  `http://acid3.acidtests.org/` open without a prompt.
* Safe Browsing: the warning page's "Visit this unsafe site" and "Back
  to safety" buttons work again in the browser window. The window had
  refused both links since it began validating the addresses a page
  may navigate to, so a click did nothing.
* Secure contexts: pages and workers served over plain HTTP from
  `localhost`, `*.localhost` or a loopback address are secure contexts,
  as the Secure Contexts specification describes; `isSecureContext` was
  true only for `https:` pages.
* Navigator: `hardwareConcurrency` counts every online CPU core (it
  reported only the performance cores on Apple silicon), and
  `deviceMemory` reports the physical memory rounded to the nearest
  power of two and capped at 8 GiB, as the Device Memory specification
  describes, instead of a fixed 4.
* Storage: the per-origin quota that `navigator.storage.estimate()`
  reports and IndexedDB enforces is 60% of the size of the disk holding
  the profile, as in other browsers, instead of a fixed 1 GiB. Private
  windows keep the 1 GiB limit.
* Build: on Alpine, `scripts/ensure-rust.sh` installs Rust 1.100 from the
  Alpine 3.25 release instead of edge. Edge's `rust` now links an LLVM
  built against libxml2 2.15, which cannot be installed next to the
  libxml2 2.13 that Alpine 3.24's FFmpeg, GStreamer and Wayland
  packages need, so the musl CI job stopped before building.

1.0.57:
======
* docs: `docs/engine-protocol.md` lists the `/visibility` and
  `/ext-action` requests, the introduction of `docs/extensions.md`
  describes what the extension support covers today, and a removed
  message name is gone from `docs/HTML-compatibility.md`.
* docs: `docs/CSS-compatibility.md` and `docs/HTML-compatibility.md` were
  checked against the source and a headless probe. Corrected rows include
  scroll-driven animations and `animation-composition` (implemented),
  container `style()` queries and `:state()` (not implemented), selector
  serialization and constructed stylesheets in the CSSOM, top-level XHTML
  parsing and XML entities, per-frame realms for `postMessage`, the
  DevTools tabs and `marquee`. The HTML tally is now 145 implemented,
  31 partial.
* docs: the README line counts are current, and the docs index lists the
  two full WPT runs through wptrunner. Removed `docs/Ubuntu.md`, which
  described a snap recipe that was never written, and the three November
  full-run WPT reports that the December ones supersede.
* docs: removed the per-run WPT snapshots in `docs/wpt-runs/` (June and
  July 2026); `scripts/wpt-score.sh` no longer writes them, and
  `docs/wpt-subtests.tsv` remains the per-subtest record.
* Workers: when a worker that created an `OffscreenCanvas` exits, the
  canvas's node is freed on the worker's thread. That free no longer walks
  the page thread's video caches and WebGPU canvas table: both are now
  per-thread, as the WebGL and SMIL tables already were, so the worker can
  no longer read them while the page thread is resizing them.
* Private windows: the cookies of a tab survive the switch to another
  site's renderer process. Each private renderer keeps its cookies in
  memory, and the renderer that took over after a site switch started
  with an empty jar, so a navigation that left a site through a redirect
  and came back (a sign-in that syncs cookies across domains, for
  example) arrived without its session cookies. The leaving renderer
  now hands its jar to the next one together with the referrer and form
  data it already passes on; outside private mode it writes its pending
  cookies to disk first, so the next renderer reads them. The hand-over
  carries at most about 4 MiB of cookies, most recently used first, keeps
  cookie bytes that are not UTF-8 as they are, and an emptied jar is
  handed over as empty, so a renderer resumed after "Remove all cookies"
  drops them too.
* JavaScript: correct Window event handler and factory property descriptors,
  expose WebGLContextEvent, and remove obsolete compatibility globals.
* Images: semi-transparent pixels of still PNG, GIF, BMP and WebP images
  (lossless and lossy) are premultiplied with rounding. A canvas exported
  with `toDataURL()` and drawn back from an `Image` now reads back the
  same pixels through `getImageData()`; before, antialiased edges came
  back one level darker. Frames of animated images are unchanged.
* Performance: `first-paint` and `first-contentful-paint` entries carry
  the time the renderer presented the document's first frame that paints
  more than the default background and its first frame with text, an
  image, an SVG, a canvas or a video; the content of iframes does not
  count for the parent. They are delivered to `PerformanceObserver`s for
  `paint`, including buffered ones. They were fixed at 60 and 65 ms and
  never reached observers.
* Layout: a preserved newline at the end of an inline run no longer adds
  an extra empty line to code blocks and other preformatted text.
* Fonts: apply `@font-face` `size-adjust` to the selected face's glyphs
  and metrics without changing the element's computed font size.
* Tables: honor border-box cell widths when sizing columns in fixed layout.
* Layout: out-of-flow placeholders no longer shrink lines with text.
* GTK on macOS: use Cairo when the main display has only software OpenGL.
* Layout: the content of a closed `<details>` has geometry once a script
  asks for it (`getBoundingClientRect`, `offsetTop` and the like), as a
  `content-visibility: hidden` slot. Until a page asks, closed disclosures
  build no boxes, and concealed content stays out of lazy image loading,
  video discovery, `IntersectionObserver`, find-in-page and text dumps.
* Settling: a chain of animation frame callbacks keeps a page load
  settling for up to ten frames, so content inserted a few frames after
  load is part of the first render. A loop that re-arms itself forever
  stops holding the load after those frames.
* WebGL: `WEBGL_debug_renderer_info` reports the vendor and renderer of
  the active graphics backend instead of fixed strings.
* Layout: grid column sizing skips intrinsic width measurements that
  cannot affect the resolved track sizes.
* Layout: block children in CSS columns keep their collapsed sibling
  margins within each column instead of being packed edge to edge.
* Web compatibility: remove the obsolete `navigator.taintEnabled` and
  `-moz-appearance` aliases. Standard and WebKit-prefixed `appearance`
  remain supported.
* Web compatibility: desktop browsers without touch support reject the
  legacy `document.createEvent("TouchEvent")` call.
* User-Agent Client Hints: report the numeric Nordstjernen build version
  without prerelease labels in `uaFullVersion` and `fullVersionList`.
* CSS: invalidate styles once per document when restoring large batches
  of nodes after parser-blocking scripts.
* Text layout: only shape font metric sample text when approximate
  character or digit widths are needed.
* Paint square border joins on tables with collapsed borders.
* Reuse decoded pixels when painting unfiltered images and video frames.
* Use primary font metrics for normal line height instead of measuring fallback text.
* Use the primary font's metrics for the line strut around inline atomic boxes.
* Honor explicit single-weight @font-face descriptors for variable fonts.
* In quirks mode, size image-only lines without a text strut.
* Preserve fixed-position stacking when root overflow applies to the viewport.
* Visit only inherited properties when filling in missing values during the CSS cascade.
* Skip relational-selector ancestor and sibling scans for unrelated DOM mutations.
* Desktop renderer: run page tasks independently of host frame ticks;
  hidden GTK views run animation frame callbacks at a reduced cadence.
* JavaScript: a module import no longer reads freed memory when the page
  changes its URL with `history.replaceState` while the module is being
  fetched. The loader checked CORS against that freed URL, so x.com's
  transaction-id module failed with "cross-origin module ... is not shared
  with this document" and the site sent the error text in its
  `x-client-transaction-id` header (#1460).
* GTK shell: a page view holds its own references to its scroll
  adjustments and scrollbars, so a render result that arrives while the
  view is being torn down no longer touches freed objects and prints
  `Gtk-CRITICAL` assertions about `GtkAdjustment` and `GtkWidget` (#1534).
* Linux: with `gsk_renderer = auto`, the browser checks before starting
  GTK whether the GPU driver can create an OpenGL ES 3.0 or OpenGL 3.3
  context, which GTK's GPU renderers need. When it cannot (older GPUs such
  as Intel Ironlake), the software (cairo) renderer is used from the start
  and GDK's own OpenGL setup is switched off (`GDK_DISABLE=gl`). Startup no
  longer hangs long enough for the desktop to report "not responding", and
  GTK's "Unable to create a GL context" warning is gone (#1534).
* Windows packaging: `scripts/pack-windows.sh` takes the bundle's DLLs
  from the folder named by `NS_DLL_DIR` before MSYS2's, so a local Store
  package can ship the LGPL FFmpeg from `scripts/build-ffmpeg-lgpl.sh`
  without overwriting the GPL FFmpeg that MSYS2 installs.
* CI: the Android and Java builds use Gradle 9.9.4, in the wrapper and
  in the workflows that pin it.
* README: checked against the source again. The WPT row now cites the
  10 December wptrunner run over all 73,879 tests; the feature list adds
  Trusted Types, Speculation Rules, CSS Typed OM, `@starting-style`,
  `@counter-style` and line-break glyph reuse, and states where AVIF and
  JPEG XL are not decoded and when MSE steers sites to H.264. openSUSE and
  PyPI join the download table.

1.0.56:
======
* CSP: `importScripts()` in a worker and module import prefetches are no
  longer treated as parser-inserted. Under a `script-src` with
  `'strict-dynamic'`, as YouTube's service worker is served, every
  `importScripts()` was refused with "blocked by Content-Security-Policy
  script-src"; CSP3 lets `'strict-dynamic'` allow such loads.
* Console: "Blocked scripts in sandboxed iframe" appears only when a
  sandboxed frame really had scripts to block, says how many, and names a
  srcdoc or about:blank frame as such instead of by its parent's URL.
* CI: the nightly WPT workflow no longer publishes its results as the
  `wpt-nightly` GitHub release. The gzipped reports are kept as the run's
  `wptreport-all` artifact, and the score stays in the run summary.
* docs/wpt-full-report-2026-12-10.md: a second full wptrunner run over
  all 73,879 tests, scoring 36,508 (49.4 %), with 25 crashes against 66
  and reftests now at 800 x 600. It records the renderer's memory during
  the run and the QuickJS leak sweep, and lists the fixes they led to.
* The WebDriver window rect is now the outer window, the viewport plus the
  same 16 x 95 pixels of browser frame that window.outerWidth and
  outerHeight report. WPT's runner sizes the window to 800 + (outerWidth -
  innerWidth) wide, so every reftest used to render in an 816 x 695
  viewport instead of 800 x 600.
* WebDriver's Take Element Screenshot now clips the element to the
  viewport, as the specification asks. A 32768 x 32768 pixel element made
  the renderer allocate 3.5 GB and the command time out.
* A NodeIterator kept its root and reference node out of sight of the
  garbage collector, so an iterator still reachable when its page closed
  (stored on window, for example) pinned the whole page's JS heap.
* IndexedDB cursors no longer copy every value in their range when they
  open. Each cursor read and decoded the whole range up front, so 100
  cursors over a 10 MB store took 900 MB; a cursor now lists only keys and
  reads a record's value when it reaches it. count(), getKey(),
  getAllKeys(), delete() and unique-index checks skip the values as well.
* Reading a Response or Request body built from a ReadableStream now
  rejects with a TypeError when the stream yields a chunk that is not a
  Uint8Array, and cancels the stream. Every chunk used to be converted with
  new Uint8Array(chunk), so a stream of plain objects was read forever and
  grew the renderer to 1.8 GB.
* A SourceBuffer now holds at most 12 MB of audio or 150 MB of video and
  then throws QuotaExceededError (the QuotaExceededError class, with null
  quota and requested). The old 256 MB cap applied to every buffer, so a
  page that appended until refused took 370 MB.
* Frames no longer reload forever, which left 19 WPT pages stuck in
  readyState "interactive" and reported as crashes. Navigating a srcdoc
  frame by location, link target or form now loads the new URL instead of
  the srcdoc again. A document written into a frame with document.open,
  write and close replaces the frame's src, runs its own scripts, and
  erases the old document's event handlers, so an onload that rewrites
  the frame no longer loops. A frame's later reloads no longer hold back
  its parent's load event.
* form.elements, FormData, form validation and form reset now find a
  form's controls inside a frame. They looked from the top document, so a
  form in a frame had no controls and submitted nothing.
* A synchronous XMLHttpRequest aborted from its own readystatechange
  handler no longer blocks the page for 60 seconds.
* An animation of color toward currentColor no longer spins the renderer
  at 100% CPU; currentColor there means the parent's color.
* The WebDriver server answers GET /status, /window and /window/handles
  from a snapshot taken between commands, so a command that waits for a
  slow page no longer makes the browser look dead to its client.
* document.write called several times from one script inside an element
  now writes its output in order. Each write used to be inserted straight
  after the script element, ahead of the earlier writes, so a loop writing
  rows 0 to 19 showed them 19 to 0. Writes now continue after what the
  same script wrote last, including after markup written by a script that
  an earlier write inserted.
* Each tab's shared tile buffer on Windows is now committed only as the
  renderer fills it, instead of charging the full window-sized buffer (81 MB
  on a 4K screen) to system commit when the tab opens: a blank tab commits
  3 MB, Wikipedia about 53 MB. Both processes commit a range before touching
  it, so a renderer that points the window process at an unwritten range
  gets zeros instead of crashing it, and one update may read at most the
  buffer's size in total, so a renderer cannot make the window process copy
  the same range over and over.
* More memory leaks fixed. A WebAssembly instance holding a JavaScript
  object as an externref (passed to an exported function or stored in a
  table) formed a cycle the garbage collector could not see, through the
  object's realm back to the instance, so the whole page's JS heap
  (about 2.5 MB) was never freed. Every MediaQueryList created by
  matchMedia() leaked when its page closed. The compat_mode setting's
  string was never freed at shutdown.
* Positioned elements inside a scrolled box no longer drift away from the
  rest of its content on scaled displays. On a 150% display, icons and button
  labels in a scrolled dialog (YouTube's cookie consent box in a small window,
  for example) moved 1.5 times as far as the text around them, leaving the
  buttons blank. The scroll offset handed to them was a distance in device
  pixels but was applied in CSS pixels, so the display scale counted twice.
* Fewer memory leaks in the JavaScript engine. Every page leaked JS memory
  when it closed: about 800 blocks on a plain test page, more on
  script-heavy sites.
  Freeing an empty buffer through the engine's allocator allocated a
  block instead, so each regular expression with a character class
  (`[a-z]`, `\d`) leaked one or two blocks. MutationObserver,
  IntersectionObserver and PerformanceObserver objects still observing when
  a page closed were never released, keeping their callbacks, closures and
  target elements alive. The cycle collector now sees an observer's
  callback, so an observer whose callback refers back to it can be
  reclaimed. The HTMLDocument prototype was referenced twice, and one
  reference was never freed, in every page and iframe.
* The crash watchdog is gone. The browser no longer runs a second process
  that restarted it after a crash or a hang. As in Chrome and Firefox, the
  window process is the top of the process tree: it restarts a crashed
  tab's renderer itself, and nothing restarts it. The next launch after a
  crash opens the start page as usual, or the address given on the command
  line, and shows a short note that the browser crashed the last time it
  ran, translated in all 39 UI catalogues. Tabs are no longer reopened, so a page that takes the browser down
  cannot do it again on every launch; the watchdog restarted into it up to
  five times a minute without end. Each running browser holds a lock on a
  running-<id> file in the configuration directory and deletes it when it
  exits normally, so a file whose lock is free was left by a crash. The
  browser no longer writes its open tabs to session.db every second, and
  the next launch deletes that file. The nordstjernen-watchdog program, the
  --watchdog and --no-watchdog options, NS_NO_WATCHDOG and the
  watchdog_enabled setting are gone, and an old setting in nordstjernen.conf
  is ignored.
* Pages use less memory. Elements that match the same CSS rules now share
  one computed style instead of each holding a 3 KB copy of it; an element
  gets its own copy only when an animation, a transition or a script
  changes its style. On the English Wikipedia article for Dune the
  renderer drops from about 213 MB to 140 MB, and restyling no longer
  copies about 16,000 styles. Absolutely positioned elements whose style
  is shared now keep their specified inline display, which the copies lost.
* Pages show sooner. A load no longer waits three 16 ms ticks after the
  page goes quiet before its first frame: once ready work is drained and
  nothing is animating, the frame goes out at once (a reload's page build
  drops from about 75 ms to 25 ms). Pages no longer build an extension
  realm when no extension is installed. On Windows a new renderer is ready
  in about half the time: the Media Foundation decoder probe runs on a
  background thread instead of holding up start-up for about 60 ms, and
  fontconfig initialises alongside the rest of start-up.
* Text: web-text-lib takes the line-wrapping work of Pango 1.59.0. A
  wrapped item reuses the glyphs already shaped for the whole item where
  HarfBuzz says a cut is safe, and reshapes only the edges of a fragment
  where it is not; reuse is limited to Latin, Greek, Cyrillic and Hebrew.
  HarfBuzz's glyph lookups and advances are answered in batches, and
  attributes are applied to a layout's runs in one pass. Layout is
  unchanged: `NS_PANGO_SHAPE_CACHE=verify` now also reshapes every reused
  fragment and warns on a difference, and `NS_PANGO_SHAPE_CACHE=0` turns
  reuse off. Ported from Northstar.
* Text: double and wavy underlines, overlines and `::first-line`
  underlines now follow `text-decoration-skip-ink` too, using Pango
  1.59.0's skip-ink; solid underlines already did. `auto` keeps CJK text
  continuous.
* CI: the Android and Java workflows build with Gradle 9.9.3, the version
  the Gradle wrapper already names, instead of 9.8.2.
* `about:mozilla` shows quotes from Frank Herbert's *Dune* in white on the
  same dark red background: the opening of the Litany Against Fear, the
  Orange Catholic Bible's "Thou shalt not make a machine in the likeness
  of a human mind", and "The mystery of life isn't a problem to solve,
  but a reality to experience". It opens on one at random, fades to the
  next every ten seconds, and moves on when clicked.
* `window.performance` is a getter on the window, as Web IDL defines it,
  instead of a plain data property, and remains replaceable by
  assignment. It works on an iframe's window from the parent too.
  `Performance.prototype` is no longer writable, and
  `performance.toJSON()` throws a TypeError when called on another
  object. `hr-time/idlharness.any.html` goes from 27 to 30 of 31.
* Highlight API: the internal `__ns_set_highlights` hook is removed from
  the page's global object once the polyfill has taken it, as the view
  transition and compression hooks already were.
* Security: an SVG can no longer stall the renderer by pointing thousands
  of elements at one `<mask>`. Each masked element rendered the mask into
  two surfaces as large as the drawing; the mask surfaces of one render
  now share a budget of 16 full-size surfaces, and elements past it are
  drawn without their mask. 3000 masked elements went from 13 seconds to
  3.
* Web fonts are rendered from memory instead of from a converted copy in
  `~/.cache/nordstjernen/webfonts/`. One Nordstjernen process exiting
  emptied that shared folder and broke the web fonts of every other open
  window (#1496). Private windows no longer write fonts to disk, and
  installing a font is about 2.5 times faster. A font file that several
  `@font-face` rules share, such as one variable font declared for each
  weight, is decoded and scanned once instead of once per rule. Builds
  without web-text-lib keep the file path.
* Media: media events now let a page manage an `<audio>` element it
  never inserts into the document, as web music players do with Media
  Source streams. `play()`, `pause()` and seeking take effect on such an
  element, `currentTime` and `timeupdate` follow the audio as it plays,
  `seeking` and `seeked` fire after the seek as the HTML standard
  specifies rather than inside the `currentTime` assignment, and `ended`
  fires when the stream has played out, so players move on to the next
  track.
* An image blocked by Content-Security-Policy fires its `error` event and
  the page finishes loading, where it hung before: the image's load/error
  callback ran as an idle source, which the document's load check starved
  while it waited for that very image. It now runs as a timeout on the
  page's own main context (43 of the 66 web-platform-tests crashes).
* The nightly WPT workflow puts the wpt.fyi-style score at the top of the
  run summary, in an annotation on the run page and in the `wpt-nightly`
  release title, with a table of the areas that lose the most tests.
* docs/wpt-full-report-2026-12-08.md: the first full web-platform-tests
  run through WPT's own runner, with reftests, crashtests and WebDriver
  tests: 49.4 % over 73,879 tests.
* Linux: the renderer sandbox also lets fonts installed in the legacy
  `~/.fonts` directory load, which fontconfig still reads by default.
* A nightly CI workflow runs the whole web-platform-tests suite through
  WPT's own runner, publishes the reports on the `wpt-nightly` release
  and uploads them to wpt.fyi once credentials are set (docs/wpt.md).
* WebDriver: a `POST` without a `Content-Type` header is accepted, as
  geckodriver does, so the web-platform-tests WebDriver client (and
  wptrunner) can open a session. Form, multipart and plain-text bodies
  and requests with an `Origin` header are still refused.
* HTTPS-First leaves a URL with an explicit non-default port, such as
  `http://example.test:8000/`, on plain HTTP, as the HTTPS-First modes
  of other browsers do: a server rarely speaks TLS on the same port.
* WebDriver: strings containing U+0000 pass through requests and
  script results intact instead of failing the command.
* Security: a page's renderer can navigate its tab, or open a new one,
  only to http(s), `data:`, `blob:` and `about:blank` addresses. It can
  open `file:` addresses only from a `file:` page, and internal `about:`
  pages only from another internal page, so a web page can no longer
  open `about:settings` or local files. A module script that redirects
  is checked again against the page's Content Security Policy and
  mixed-content rules at its final address, and a redirect of a worker,
  frame, plug-in or media request is checked against that kind's CSP
  directive rather than `connect-src`.
* Security: an `EventSource` follows a cross-origin redirect only when
  the redirect response passes CORS, and after a cross-origin hop it
  sends `Origin: null`, as fetch does. Ports passed with `postMessage`
  are created in the sender's realm and moved to the receiver's when the
  message arrives, so the sender never touches objects of the other
  realm, and cloned message data no longer runs `Object.prototype`
  setters. A freed `<canvas>` detaches from its WebGL or WebGPU context,
  a `<br>` removed from editable text leaves the id and class indexes,
  and WebGL `ImageData` uploads check their size before allocating.
* Security: memory-safety fixes. A 4 GiB WebAssembly memory is refused
  instead of receiving a tiny block, and a shared WebAssembly memory grows
  in place rather than moving under other workers. An `animationend` or
  `transitionend` listener that removes another animated node no longer
  leaves a freed node in the pending events. Extension header rules are
  copied into each request, so a ruleset retired during a long download
  is no longer read after it is freed. Tab session storage is read under
  its lock when the session is saved. The regular-expression compiler
  stops cleanly when it runs out of memory, and `Intl.Collator` grows its
  buffer safely for long German and Turkish strings.
* Extensions: a second extension declaring an id that is already loaded
  is skipped with a warning. Both got the same origin and storage
  directory, so one could read the other's stored data and pages.
* Security: two frames of the same origin under different top-level sites
  no longer share one in-flight request or preloaded response. Cookies
  are partitioned by the top-level site, but the request key was not, so
  in single-process mode one frame could be handed the other's
  credentialed response.
* Security: a page loaded after clicking through an untrusted
  certificate no longer leaves anything behind for later visits: its
  `Alt-Svc`, `Strict-Transport-Security` and `Use-As-Dictionary`
  answers were stored, so whoever held the bad certificate could steer
  later genuine connections or plant a tracking identifier. Compression
  dictionaries are also stored only from responses the requesting page
  may read: same-origin, or passing CORS.
* Security: the browser window enters fullscreen, locks the pointer or
  writes the clipboard for a page only within five seconds of a click or
  key press in that tab, and never for fullscreen or pointer lock when
  the site is set to Block. After Escape releases the pointer, a page
  cannot lock it again until the next click or key press. These were
  applied whenever the page's renderer reported them.
* Security: a renderer that has shown a `data:` or `javascript:` page is
  locked to a site of its own, so the next navigation to any site starts
  a new renderer. Such a renderer, for instance one a popup opened on a
  `data:` URL, was never locked and was reused for whatever the tab
  loaded next, including `about:settings`. Settings changes, plug-in
  switches and clearing history are also accepted only from the renderer
  the browser started for the settings page, not from any renderer whose
  address reads `about:settings`.
* Security: a download name longer than 200 bytes is cut before trailing
  dots and spaces are removed, not after. A name such as
  `AAAAâ€¦.exe.txt` could be cut to end in `.exe.`, which skipped the
  program-file confirmation and was then saved by Windows as `.exe`.
* Security: a frame no longer gets the top page's `navigation` object. It
  shared the tab's history, so a cross-origin frame could list the
  embedder's history entries, read and replace their state (objects of
  the top page's realm), and push entries with its own URL. Frames get a
  navigation object of their own; the top page's also stops being
  replaced by the last frame built.
* Security: reading the caret of a text field or contenteditable host
  after the user types no longer walks the field's old text. Page script
  can run while the selection is read and replace the value, which freed
  the string being measured.
* Security: a `<video>` element that is removed and freed no longer
  leaves the video player pointing at it. A video whose element had no
  script wrapper, for instance one inside a shadow root cleared with
  `innerHTML`, could finish loading after the element was freed and then
  dispatch `play` or `loadedmetadata` on freed memory.
* Security: an MPEG-1 audio frame with a bitrate field of 0 (free format)
  is rejected instead of indexing the bitrate and quantiser tables at -1,
  in the renderer and in the audio helper.
* Security: a CSS `attr()` value can no longer become a resource URL by
  spelling the function in capitals (`URL(...)`) or as `image(...)`; the
  check matched only lower-case `url(`, `src(` and `image-set(`. A value
  nested more than 64 brackets deep, where the URL context can no longer
  be tracked, is dropped as well.
* Security: `fetch()` rejects a method that is not an HTTP token, as
  `XMLHttpRequest.open` already did. Only CR and LF were removed, so a
  method with spaces could put a forged request line on the wire.
* Security: a streamed `fetch()` that needs a CORS preflight no longer
  hands the page the preflight's body as the start of the response. That
  resolved the fetch on the OPTIONS response's headers, and every later
  chunk, including the body of the real request, reached the page without
  a CORS check, so a server that answered preflights permissively could
  have any of its responses read cross-origin. A preflight and a request
  whose redirects tainted its origin are no longer streamed, and the
  final response of a streamed fetch is checked again before the stream
  closes.
* Documentation: the README was checked against the source again. It now
  says what Content Security Policy covers (most of Level 3, no violation
  reports), that subresource integrity applies to stylesheets too, what
  the sandbox does and does not do on macOS, Windows and the BSDs, what
  extensions can use (background scripts, popups, dynamic rules), and
  which interfaces are placeholders (WebRTC, Notifications, Web Locks,
  Geolocation, Gamepad). The CSS table no longer marks `clip-path: path()`
  and `shape()` as painted.
* Command line: `--help` lists `--single-process` and `--eval=SCRIPT`.
* Debian packaging: the build dependency is `rustc (>= 1.100)`, the version
  the build requires; it said 1.99, so `apt build-dep .` could install a
  compiler that `meson setup` then rejected.
* Android: the prebuilt dependency sysroot moves to
  `sysroot-20261206-a0c6f5daf-r223`, an attested release. It brings
  OpenSSL 4.1.1, zlib 1.4, HarfBuzz 15.2.0, expat 2.11.0, libffi 3.8.3,
  GLib 2.90.2, fontconfig 2.18.4, FriBidi 1.0.18, nghttp2 1.71.0, dav1d
  1.5.5 and Pango 1.58.3, which fixes two out-of-bounds writes in text
  layout.
* Settings: GronnFalk, an open-source Norwegian metasearch engine, is a
  preset in the **Search engine** drop-down, after Wikipedia. Google stays
  the default.
* Security: a document can no longer send a frame to a `javascript:` URL
  unless it has the origin of the document that holds the frame. Such a
  frame starts as a blank document with its embedder's origin, so a form
  target or `window.open` naming a frame inside another site's document ran
  script as that site. Same-origin `javascript:` frame navigation is
  unchanged.
* Security: the extension API host runs in a JavaScript realm of its own
  with frozen built-ins. It ran in the page's realm and used the page's
  `Object.keys`, `Promise` and array methods, so a page that had replaced
  them was handed the host object and with it every extension's bridge
  to storage, blocking rules and the background script. Messages from a
  background script are delivered into that realm, and the sender origin
  an extension sees comes from the engine, not from the page's
  `document.URL`.
* Security: an imported style sheet that is parsed a second time within
  one style pass no longer frees the copy the pass is still using. Two
  style sheets with different encodings that `@import` the same URL did
  this and crashed the renderer on freed memory. The import cache is
  keyed by encoding as well, and never replaces an entry already handed
  out in the current pass.
* Security: an SVG animation value containing the control character the
  interpolator uses internally to mark a number no longer makes it read
  past its list of numbers. A page could read renderer heap memory back
  through the animated value. Such values are not interpolated, and
  formatting stops at the count of parsed numbers.
* Security: `new FormData(form)` and form submission copy each control's
  `name` and `type` before running anything a page can hook, and collect
  the values of a multiple `<select>` before appending them. A getter that
  changed those attributes while the entry list was built left the engine
  reading freed memory. Listing the named properties of an HTMLCollection
  copies each `id` and `name` the same way before asking the prototype
  whether it already has that name.
* Security: WebGL 2 contexts turn on primitive restart, which WebGL 2
  always has. Draw validation already skipped the restart index (0xFFFF
  for 16-bit indices) when checking vertex ranges, but the driver treated
  it as an ordinary vertex, so a draw could fetch vertices past the end of
  a buffer on drivers without robust buffer access. Where the driver has
  no fixed-index restart (macOS), the index is set for each draw instead,
  and without either the restart index is validated like any other.
  `enable`, `disable` and `isEnabled` accept only the WebGL capabilities,
  and `pixelStorei` only the WebGL parameters, so a page can no longer
  switch restart off or set the desktop-only compressed block parameters
  that made compressed uploads read past their data.
* Security (Linux): the renderer sandbox no longer has a separate
  Landlock rule for `~/.cache/nordstjernen/cache`. The renderer can write
  its parent, so it could replace `cache` with a symbolic link, and the
  next renderer was granted read and write access to wherever the link
  pointed. The parent's rule already covers the cache. The `cookies`
  directory, which also lives inside a directory a renderer could once
  write, is opened without following a symbolic link.
* Security: the renderer applies its sandbox before it opens the HTTP
  cache, the bytecode cache and the Safe Browsing store and before it
  starts any worker thread. It used to open them first, unsandboxed,
  although an earlier renderer could have written to them; a cache schema
  upgrade then deleted the cache's `bodies` directory, wherever a planted
  symbolic link pointed, and threads started that early were not covered
  by the Landlock rules on Linux. Clearing the cache also removes a
  symbolic link it finds instead of following it. When WebGL and WebGPU
  are both off, the spell checker is loaded before the system call
  filter, which then forbids loading code.
* Security: installing a plug-in that a page offered no longer reads the
  package from the renderer's staging directory after the confirmation
  dialog. The renderer could write that directory, so it could swap the
  file or point it elsewhere while the dialog was open. The browser now
  copies the package, without following a symbolic link, into a
  directory of its own before asking, shows the copy's SHA-256 in the
  dialog, and installs exactly that copy.

1.0.55:
======
* JavaScript: engine errors use Chrome's wording where pages compare it.
  The user agent names Chrome, and sign-in scripts (x.com's among them)
  check that the engine's own errors agree: one of them folds the length
  of the `toFixed` range error into the values it signs. Runaway
  recursion now throws `RangeError: Maximum call stack size exceeded`
  (it was `InternalError: stack overflow`, which code testing for a
  `RangeError` missed), and `toFixed`, `toExponential`, `toPrecision`,
  `toString(radix)`, a cyclic `__proto__`, an invalid array length, an
  undefined variable (`x is not defined`), a malformed URI and
  `toISOString` on an invalid date carry V8's messages.
* Events: trusted input events carry what real input carries, so
  sign-in forms that score how a person used the page (x.com's login and
  signup flows among them) see a mouse and a keyboard, not a script.
  Mouse, keyboard and focus events caused by the user now have
  `sourceCapabilities`, an `InputDeviceCapabilities` (a new interface,
  with `firesTouchEvents`), and keyboard and focus events have `view`;
  `which` follows the button for mouse events and is 0 for pointer
  events. `PointerEvent.getCoalescedEvents()` returns the move a
  `pointermove` coalesces, and the constructor takes `coalescedEvents`
  and `predictedEvents`. `pointerrawupdate` fires on secure pages that
  listen for it, and the hover boundary events fire in the order the
  Pointer Events specification gives: all pointer events, then the
  compatibility mouse events. Focus moved with Tab or a click reports its
  input device; `element.focus()` reports none.
* Tables: a header or data cell with `position: sticky` sticks for the
  whole height of its table, as in Chrome. It was held inside its own
  row, which is exactly as tall as the cell, so `th { position: sticky;
  top: 0 }`, the usual way to keep a table's header in view, never moved
  and scrolled away with the rows. A sticky row also sticks within its
  table.
* JavaScript: `Error.prototype.stack` has the V8 format pages parse: a
  `Name: message` header taken when the error is made, then
  `    at fn (file:line:col)` frames, `    at file:line:col` for anonymous
  code. `Error.captureStackTrace()` builds the same string. Reading a
  property of `null` or `undefined` throws `Cannot read properties of
  null (reading 'x')`, and assigning one `Cannot set properties of …`.
  Console messages and `window.onerror` no longer repeat the header, and
  `onerror` receives the line and column of the throwing frame instead
  of 0.
* Images: an SVG image with a `width` and `height` but no `viewBox` is
  scaled to the size it is drawn at, as Chrome does, in `<img>`, CSS
  backgrounds, masks and `content`. It was drawn at its own size in the
  corner of the box, so a 16 px icon shown at 56 px, or tiled with
  `background-size`, came out as a small mark with empty space around it.
  102 of the 1,519 SVG files the frozen sitebench pages use have no
  `viewBox`.
* DOM: `location.ancestorOrigins` lists the origins of the documents
  that embed a frame, nearest first, as a `DOMStringList`; it is empty
  for a top-level page. Embedded sign-in widgets check it to see who
  hosts them. `Object.keys(location)` lists the members in the order
  browsers use.
* CSS masks: a gradient mask layer is sized, placed and repeated by
  `mask-size`, `mask-position` and `mask-repeat`, as an image layer
  already was. It was always stretched over the whole box, so a dot
  pattern made with `mask: radial-gradient(...) 0 0/20px 20px` drew one
  large blob, and striped masks drew a single stripe. The gradient tiles
  are the ones backgrounds use.
* DOM: `document.onreadystatechange`, `onvisibilitychange`,
  `onpointerlockchange` and `onpointerlockerror`, and
  `window.onpagereveal`, `onpageswap`, `ondevicemotion` and
  `ondeviceorientation` exist as event handler attributes, so feature
  checks of the form `'onvisibilitychange' in document` succeed.
* Text: `word-break: keep-all` keeps Korean, Chinese and Japanese words
  whole, as Chrome does, so lines break only at spaces and punctuation.
  It was ignored, and Korean text broke in the middle of words on sites
  that rely on it. The min-content width of such text is its longest
  word.
* DOM: a `NodeIterator` steps back when its current node is moved away
  with `replaceChildren()`, `insertAdjacentElement()` or
  `document.adoptNode()`, as it already did for `appendChild()`,
  `before()`, `remove()` and the rest. The iterator kept pointing at the
  moved node, and every later `nextNode()` returned the same node outside
  its root, so a page that walks one tree while moving its nodes into
  another never finished: switching to AI Mode on google.com left the
  renderer at 100% CPU until the 60-second script monitor stopped it. An
  iterator whose reference has left its root now returns `null`.
* Text: `::first-letter` keeps its own size and colour when the paragraph
  also has a `::first-line` rule, and inline elements on the first line
  keep theirs, as in Chrome. The first-line styles were laid over the
  whole first line after every other style, so a drop cap vanished as
  soon as a site also styled the first line.
* Forms: a text field that reformats itself while you type keeps the
  caret in the right place. A page that rewrites `input.value` in its
  `input` handler (a phone number gaining spaces, as on x.com) moves the
  caret to the end of the new value, but the editor kept its own older
  caret position and wrote it back, so the next digit landed in the
  middle: typing `41234567` gave `412 456 73`. The editor now takes over
  the selection the page leaves after the `input` event, including one
  set with `setSelectionRange()`. `selectionStart` read inside the
  `input` handler is the position after the insertion; it was the one
  before.
* Workers: when `new Worker()` is refused before any fetch (a
  cross-origin script URL, a CSP block, the worker limit), the `error`
  event is a plain `Event`, as the specification says and as a failed
  fetch already delivered. It was an `ErrorEvent` with an undefined
  `error`, which libraries read as a script error inside a running
  worker and so kept waiting for it.
* Images: an `<img>` whose load failed and that has no `alt` attribute
  takes a 16x16 box showing the broken-image icon, as in Chrome; it was
  0x0 and invisible. `alt=""` still collapses to nothing and declared
  sizes are unchanged. The page is laid out again when an image fails,
  so `img.width` read in an `error` handler reports it.
* JavaScript: a built-in function prints as `function name() { [native
  code] }` on one line, the form V8 uses, since the browser identifies
  as Chrome-compatible; it was the multi-line SpiderMonkey form. A bound
  function prints without a name (`function () { [native code] }`); it
  printed `function ["bound f"]() ...`.
* Web Animations: a keyframe's own `easing` is applied in
  `element.animate()`. `animate({ opacity: [0, 1], easing: 'ease-in' }, d)`
  and `animate([{ opacity: 0, easing: 'ease-in' }, { opacity: 1 }], d)`
  both ran linearly; only the `easing` of the options object was used.
  An `easing` array in the property-indexed form is distributed over the
  keyframes. The cubic-bezier solver now converges to 1e-9 with a
  bisection fallback, so a paused animation reports the same computed
  values as other browsers to all printed digits.
* Networking: a site is a scheme and a registrable domain, without the
  port. `http://localhost:8771` and `http://localhost:8772` were treated
  as different sites, so a credentialed request between them carried no
  `SameSite=Lax` cookies and was sent with `Sec-Fetch-Site: cross-site`.
  Cookies and the HTTP cache of a site reached on a non-default port move
  to the port-less partition, so such a site starts with empty storage
  once.
* Canvas: `HTMLCanvasElement.transferControlToOffscreen()`, and WebGL in
  workers. The returned `OffscreenCanvas` can be transferred to a
  dedicated worker with `postMessage(msg, [canvas])` (or used on the
  page); a 2D, WebGL or WebGL 2 context drawn on it there shows up in the
  canvas element. `getContext('webgl')` on an `OffscreenCanvas` in a
  worker used to return `null`. Each worker gets its own GL context on
  its own thread; a finished frame is copied to the page through a small
  thread-safe link (`src/offscreen_link.c`). three.js's
  `webgl_worker_offscreencanvas` example now renders its worker half.
* WebGL on Windows: fix a crash (call through a null pointer) when two
  threads create GL contexts. libepoxy fills its per-thread function
  table only on a call made after the process has switched to such
  tables, and the first thread could be left with an empty one.
* Networking: fix an intermittent crash while a page loads. The
  reference count of a streamed response (document load, `fetch()` body,
  XHR progress, download) was not atomic, but the network thread takes a
  reference for every chunk while the page's thread drops them. Two
  updates could collide, the stream was freed early, and a queued chunk
  then called through freed memory. Seen as a heap-corruption exit on
  about one chess.com load in fifteen.
* Selectors: a type selector matches a prefixed element in an XML
  document by its local name, so `querySelectorAll("colorgroup")` finds
  `<m:colorgroup>`. The engine compared the selector with the whole
  qualified name. three.js's 3MF loader reads its material and colour
  resources this way and reported `Unsupported resource type`.
* Painting: a box with a negative `z-index` shows through `<body>` when
  the body's background colour is the one the page canvas takes. The
  colour was painted on the canvas and then again in the body's own box,
  on top of anything stacked below the body. Pages that put a fixed
  full-window WebGL canvas at `z-index: -1` behind their text showed only
  the text.
* WebGL: adds `EXT_clip_control` (`clipControlEXT`), which three.js uses
  for its reversed depth buffer, and on WebGL 2 `EXT_texture_norm16`
  (16-bit normalized `R16`/`RG16`/`RGB16`/`RGBA16` textures and their
  signed forms). Both are offered only when the driver has them.
* WebGL: a shader with a quoted message on an `#error` line compiles when
  the line sits in a skipped `#if` block. The source check rejected the
  quote character wherever it stood outside a comment, so the 3D Tiles
  renderer's cascaded-shadow shader never linked.
* XMLHttpRequest: a `<script>` inserted from the `load` or
  `readystatechange` handler of a synchronous request runs. While the
  engine waited for a synchronous request it skipped every inserted
  script, including the ones the request's own handlers add, and jQuery
  evaluates `$.ajax({dataType: "script", async: false})` exactly that
  way. Freeciv-web loads its tileset tables like this, and without them
  drew no terrain.
* Canvas: `getImageData`, `createImageData` and `measureText` no longer
  throw `InternalError: stack overflow` on a page that makes many
  canvases. The engine wraps those methods so their results carry the
  right interface prototype, and it wrapped the shared prototype method
  again for every new 2D context, so the wrappers nested one level deeper
  per context. Freeciv-web makes a canvas per sprite, some 4000 of them.
  Each method is now wrapped once.
* Games: `scripts/games-check.sh` drives each game through the renderer's
  real input path instead of the in-process headless path, whose clicks
  and keys several games ignored, and `scripts/games.list` has actions
  that start and play Tetris, Chrome Dino, Minesweeper Online, Sudoku.com
  and 2048. `docs/games.md` lists those five as playing and records an
  intermittent crash on chess.com as open.
* Frames: an `<iframe src="javascript:...">` has a document. The engine
  tried to fetch the `javascript:` URL, failed, and left `contentDocument`
  and `contentWindow.document` empty. The frame now gets the blank
  same-origin document, the script runs in the frame's own realm, and a
  string result becomes the frame's content. Advertising and embed scripts
  create frames with `javascript:""` or `javascript:false` and then write
  into them.
* Workers: an `ImageBitmap` can be posted to a worker and back, and
  named in the transfer list, which closes the sender's copy.
  `postMessage` threw `DataCloneError` for a transferred bitmap and
  refused to clone one at all. play2048.co hands its tile images to a
  worker this way.
* Frames: iterating a node list from a frame no longer throws
  `TypeError: Illegal invocation` on a page that has given
  `HTMLFormElement.prototype` or `HTMLSelectElement.prototype` the array
  iterator, as core-js does. A new frame's prototypes are copied from its
  parent, the copy of that one function was shared with the frame's
  `NodeList.prototype`, and the brand check for element methods was then
  put on it. A function that a non-node interface also holds is now left
  unbranded. Seen as a script error on sudoku.com and tetris.com.
* Input: typed text goes only to an element that takes text. With a
  focused `<div tabindex>`, `<canvas tabindex>`, button or link, every
  key press set a `value` attribute on that element and fired
  `beforeinput` and `input` at it, and Backspace and the arrow keys were
  consumed as if it were a text field.
* Frames: an element made with `new Image()`, `new Audio()` or
  `new Option()` in a frame belongs to that frame's document. It was
  left without one, so when an image's load finished outside the frame's
  own script its relative `src` was resolved again against the top page
  and fetched a second time from the wrong directory, and `onerror` fired.
  tetris.com loads all its art this way and showed a black canvas.
* Headless: `--act` `key NAME` sends what a key press sends: `keydown`,
  then for a printable key `keypress` and the text, then `keyup`, with
  `code` and `keyCode` filled in. `key Space` and one-character keys such
  as `key 4` or `key a` are understood.
* deps: web-text-lib takes the fixes of upstream Pango 1.58.3. Two are
  memory-safety fixes: a word, sentence or hyphenation attribute lying
  outside the text being analysed no longer writes outside the break
  table, and a letter-spaced run with many font features can no longer
  overflow the feature array. Wrapping a
  long paragraph no longer sums the widths of the remaining text again
  for every line and no longer shapes an item twice when it fits. The
  rest of the dependency review found every wrap, GitHub Action, Gradle
  and Maven pin already at its latest stable release.
* docs: `docs/quickjs-vs-quickjs-ng.md` compares upstream QuickJS
  2026-06-04 with quickjs-ng 0.18.0, both built unpatched with the same
  compiler: QuickJS ran 23 benchmark kernels 1.59 times faster and used
  30 % less memory and is the only one with `Intl` and `Temporal`;
  quickjs-ng has V8's stack trace API, tagged releases, many more
  contributors and wider platform CI. The scripts are in
  `docs/quickjs-comparison/`.
* Build: test262 runs on Windows. `run-test262-bellard` is now a target of
  a Windows build too (not built by default), so `scripts/test262-run.sh`
  works under MSYS2. A link to a local test262 checkout that had been
  committed as `src/quickjs-bellard/test262` is removed and the path is
  ignored whether it is a directory or a link.
* JavaScript, Windows: `Date` applies daylight saving time. The engine
  took the standard-time offset for every date, so in a zone with summer
  time each summer date was an hour off (`getHours`, `toString`,
  `getTimezoneOffset`, `new Date(y, m, d)`), and a date before 1970 was
  treated as UTC.
* JavaScript, Windows: `Intl` and `Temporal` use the system time zone by
  its IANA name (`Europe/Oslo`), found from the Windows zone name and the
  user's region through CLDR's `windowsZones.xml` table. They used a
  fixed-offset zone (`Etc/GMT-1`) taken from the standard-time offset, so
  `toLocaleString()`, `toLocaleTimeString()` and `Intl.DateTimeFormat`
  were an hour early all summer.
* Frames: a `<script>` added to the document of a frame that had run no
  script of its own (a blank `<iframe>`, or one whose page was plain
  markup) ran in the parent page's realm, so its `var` declarations and
  `window` writes landed on the parent. Cloudflare's bot-check snippet does
  exactly this, and its `var l = location` replaced Cookie Clicker's global
  `l()` helper. The script now runs in the frame's own realm.
* Workers: `FontFace` and `self.fonts` exist in workers. A face loaded
  there is fetched on the main thread and settles back in the worker.
  play2048.co loads its font in a worker and hung without them.
* WebGL: a GLSL ES 1.00 macro that nothing uses and whose body has a float
  literal with an `f` suffix no longer fails the shader. The validator and
  some OpenGL drivers reject the suffix where the macro is defined;
  browsers only where it is expanded. Cocos Creator's built-in shaders
  carry such a macro.
* docs: `docs/games.md` tracks which well-known browser games play, which
  do not and the engine bugs behind them; `scripts/games-check.sh` reloads
  them headless from `scripts/games.list` and writes a screenshot of each.
* JavaScript: V8's stack trace API is complete. `Error.prepareStackTrace`
  is called with the error and an array of CallSite objects
  (`getFunctionName`, `getFileName`, `getLineNumber`, `getColumnNumber`,
  `isNative`, `toString` and the rest of V8's names) the first time
  `stack` is read; `Error.stackTraceLimit` bounds the frames captured and
  starts at 10, where a stack used to list every frame; and
  `Error.captureStackTrace(obj, fn)` now honours its second argument,
  omitting the frames above and including `fn`.
* JavaScript: `Array.fromAsync` (native C in the engine) no longer calls
  the iterator's `return()` when the iterator itself fails: a throwing or
  rejecting `next()`, a result that is not an object, a throwing `done` or
  `value` getter, a throwing constructor or a read-only `length`. Only a
  failing map function or element store closes it, as the specification
  says. Its two promise reaction functions are now made once per call
  instead of once per element, which makes it 8-26 % faster.
* docs: fourth full WPT run (`docs/wpt-full-report-2026-12-05.md`):
  14,721 of 40,472 files pass in full (+125 in six days, 126 of them in
  `IndexedDB`), 1,654,006 of 2,170,906 subtests (76.2 %). It compares file
  by file with the last run and lists 39 regressions confirmed by a rerun,
  among them one new crash and one new hang.
* Extensions: a background host. `background.service_worker` /
  `background.scripts` run in a worker beside each page, with
  `runtime.sendMessage`, `storage` (`local`, `sync`, `session`,
  `onChanged`), `declarativeNetRequest` dynamic, session and
  enable/disable-ruleset calls, `scripting` (registered content scripts in
  the isolated or main world, `executeScript`, `insertCSS`), `tabs`,
  `alarms` and `i18n` (`data/js/ext-api.js`, `src/ext_store.c`). Extension
  files are served from a private per-extension origin that web pages
  cannot read. With it uBlock Origin Lite's cosmetic filtering, scriptlets,
  regional and regex rulesets, per-site modes and dashboard work.
* Plug-ins: a puzzle-piece toolbar button opens the extension's popup over
  the page (uBlock Origin Lite's mode slider, zapper and picker), and the
  Plug-ins settings section has an **Options** button for an extension's
  options page.
* Frames: a stylesheet requested by a frame's document now names that
  document, not the top page, as its initiator for content blocking, and
  extension content scripts run in frames that contain only module scripts.
* Plug-ins: the toolbar menu has a **Plug-ins** item that opens a new
  section of the settings page. It lists the installed extensions, turns
  one off or on, removes it, installs a `.xpi`, `.crx` or `.zip` package
  from a file, and installs uBlock Origin Lite from addons.mozilla.org with
  one button. The browser shell performs the changes and confirms installs
  and removals in a dialog; a turned-off plug-in keeps its file under a
  `.disabled` name. The extensions directory is now created at start-up, so
  a sandboxed renderer on Linux can read it from the first run.
* docs: `docs/ublock-origin-lite.md` shows how to install uBlock Origin
  Lite and check that it blocks, with a screenshot; the README has a short
  section pointing to it.
* Extensions: uBlock Origin Lite's network blocking works. Its `.xpi`
  dropped into `~/.local/share/nordstjernen-extensions/` loads its default
  rulesets (about 19,000 rules) and blocks, redirects and rewrites
  requests as it does in Chrome; its cosmetic filtering and scriptlets
  still need an extension background host. To get there:
  - Extensions load from `.zip`, `.xpi` and `.crx` packages, read in
    place, as well as from directories. Manifest names given as
    `__MSG_name__` are localised.
  - `declarativeNetRequest` follows Chrome. It supports the `redirect`
    (URL, extension file, URL transform, regex substitution),
    `upgradeScheme`, `modifyHeaders` (request and response headers,
    including `Cookie`, `Set-Cookie` and CSP) and `allowAllRequests`
    actions. It also supports the request-method and first/third-party
    conditions and Chrome's precedence between priorities and actions.
    Rules carry the request's real type rather than one guessed from the
    file extension. They now also apply to navigations, WebSocket and
    EventSource connections, preconnects and every server redirect hop;
    before, only sub-resource fetches were checked. A rule with a
    condition the browser cannot evaluate is skipped instead of being
    applied too broadly.
  - Filter lists understand more uBlock Origin syntax: `$to=`,
    `$denyallow=`, `$method=`, `$important`, `$badfilter`, `$document`
    exceptions, `$csp=`, `$removeparam=`, hosts-file lines, `#@#`
    cosmetic exceptions and `$generichide`/`$elemhide`/`$specifichide`.
  - Rules are indexed by URL token and by domain, so a request costs a few
    microseconds against uBOL's full ruleset. A renderer loads its
    extensions on a background thread as soon as it starts.
* Extensions: an extension named in `NS_EXTENSIONS_DIR` was never loaded
  by a sandboxed renderer, because the sandbox gave no read access to the
  paths in that variable. It does now.
* Security: a cross-origin frame could run script as the page that
  embeds it. Nodes of a document the frame made itself, with `DOMParser`
  or `document.implementation.createHTMLDocument()`, were wrapped with
  the embedding page's prototypes, so their `constructor.constructor`
  was the page's `Function`. A node outside the page's own document now
  takes its prototypes from the realm that wraps it, and a frame realm
  falls back to the page's prototypes only when it is same-origin with
  the page.
* Security: frames and the page could run script in each other's realm
  through nodes that belong to no browsing context. Events on an
  `<iframe>` element were delivered in the framed document's realm, so
  the embedding page received that frame's objects. Inline event
  handlers and `javascript:` URLs on nodes outside any document (from
  `createElement`, `new Image()`, template content) ran in the top-level
  page's realm, whichever frame created them. Events on nodes of a
  `DOMParser` document had the page's window in their path. Each of these
  now uses the realm that owns the node: the document's realm for a
  connected node, and for a detached one the realm whose wrappers the
  tree carries. Documents without a browsing context run no inline
  handlers or `javascript:` URLs and have no window in the event path,
  and `form.submit()` does nothing for a form that is not connected.
  Detached handlers in a same-origin child frame now run in that frame
  rather than in its parent.
* Flexbox: an item in a column flex container keeps the space its
  `margin-top: auto` / `margin-bottom: auto` took when it is laid out again
  at its final width or height. An item with a `max-width` narrower than
  the container is always laid out again, so it lost that space and sat
  at the top instead of being centred: Bluesky's sign-up form was pinned
  to the top of the window rather than centred beside its heading.
* Forms: `<input type=date>`, `time`, `datetime-local`, `month` and `week`
  show their empty mask and their value in the language's own order and
  form, as other browsers do: `mm/dd/yyyy` and `01/15/2000` in US English,
  `dd.mm.yyyy` and `15.01.2000` in German, `--:-- --` and `01:30 PM` for a
  12-hour clock, `March 2024` for a month. Before, every one of them showed
  `____-__-__` when empty and the raw ISO string otherwise.
* Forms: a date can be typed into a focused `<input type=date>`. Digits
  fill the fields in the language's order (month, day, year in US
  English), a separator or a leading digit too large for a month or day
  moves on to the next field, the partial entry shows in the box, and the
  complete date becomes the value with `input` and `change` events.
  Backspace takes back a digit or clears the date. Before, keys typed
  into a date field were dropped, so a birth date on a sign-up form
  (Bluesky's) could only be reached month by month in the picker.
* Text decoration: an underline, overline or line-through drawn with the
  default skip-ink (or with a custom thickness, offset or dash) leaves
  out images, SVGs and inline-blocks inside the decorated text, as the
  plain Pango path already did. A logo or figure image inside a link was
  underlined across its full width, on Mastodon's sign-up page and on
  Wikipedia image links.
* CSSOM: `getComputedStyle(el, '::before').content` keeps `counter()`,
  `attr()`, `url()` and the quote keywords as they are rather than
  wrapping them in quotes, and reports `none` for a `::before` or
  `::after` whose content is `normal`.
* Generated content: an absolutely positioned `::before` or `::after` with
  `display: flex` or `inline-flex` shows its content. Its text was given
  the pseudo-element's own style, positioning included, so the flex
  container dropped it as out of flow and the box collapsed to nothing:
  Mastodon's numbered server rules showed empty circles on its sign-up
  page.
* Generated content: `text-transform` applies to the text of `::before` and
  `::after`, inline or block-level. Before, it was ignored there, so
  `content: "new"` with `text-transform: uppercase` showed in lower case.
* Aspect ratio: a box with `aspect-ratio` and an automatic width takes its
  `min-height` and `max-height` over to its width through the ratio, in
  normal flow, floats, inline-blocks, absolute positioning, flex and grid
  items alike; an explicit `min-width` or `max-width` still wins. Before,
  only a definite `height` was carried over, so an `aspect-ratio: 1`
  button with `min-height: 32px` and only an icon inside was 20px wide:
  Mastodon's share, bookmark and menu buttons sat 12px closer together
  than in other browsers.
* Inline layout: an `inline-flex` or `inline-grid` box with `overflow`
  other than `visible` lines up on its items' baseline. Only block
  containers fall back to their bottom margin edge, as CSS Align says;
  before, every clipping inline box did, so Mastodon's post counters sat
  in a line box 5px too tall and its action bar grew from 32px to 34px.
* IntersectionObserver: a percentage `rootMargin` on the top or bottom
  resolves against the root's height, as the specification says, not its
  width. And `<body>` no longer clips a target when its `overflow` is the
  viewport's (it is whenever `<html>` leaves `overflow` visible): an
  infinite list's sentinel lower than the body's 100% height counted as
  hidden. Bluesky's Discover feed never asked for its next page; it now
  loads more posts as it is scrolled.
* Process model: a tab now changes renderer process when it navigates to
  another site (scheme plus registrable domain, from the Public Suffix
  List), so one renderer only ever shows top-level pages of one site.
  Internal `about:` pages get a renderer of their own, and `about:blank`,
  `data:` and `srcdoc` documents stay in the renderer that opened them.
  The renderer that is left is kept for two minutes with its page in its
  back/forward cache, so going Back across sites is still instant; the
  task manager lists it under the tab as "Previous site". A tab with a
  download in progress keeps its renderer until the download ends, and a
  form POST over 16 MB to another site stays in the renderer that sent
  it. A page-initiated navigation that must change renderer without the
  old renderer's record of who started it (after a crash, for example)
  is sent as cross-site, so `SameSite=Strict` cookies stay home; before,
  it went out as if the URL had been typed.
  `NS_SITE_ISOLATION=0` restores the old behaviour. Iframes still run in
  their parent's renderer, and renderers still reach the whole profile
  (see `docs/security-model.md`, "Known gaps").
* Sticky positioning: a `position: sticky` box sticks within its nearest
  scroll container, which includes an `overflow: hidden` ancestor and an
  `overflow: auto` one with nothing to scroll. Before, only an ancestor
  that actually scrolled counted, so a sticky footer in an
  `overflow: hidden` dialog taller than the window was pulled up to the
  window's bottom edge and drawn over the dialog's text.
* Stacking: a positioned element with a `z-index` inside an
  `overflow: hidden` / `auto` / `scroll` box that is not itself a stacking
  context now takes its place in the enclosing stacking context, still
  clipped by that box, in both painting and hit testing. Before, the box
  kept such layers to itself, so a dialog wrapped in an `overflow: hidden`
  holder was painted under, and lost its clicks to, a page overlay with
  the same `z-index` that came earlier in the document. A scroll
  container's scrollbars are painted above the layers that leave it.
* Hit testing: text in an inline element no longer takes a click from an
  unrelated element stacked above it, such as a full-page `<iframe>` or
  overlay covering a headline. Together these make cookie-consent
  dialogs of this shape (aftenposten.no and other Sourcepoint sites)
  clickable again, notably on phone-sized windows.
* WPT tooling: `scripts/wpt-run.sh` runs tests in parallel, one per CPU by
  default (`--jobs=N` to choose), and `scripts/wpt-score.sh` hands it
  every tracked area at once, so a full scoreboard run no longer waits
  out each test's timeout in turn. Each test still runs in its own
  private browser process with the same deadline, and the results file
  keeps the enumeration order.
* Safe Browsing: the "Back to safety" button on a warning page works
  again. In 1.0.54 clicking it did nothing, because the start page is
  now closed to web pages and the warning is shown at the blocked
  site's address.
* Networking: a request that its own origin redirects to another origin
  keeps sending that origin, as the Fetch standard says; only a redirect
  made by a third origin hides it behind `Origin: null`, and a server
  that then answers `Access-Control-Allow-Origin: null` is accepted.
  1.0.54 sent `Origin: null` after every cross-origin redirect, so a
  `fetch('/file')` that the site redirects to a storage bucket or CDN
  allowing the page's origin failed with "CORS request blocked".
* Canvas: an image loaded with `crossorigin` (or `crossorigin="anonymous"`)
  from a server that answers `Access-Control-Allow-Origin: *` can be read
  back again with `getImageData` and `toDataURL`, and used as a WebGL or
  WebGPU texture. 1.0.54 treated every such image as if it had been
  fetched with credentials and tainted the canvas, which broke textures
  and map tiles served from CDNs.
* JavaScript: a Map or Set that is cleared and filled again while it is
  being iterated over (`for...of`, `forEach` or an iterator) now yields
  the new entries. With 8 or more entries 1.0.54 ended the iteration
  early.

1.0.54:
======
* CSS: `::before` and `::after` with `content: url(...)` draw the image,
  inline with the text around it. Before, nothing was drawn (the Google
  Docs logo, and icons that sites put in front of links).
* CSS: `content: url(...)` on an element replaces the element with that
  image, as it does in other browsers. Icon sprites placed this way, such
  as the toolbar icons in Google Docs, were not drawn at all.
* SVG images up to 16384 pixels on a side keep their own size; wider
  ones (icon sprite sheets) were shrunk to 8192, which also moved every
  icon in the sheet.
* Popovers and modal dialogs: an open popover or modal dialog with
  `position: fixed` or `absolute` is placed against the viewport, as an
  element in the top layer should be, not against an ancestor that has a
  transform. Menus built on the Popover API opened off screen when their
  button sat inside a transformed element (the model picker on
  gemini.google.com).
* Networking: once a request has completed, chunks of its response that
  are still queued are no longer delivered to the streaming callback,
  which could run after the receiver had been freed.
* Editable text (`contenteditable`): the page's selection
  (`window.getSelection()`) now follows the caret as you type, move and
  click, with a `selectionchange` event, and when a page's own key
  handler moves the selection the caret follows it. Editors that handle
  Backspace and Delete themselves, such as the prompt box on
  gemini.google.com, deleted nothing because they saw the caret at the
  start of the text. An empty editable paragraph now shows the caret.
* CSS animations: an inherited property that an animation changes on an
  element, such as `visibility`, now also reaches the `::before` and
  `::after` of the elements inside it. Icon buttons that an animation
  reveals (the close-sidebar and search buttons on gemini.google.com)
  kept their icon glyphs hidden.
* Editable text (`contenteditable`): typing now changes the text inside
  the paragraph the editor already has, instead of replacing everything in
  the element with one text node, and the page's MutationObserver is told
  about it. Rich text editors that keep their own model of the text, such
  as the prompt box on gemini.google.com, saw none of what was typed: the
  placeholder stayed on top of the text and Enter did not send.
* XMLHttpRequest: a cross-origin response's exposed headers
  (`Access-Control-Expose-Headers`) can be read with `getResponseHeader`
  while the response is still streaming, not only once it has finished.
  Streaming channels that read a session id from the first response sent
  their next request without it and were refused.
* Content Security Policy: a module imported by a script that is already
  running is allowed under `'strict-dynamic'`, as the policy intends. It
  was checked as if it were a parser-inserted script and blocked.
* WebAssembly: a shared memory that a module defines itself now lives
  on its own, so a SharedArrayBuffer or a worker's Memory that outlives
  the instance no longer points into freed memory. Shared memory, from a
  module or from new WebAssembly.Memory({ shared: true }), now needs a
  cross-origin isolated page.
* SVG animation: a node that is freed is removed from the animation
  timeline at once, which fixes a use after free. An unclosed url( at the
  end of a style value and an @counter-style whose extends form a loop no
  longer overflow or hang.
* Sandboxed iframes: navigating the top page is checked in the engine
  against the frame that made the call, so it cannot be reached through
  event.source.location, a same-origin top.location, or a page that
  replaces navigator.userActivation.
* Networking: only a real loopback host counts as trustworthy for
  cross-origin isolation (http://127.0.0.1.example no longer does). A
  CORS preflight for a request with credentials is sent without them and
  must name the origin and allow credentials, with no wildcards.
  Cross-Origin-Resource-Policy is applied to responses served from the
  cache. Compression dictionaries are kept per top-level site and are
  not used in private mode or with the cache off.
* macOS: a renderer's Seatbelt profile now lets it write only the cookies
  folder of the profile directory, not the whole of it, so a compromised
  renderer can no longer edit nordstjernen.conf to turn remote control on.
  It also loses write access to Downloads and the runtime directory, and
  may not read the state directory where remote-control.json lives. If
  macOS rejects the profile, the process now exits instead of running
  unconfined, as Linux does when Landlock is missing.
* Android: the browser opens only http and https URLs handed to it by
  another app; any other scheme opens the start page. File URLs are
  switched off in the Android engine, so neither a page nor a typed
  address can open one.
* WebGL 2: texImage3D and texSubImage3D from an image, canvas or video
  check that height × depth fits and the upload stays under the
  allocation cap before converting pixels, and report OUT_OF_MEMORY
  instead of overflowing. texImage2D and texImage3D with no data report
  OUT_OF_MEMORY when the zeroed buffer cannot be allocated, rather than
  defining the texture with undefined contents.
* Video and audio decoding through the operating system: on Android, a
  decoded frame whose offset, size or crop rectangle falls outside the
  codec's output buffer is dropped instead of copied, and on Windows the
  visible size of a hardware frame is checked against the texture it is
  read from. A Windows AAC stream that changes channel count or sample
  rate mid-packet no longer mixes the two layouts into one buffer, which
  played uninitialized memory as noise.
* Build: SDL3 (3.2 or newer) is now required on desktop. A machine without
  it used to get only a warning and a browser that played every video and
  page silently, which is easy to miss: a YouTube video then had no sound.
  `meson setup` now stops and names the package. Android and
  `-Dprofile=claude` still build without it, and `-Daudio=disabled` still
  makes a silent build on purpose.
* Painting: positioned and z-indexed boxes are put into paint order much
  faster. Each one's z-index and tree position are worked out once, not on
  every comparison, where each comparison had walked the DOM to the root.
  Boxes found while painting a non-isolating positioned box are merged into
  the sorted queue, not re-sorted with it. The paint order is unchanged:
  checked against the old sort over the render tests and several large
  sites, over 300 million comparisons on github.com alone. On github.com,
  where one flush grows from 200 to 600 boxes, a tile render drops from
  38 ms to 26 ms.
* Camera: before a site is granted camera access,
  navigator.mediaDevices.enumerateDevices() lists one camera with an empty
  deviceId, groupId and label, as the Media Capture spec asks, instead of
  every camera's name and ID. A site can still tell that a camera exists and
  offer to use it, but can no longer read the device names to fingerprint
  the machine.
* Lists: an outside list marker is drawn with the list item's own font
  (or its `::marker` font) through the text layout, so a marker glyph the
  font lacks comes from a fallback font, as Chrome does. `::marker {
  content: "✓ " }`, arrows and stars were drawn as empty boxes, and an
  ordered marker used a generic sans font instead of the item's (Georgia
  numbers came out in Arial). A string `list-style-type`, such as
  `list-style: "→ "`, now draws that string; it drew "1." before.
* WebDriver: the local WebDriver server refuses malformed or ambiguous
  requests (duplicate or conflicting headers, a bad Content-Length or chunk
  size, a Host that is not loopback) and accepts POST bodies only as JSON.
* JavaScript: `WeakMap.prototype.has` and `get`, and `WeakSet.prototype.has`,
  no longer crash the page when called with a number, a string or another
  value that cannot be a weak key. The lookup tested whether the key it was
  given was still alive by reading it as an object, so `weakMap.has(1)`
  read memory at a script-chosen offset in the heap and usually hit a
  guard page. Since the Map rewrite of 1.0.54-dev this crashed the renderer
  on youtube.com, tiktok.com, discord.com, temu.com, espn.com,
  microsoft.com and roblox.com. The lookup now tests the stored key, as the
  delete path already did, and such calls return `false` and `undefined`
  as in Chrome.
* Workers: a dedicated Worker that is idle, with no messages queued to it,
  no replies waiting for the page and no timers, fetches or sockets of its
  own, no longer keeps the page ticking at 60 Hz. Before, any live worker
  did, for as long as it existed. Replies still arrive at once: an echo
  round trip takes 1-7 ms, and a reply sent from the worker's own timer
  arrives on time. Idle reddit.com, which keeps one worker alive, now uses
  about 0.8% of a core in the window process and 1.5% in the renderer,
  instead of 2% each.
* JavaScript: `Date.parse` and `new Date(string)` accept any whitespace
  between the parts of a date, as Chrome does: the narrow no-break space
  that `toLocaleString('en-US')` puts before "PM", a no-break space, tabs,
  newlines, ideographic and other Unicode spaces. They gave an Invalid
  Date, so `new Date(d.toLocaleString('en-US', { timeZone }))`, a common
  way to shift a date to another zone, failed. foxnews.com loops over the
  days of that date to find the start of daylight saving time, and the
  loop never ended: every load spent 60 s of CPU until the script was
  interrupted. A leading no-break space no longer parses to a wrong date.
* Images: an animated GIF, APNG or WebP whose boxes are all more than a
  viewport away from the visible area no longer repaints the page on each
  frame. It keeps its place in the animation and repaints again once it is
  scrolled near the viewport. An image in a fixed, sticky or transformed
  box, inside an inner scroll container, or not found in the layout still
  repaints as before. One offscreen 40-frame emoji on reddit.com had kept
  the renderer at about half a core while the page sat idle; it now idles
  at about 1%.
* JavaScript: `Intl.DateTimeFormat`, `toLocaleString` and Temporal know the
  rules of every time zone in the tz database, not only the 60 zones the
  test262 suite names. The other zones, among them Europe/Madrid,
  Asia/Shanghai, Australia/Sydney, Europe/Istanbul and Africa/Cairo,
  formatted every date in UTC, so `new Date().toLocaleString()` showed the
  wrong hour for anyone living there. Of the 598 zone names, 596 now give
  Chrome's offset at five dates from 1985 to 2035 (96 before); Cuba differs
  only because the two tz database versions do. A zone name without a
  slash, such as `EST` or `Japan`, is accepted, an unknown one such as
  `Mars/Olympus` throws a RangeError as in Chrome, and the resolved name
  is spelled as the database spells it. The data adds 358 KB to the
  renderer; zones with the same history share one table.
* Animations: an animation on an element that is not rendered, because it
  or a flat-tree ancestor is `display: none` or it is a shadow host's child
  that no slot takes, no longer forces relayouts or repaints. CSS
  animations there are cancelled. Web Animations made by script keep their
  timing and still resolve `finished`, but the page only wakes when they are
  due to end. Before, every frame of such an animation relaid out and
  repainted the whole page. Reddit's hidden share-button and video-player
  spinners kept the renderer at 98% of a core while the page sat idle; full
  relayouts there drop from about 3 a second to almost none.
* JavaScript: `toLocaleString`, `toLocaleDateString` and
  `Intl.DateTimeFormat` with numeric fields put the day, month and year in
  the locale's order with its separators, and use the locale's hour cycle.
  Every locale but English got "12 2, 2026, 7:37:05 PM": the numeric date
  was assembled in English order, and the hour cycle was 12-hour unless
  the locale was German or Japanese. German now gives "02.12.2026,
  19:37:05" and French "02/12/2026 19:37:05". Of 17 common locales, 10
  format a default `toLocaleString()` exactly as Chrome (1 before) and 15
  a two-digit time (4 before); the others differ only in zero padding,
  which Chrome takes from CLDR data the engine does not carry.
* Debian: the package builds in unstable. Its `rustc` build
  dependency is 1.99 instead of 1.100, with a `debian/patches` patch that
  lowers the version check in `meson.build` to match; unstable ships rustc
  1.99.1, which builds the HTML and URL parsers unchanged. 1.0.53+ds-1 was
  uploaded to mentors.debian.net this way.
* IndexedDB: databases open when the profile path goes through a symbolic
  link, such as a home directory or `XDG_DATA_HOME` that is a link, or a
  profile under macOS's `/tmp` or `/var/folders`. Every `indexedDB.open()`
  failed there with an UnknownError, because the database is opened with
  SQLite's no-follow flag, which refuses a link anywhere in the path. The
  profile directory is now resolved first; a link put in place of the
  database file itself is still refused. discord.com and youtube.com
  logged 1 and 3 failed opens on such a profile, now none.
* Java package: the Maven build uses current plugins (compiler 3.16.0,
  jar 3.5.1, source 3.4.0, javadoc 3.12.0, gpg 3.2.8 and the Central
  publishing plugin 0.12.0). The javadoc jar no longer carries the
  DejaVu web fonts newer JDKs add to generated documentation, and is
  0.6 MB instead of 4.6 MB.
* JavaScript: `Intl.NumberFormat` and `Intl.DateTimeFormat` pick the
  digits a locale uses by default as Chrome does. Numbers in Arabic for
  Egypt and Saudi Arabia, Persian, Bengali and Marathi used Latin digits
  with the locale's separators ("1٬234٫5"), while dates in Hindi, Tamil,
  Telugu, Thai and other Indian and Southeast Asian languages used native
  digits where Chrome uses Latin ones. The numbering system resolved for
  35 common locales now matches Chrome for all of them (9 before).
* JavaScript: `Map` and `Set` use upstream QuickJS's new implementation
  (the engine moves on to upstream `1febd3c`). A map keeps its records in
  one array instead of one allocation per entry, and deleted entries are
  compacted away while iterators keep their place. A script that fills a
  million-entry `Map` and `Set` and then reads, deletes, re-inserts and
  iterates them peaks at 123 MB instead of 166 MB and runs its loop in
  0.43 s instead of 0.81 s. The heap hardening
  carries over: the record array and hash table are compressed fields,
  every record index is bounded before use, and a `WeakMap` value that
  refers to its own key is still collected. Proxy invariant checks test
  the target's extensibility through `IsExtensible`, so a target that is
  itself a proxy is asked.
* JavaScript: QuickJS moves to upstream `802848b`, seventeen commits newer.
  `Object.isFrozen` and `Object.isSealed` no longer leak when a property
  lookup throws and test extensibility first, in the standard's order;
  `indexOf` and `includes` are correct when converting
  the start index grows the array; `at`, `with`, `toReversed`, `toSorted`
  and `toSpliced` read elements without a `[[HasProperty]]` check; a
  function with a destructuring rest parameter reports the right `length`;
  array destructuring at module top level exports its names; and a direct
  `eval` is limited in how many closure variables it may capture. Long
  loops in the array functions can be interrupted by upstream's own checks.
* CSS: `font-variant-caps` (and `font-variant: small-caps`) is drawn for
  block text, not only inside an inline element, and its other values work:
  `all-small-caps`, `petite-caps`, `all-petite-caps`, `unicase` and
  `titling-caps`. A font without small capitals gets them synthesized as
  Chrome does: lowercase letters become capitals at 0.7 of the font size,
  and spaces keep the full size. A small-caps heading in Arial is now
  203.86 px wide where Chrome gives 203.88 px; before it was drawn in
  ordinary lowercase.

1.0.53:
======
* `<details>`: a `<summary>` line has the height of its text again, and
  its disclosure triangle is drawn as Chrome draws it, 1.06em wide. The
  triangle was a text glyph that Arial and most web fonts lack, and the
  fallback font that drew it made every summary line 21 px tall at 16 px
  instead of 18 px, pushing everything below a `<details>` down.
* Performance: fallback font sorts and font matches cost less. Fonts with
  many family names, such as the 380 instances of the macOS system font
  with 31 localized names each, are scored through copies that keep only
  the names the pattern mentions, and the font set is copied once for all
  fontconfig jobs instead of once per job. Sorting time per page drops by
  about a quarter (CNN 35 to 26 ms, the New York Times 43 to 33 ms), and
  main-thread CPU to first paint by 2 to 6 % on news front pages.
* Forms: `<progress>` and `<meter>` take Chrome's default size, 10em and
  5em wide by 1em tall and lowered by 0.2em, and honour a `width` or
  `height` from CSS. Both were the width of twelve spaces whatever the
  page asked for, so a 300 px progress bar showed about 50 px wide.
* Linux: the browser no longer crashes at startup on a Wayland compositor
  that offers linux-dmabuf version 6, such as KWin in current Plasma, when
  it runs on GTK 4.15 to 4.19. The AppImage bundles GTK 4.18, so since
  1.0.52, which made it run natively on Wayland, it did not start on
  CachyOS's Plasma session (#1357). Those GTK releases bind the newest
  linux-dmabuf version a compositor offers, and a version 6 compositor no
  longer sends the `main_device` event that GTK waits for before it
  records a format tranche, so GTK dereferenced a NULL pointer while it
  opened the display. Before GTK starts, the browser now reads the
  compositor's linux-dmabuf version and, on those GTK releases, opens its
  window through XWayland instead, as the AppImage did before 1.0.52.
  GTK 4.20 and newer cap the version they bind and keep running on
  Wayland, and a `GDK_BACKEND` the user sets still decides.
* Performance: pages built from web components with shadow DOM parse each
  distinct stylesheet once instead of once per component. Shadow styles
  were scoped by rewriting their selectors with an id unique to each host,
  so 400 components carrying the same 300 KB `<style>`, as Reddit's do,
  meant 400 parses: 2.2 GB of memory and 5 s before the first frame on a
  page that reproduces it, now 218 MB and 0.3 s. A shadow style is now
  scoped by a token derived from its text, which every host that carries
  that text lists, and large style elements with the same scoped text
  share one parsed sheet.
* CSS: `@namespace` prefixes work in selectors, and a selector with an
  undeclared prefix is dropped as Chrome drops it. A prefix such as
  `svg|circle` never matched, so `:not(svg|*)` matched every element, and
  the reset `#didomi-host :not(svg|*) { all: unset }` of the Didomi
  consent dialog, whose `@namespace` rule comes too late in its sheet to
  count, applied to every element of the dialog: its logo, headings and
  lists lost their layout on Yahoo and the other sites that use it.
  `@namespace` is honoured only before the other rules of a sheet.
* Text decoration: underlines, dotted and dashed lines and line-through
  stay on their text in a paragraph whose lines have different heights,
  such as a line holding an inline-block or a picture. They were placed by
  the text library's own line positions instead of the lines as laid out,
  so on anthropic.com the underline of "research" ran through the word,
  and on Yahoo's consent dialog a link's underline struck the line below.
  Checkboxes, radio buttons and range sliders in such paragraphs sit on
  the baseline of their line as well.
* Performance: pages paint their first frame 22 % sooner (summed over 58
  frozen sites, faster on 56 of them, up to 39 % on Naver and 37 % on ESPN
  and Wikipedia). Fontconfig scored every installed font, 2,668 on a stock
  macOS, for each family, weight and size a page uses, and layout waited
  for it: about 1.4 ms a match and 168 matches on AP News. A match now
  scores only the fonts that carry a family the pattern binds strongly,
  each with only the family names the pattern mentions, and then matches
  the winner alone, so it picks and prepares the same font as before.
  `NS_PANGO_FAMILY_INDEX=verify` matches both ways and warns on any
  difference; `NS_PANGO_FAMILY_INDEX=0` turns the index off.
* IndexedDB: 34 more web-platform-tests pass in every global (126 test
  files). A cursor now sees records that were deleted or changed after it
  was opened, instead of walking a copy made at the start. Using a deleted
  object store or index throws `InvalidStateError`, and that check, the
  inactive-transaction check and the key check now come in the standard
  order. `success` events reach capturing listeners on the transaction and
  the database, `abort` fires after `abort()` returns, and
  `deleteDatabase()` reports the old version in its `success` event.
  `db.transaction()` throws while an upgrade is running, a connection closed
  during its upgrade ends the open request with `AbortError`,
  `continuePrimaryKey()` rejects a position at or before the cursor,
  `getAll()` and `getAllKeys()` range-check `count` and reject invalid keys,
  and `keyPath` returns the same array each time.
* Multi-column layout: a paragraph of plain text in a `column-count` or
  `columns` container is split across its columns again. Its lines were all
  drawn in the last column, starting above the container and running over
  whatever followed, with the first column empty.
* Windows build: MinGW64 toolchains whose headers target a Windows
  version before 10 1607 compile again; the right-click menu reads the
  system DPI through `GetDeviceCaps` instead of `GetDpiForSystem`.
* Forms: a date field has a calendar. Clicking `<input type=date>` opens a
  month grid under the field, in the system language and starting on
  Monday; the arrows change the month, a click on a day sets the value
  and fires `input` and `change`, and `Escape` or a second click on the
  field closes it. Typing the date still works. Time, month, week and
  datetime-local fields have no picker yet.
* Canvas: a path with points millions of pixels outside the canvas no longer
  crashes the tab. Cairo keeps path points in fixed point and overflowed
  beyond about 8.4 million device pixels, so `fill()` or `clip()` of such a
  path, drawn directly, under a large `setTransform` or through `Path2D`,
  crashed the renderer. Path points are now held within 2.1 million device
  pixels, where Cairo also fills such long edges on the right side; points
  inside that range are unchanged. The headless smoke test draws these
  paths and checks the pixels on both sides of the long edge.
* Quirks mode: pages without a doctype get more of the layout old sites
  rely on. `html` and `body` fill the viewport when their height is auto,
  and a percentage height resolves through auto-height ancestors, so
  `height: 100%` layouts work. A bare number is a pixel length
  (`width: 120`) and six or three hex digits are a colour
  (`color: ff0000`) on the properties the Quirks standard lists; neither
  applies in standards mode, to `CSS.supports()` or to `element.style`.
  Pages with a transitional doctype (limited-quirks mode) now get the
  line-height quirk, so an image in a table cell no longer leaves a gap
  below it. Class and id selectors still match case-sensitively.
* Tables: three faults in automatic table layout are fixed. Column widths
  now account for the slots a `rowspan` cell occupies in later rows; before,
  the cells of those rows were measured against the wrong columns. A cell
  with `colspan` only widens its columns by what they lack, shared in
  proportion to their content, instead of forcing each to an equal share of
  its width. A row with a percentage `height` takes that share of a table
  with a set height.
* Forms: date, time, month, week and datetime-local inputs show their current
  value. They painted the `value` attribute, so a value set by script was
  not shown and a field without the attribute stayed at `____-__-__`.
* docs: the README is checked against the tree and shortened. The
  dependency tables move to `docs/Dependencies.md`; the download table gains
  the AppImage; the HTML conformance tally, the line counts and the
  description of the local Safe Browsing list are corrected.
* Packaging: the `.deb` no longer carries private copies of libavif and the
  AV1 libraries behind it (libaom, dav1d, rav1e, SVT-AV1, libyuv and
  others). They are ordinary dependencies again, so the distribution's
  security updates reach them; each `.deb` is already built for one
  distribution release, which was the only reason to bundle them. The one
  library still shipped inside is `libwgpu_native.so`, which no
  distribution packages. The libcurl dependency now asks for 8.11, the
  version the build requires, instead of the 7.86 that symbol versions
  suggested, and the package installs the Safe Browsing fallback list.
* Packaging: the `INSTALL.md` in the Linux zip is corrected. Its install
  step keeps the whole folder together (renderer, audio helper, WebGPU
  library and `share/`) instead of copying only the main binary; the
  requirements list GStreamer and SDL 3; it points at the released AppImage
  instead of calling one future work; a glibc build no longer shows an
  Alpine command; and WebGPU is described as on by default. The zip now
  also carries the Safe Browsing fallback list.
* `URL.searchParams` no longer depends on the page's global
  `URLSearchParams`. A script that replaced the global (JetStream's sqlite3
  workload sets it to `Map`) got `undefined` or an object whose methods
  threw "Illegal invocation". `URL` and `URLSearchParams` now keep the
  constructors and prototypes each realm started with, in frames too.
* New `--kiosk` option: the window opens chromeless, with no title bar, tab
  bar, toolbar, status text or window frame, showing only the page. Ported
  from eliot-akira's Weststar change (nordstjernen-web/weststar-sdl-browser#2).
* Release workflow: the AppImage smoke test loads its page from a `data:`
  URL. It used a file in `~/Downloads`, which a headless run can no longer
  read since it is sandboxed like a tab renderer, so the 1.0.52 AppImage
  job failed.

1.0.52:
======
* Build: the browser shell links the thread library explicitly. The FreeBSD
  build failed at link time with an undefined `pthread_create` from the
  thread-dump signal handler.
* Performance: retiring the realm of a removed or replaced frame no longer
  looks up the constructor of every detached node wrapper's prototype. The
  owning realm is found once per prototype during the walk, which a
  Speedometer run of many iterations performs after each one.
* Performance: Speedometer 3.1 runs about 9% faster on its six slowest
  suites on Windows (`docs/Benchmarking.md` has the numbers).
  `document.elementFromPoint` no longer shapes the text of every inline box
  on the page to look for form controls, only of the boxes that hold one.
  `for-in` and `Object.keys` no longer search the list of realms for every
  object they enumerate. The collections forced when a frame's realm is
  retired or orphaned nodes are swept now wait 20 times as long as the last
  one took, instead of running every 250 ms whatever they cost. On Windows
  the renderer process uses the segment heap.
* Security: an external SVG `<use href>` inside a framed document is now
  checked against that frame's own URL. It was checked against the page that
  embeds the frame, so a cross-origin frame could make the browser fetch an
  SVG file of the embedding site and read the size of any element in it,
  including the width of its text. A frame can now reference SVG files of
  its own origin, which it could not before; a sandboxed frame with an
  opaque origin can reference none.
* docs: the security review reports are removed from the tree.
* Security: a layered CSS value whose first layer is a keyword and whose
  later layer uses a font-relative unit, such as
  `background-size: contain, 2em 3em` or `mask-size: cover, 1em 1em`, no
  longer corrupts the heap. Resolving the units copied the first layer
  together with the pointer to its keyword text, so the computed style and
  the style sheet both owned the same string: it was freed with the first
  element's style, read again for the next element the rule matched and
  freed a second time, which crashed the renderer. The copy now takes its
  own keyword or URL text, and its own grid-area and animation names.
* Audio: the vendored minimp3 decoder moves to upstream `48e3a08`
  (2026-11-22). It clears the scratch buffers it used to read
  uninitialised (the intensity-stereo positions and the full granule
  buffer), stops treating trailing zero bytes or an ID3v1 tag as a broken
  sync so short `.mp3` files with a tag at the end are found, and accepts
  files with fewer frames than the sync window. NS keeps its own bound on
  the short-block scalefactor loop instead of upstream's
  `__builtin_unreachable()` hint, so a malformed frame cannot write past
  the table.
* JavaScript: the QuickJS engine moves to upstream master `2519774`
  (2026-11-23), nineteen commits of fixes. Array allocations and
  reallocations throughout the engine now check their size for overflow
  (#535, #536); a function with more than 65533 block scopes raises an
  InternalError; `instanceof` through a deep chain of bound functions and
  the `JS_IteratorNext` fast path check for stack overflow; a `with`
  branch polls for interrupts; `Function.prototype.toString` works on a
  revoked callable proxy and reads no `name` through a proxy;
  destructuring such as `({a 1} = x)` is a SyntaxError; failures in
  `Promise.allSettled()`/`any()`, `for-in` setup and prototype changes no
  longer leak; `Iterator.from` wrappers return the inner result as-is.
  Three fixes NS carried (scope limit, `Math.sumPrecise` overflow, in-place
  concatenation of atoms) are now upstream's and were dropped from the fork.
* Layout: an `<img>` without a source (no `src`, `srcset` or lazy-load
  `data-src`) no longer widens a shrink-to-fit box around it.
  It has no natural size and lays out 0px wide, but NS counted it as
  200px when measuring the box's min- and max-content width, so a flex
  item, float, inline-block or absolutely positioned box holding it grew
  to 200px or to the image's `max-width`: a flex item with only
  `<img style="display:block;max-width:60px">` in it was 60px wide where
  Chrome makes it 0px. An image whose source failed to load measures
  0px too, as in Chrome. A CSS table (`display: table`) with an auto width
  whose cells have no content width also took the whole line instead of
  shrinking to its spacing, borders and padding, like Chrome. An
  auto-width table now also keeps the width its context gives it: its
  `min-width`, its `flex: 1` size, or the width it stretches to in a grid
  area or a column flex container. Before, `<table style="flex:1">` with
  one short cell in a 600px flex row was only as wide as its text.
* Layout: a positioned box with both `left` and `right` set now follows
  `right` when its containing block is right-to-left, like Chrome. When
  the two cannot both hold, CSS drops `right` in a left-to-right block and
  `left` in a right-to-left one, but NS always kept `left`: a 50px wide
  absolutely positioned box with `left: 10px; right: 10px` in a 200px
  `direction: rtl` parent sat 10px from the left edge instead of 10px
  from the right, and a `position: relative` box with `left: 1in;
  right: 1in` there moved right instead of left. The same holds for
  boxes positioned against the viewport of a page with `<body dir="rtl">`
  (the viewport takes its direction from `<body>`, as in Chrome), for
  centred boxes too wide for their space, for relatively positioned
  inline text and for blocks inside an inline of the other direction.
  `justify-self: self-start` and `self-end` on such a box now follow the
  box's own direction instead of always the left edge.
* Dependencies: the Android build moves to Gradle 9.9.3 and the Android
  Gradle Plugin 9.5.3, and the Windows CI to msys2/setup-msys2 v2.34.0.
  The meson wraps (PDF.js, Wuffs, wgpu-native, WAMR, SIMDe), the pinned
  FFmpeg, the NDK and the Android dependency sysroot were already at
  their latest releases.
* XHTML: an SVG or MathML element written with a namespace prefix, such
  as `<svg:svg>` in an XHTML page, now renders like in Chrome. NS kept the
  prefix in the element name, so `svg` selectors and the SVG and MathML
  layout never saw an `<svg:svg>` or `<m:math>` and they drew as empty
  inlines or plain text; the `<svg:rect>` children of an `<svg:svg>` now
  paint and a prefixed formula lays out as MathML. `tagName`, `outerHTML`
  and `XMLSerializer` still write `svg:svg`, and prefixed elements in other
  namespaces stay unstyled and inert. 26 more CSS 2.1 positioning
  reftests pass.
* Video: sound and picture stay together. The picture's clock is held back
  while it waits for more of a stream, but the sound kept playing, and
  nothing brought the two back in line afterwards, so each wait left the
  sound further ahead; the sound also started late by however long its
  helper took to begin. On a YouTube video the two were between 3.4 s and
  2.9 s apart either way. The sound is now paused while the picture has
  been held for more than a quarter second and re-aligned when it resumes,
  and the position the audio helper reports is compared with the video
  clock: more than a quarter second apart, the sound is sought to the
  picture, at most every two seconds. The same video now stays within
  0.23 s.
* A playing video with sound no longer repaints the page four times a
  second. Every status line from the audio helper, including its position
  report, marked the page for repainting even when it belonged to a
  `<video>` and changed nothing on screen.
* Layout: an iframe with `width: auto` and `height: auto` is now
  300x150 like in Chrome, the default size of a replaced element. In
  normal flow it stretched to its container, and absolutely positioned
  it shrank to the 22x14 of its empty document, where
  `justify-self: normal` also stretched it like a block. An
  `aspect-ratio`, grid stretch, or `justify-self: stretch` with both
  insets set still makes it fill the available width. A uniform solid
  square border is now filled as one ring, so no hairline of a box
  underneath shows through its corners.
* Layout: text generated by `::before` or `::after` with a larger font
  now makes its line as tall as Chrome does. The generated text kept the
  line height of the element it belongs to, so its big glyphs spilled
  out of a line that stayed short: `div::before { font-size: 30px;
  content: "10" }` on a 16px div gave a 23px tall div instead of 36px,
  and the next line overlapped the number. The generated text now uses
  its own `line-height`, computed from its own font size.
  On 52 saved real-site pages, 9 more elements match Chrome.
* WebGL: a command format for running GL in a separate GPU process instead
  of the renderer, `src/gpu_wire.c`. It frames commands as 16-byte-aligned
  records of a fixed struct and its inline data, and decodes them as input
  from an untrusted process: every reserved byte must be zero, structs are
  copied out of the payload, and each data span is bounds-checked, with
  element spans of an exact size and alignment and string spans ending in
  a NUL. Nothing uses it yet; it is the first step of moving GL out of the
  sandboxed renderer (see `docs/webgl.md`).
* `overflow: hidden` on a box that is zero pixels wide because an ancestor
  has an explicit zero width now clips its contents. The painter skips the
  clip of a zero-sized box unless that size was asked for, and it only
  looked at the box's own `width`, so an auto-width `overflow: hidden`
  box inside a `width: 0` parent let its absolutely positioned children
  show. On YouTube the collapsed volume slider was drawn across the time
  display.
* A script that changes the inline `transform` of an element nobody can see
  no longer repaints the page. Such a write was already applied without a
  relayout, but it still asked for a repaint of the whole visible page each
  time. A video player keeps moving its progress bar while its controls
  are faded out to `opacity: 0`, about ten times a second, so watching a
  video repainted the page continuously. A transform write on an element
  whose own or an ancestor's computed opacity is 0 now skips the repaint:
  on a page writing a transform 60 times a second to such an element, tile
  repaints fell from 344 to 7 in six seconds.
* WebGL: the size and bounds arithmetic that keeps pages from reading or
  writing past their buffers (pixel transfer sizes under the pack and
  unpack state, image flips, vertex attribute coverage, index ranges and
  the largest index drawn, uniform buffer ranges) now lives in its own
  file, `src/webgl_validate.c`, which calls neither GL nor the JS engine.
  `src/webgl.c` reads the GL state and passes it in, so every check can be
  read, and audited, apart from the GL bridge. Behaviour is unchanged,
  except that rounding a row up to the unpack alignment is now
  overflow-checked too.
* Linux: AAC audio (YouTube and other MP4/MSE sources) no longer plays in
  short bursts with silence between them. The GStreamer decoder runs on
  its own thread, and the audio helper pushed a whole batch of packets
  without waiting for the decoded sound, so most of it stayed inside the
  decoder until the page appended more data: a video started silent for
  up to 20 seconds, played a few seconds at a time, and went quiet for a
  minute or more once the site had buffered enough and stopped appending.
  The helper now waits for the output of what it has queued.
* A playing video, and its sound, now keep going while the browser window
  is minimised or covered. The page was ticked only from the GTK frame
  clock, which a Wayland compositor stops while a window is not shown, so
  the page froze and the audio ran out. A hidden window is now ticked
  from a timer ten times a second.
* Linux sandbox: the renderer's seccomp filter now lets `setpriority`,
  `sched_setaffinity`, `sched_setscheduler`, `sched_setparam` and
  `sched_setattr` act only on the calling thread or the renderer itself.
  They were allowed for any process id, so a compromised renderer could
  lower the priority of, or pin to one CPU, every other process of the
  user, including the browser shell.
* External stylesheets now pick their character encoding from the byte
  order mark, the `charset` in the `Content-Type` header, `@charset`, the
  `charset` attribute of the `<link>` or, for `@import`, the encoding of
  the sheet that imports it, in that order. A stylesheet loaded through
  `<link>` or `@import` was always read as UTF-8: a UTF-8 byte order mark
  stayed in front of the first selector and broke the first rule, UTF-16
  sheets came out as garbage, and `@charset "iso-8859-1";`,
  `@charset "shift-jis";` or a header charset was ignored, so a rule such
  as `.tést { color: green }` saved in a Latin-1 sheet never matched
  `class="tést"`. A U+0000 in such a sheet now becomes U+FFFD as in
  UTF-8 sheets, and Subresource Integrity is checked against the bytes as
  they arrived. A sheet with none of these hints, including one imported
  from a `<style>` element, is still read as UTF-8 rather than in the
  encoding of the page that refers to it; that fallback is not done yet.
* CSS: generated content that shows a counter now numbers and styles it
  like Chrome. A counter created by `counter-reset` or `counter-increment`
  on an element or its `::before` is now scoped to that element's children
  and following siblings, nested counters of the same name stack for
  `counters()`, which now joins them with its separator, and a sibling's
  counter no longer replaces one inherited from the parent. `counter-set`
  now applies too. Before, every counter of a name was one flat number for
  the whole page: `counters(item, ".")` in a nested list showed "2"
  instead of "1.1", and `div::before { counter-increment: n }` on three
  sibling divs counted 1, 2, 3 instead of 1, 1, 1. `counter()` and
  `counters()` also now know the predefined `disc`, `circle`, `square`,
  `disclosure-open`, `disclosure-closed`, `armenian`, `upper-armenian`,
  `lower-armenian` and `georgian` styles, so `counter(c, disc)` shows a
  bullet and `counter(c, armenian)` shows "Ա" instead of a digit.
* Text generated by `::before` and `::after` on an inline element now
  takes its own colour, font size, weight, style and stretch. It used the colour and font of the
  element it belongs to, so with `a::before { content: attr(title);
  color: green }` the generated text came out in the link's colour, and
  a bigger, bold or italic `::before` inside a `<span>` stayed at the
  span's size and weight. The generated text is now its own inline box,
  as on block elements: it also keeps its own `line-height`,
  `vertical-align`, border and background, so a large bullet with
  `line-height: 1em` leaves the height of its line alone, as in Chrome.
  A `::first-line` colour still reaches generated text that has no
  colour of its own, and a line-through or overline drawn across the
  generated text keeps the colour of the element that carries it.
  Across the frozen sitebench snapshots 52 more elements match Chrome.
* Security: a page could read the DOM of a cross-origin iframe.
  `document.getItems()` walked into embedded frame documents and ignored
  its `this`, so the embedder got wrappers for the frame's microdata items
  and, through them, the whole frame document; the legacy named-element
  exposure and the internal media lookup walked into frames the same way.
  All three now stop at frame boundaries, and `getItems()` searches only
  the document it is called on. As a backstop, the engine now refuses to
  hand script a wrapper for a node whose document is not same-origin with
  the calling realm (sandboxed documents count as their own opaque origin).
  The engine's own work, such as dispatching input into a frame, is not
  affected.
* Security: a frame's old JavaScript realm kept running after the frame
  navigated, to finish pending fetches and promise jobs, but lost its
  identity: its URL, origin and sandbox flags then came from the top-level
  document or from whatever document happened to be current. Nothing
  cancelled that pending work. A cross-origin or sandboxed frame could so
  send `fetch`, XHR or beacon requests as the embedding page, with its
  cookies and referrer, and read the responses; a `fetch` saved from an
  iframe's initial `about:blank` window could likewise act as a
  cross-origin document loaded into it later. Each realm now records its
  URL and sandbox flags when it is created, a realm is retired as soon as
  its frame's document is replaced (or when a navigation loads a document
  that runs no script), and a retired realm is refused `fetch`, XHR,
  WebSocket, EventSource, `sendBeacon`, `fetchLater`, workers, service
  worker registration, dynamic `import()`, cookies, `localStorage` /
  `sessionStorage`, top-level navigation and permission-gated features. A
  realm that is not the main one never falls back to the top document's
  URL or origin any more. The initial `about:blank` window of a frame is
  still reused for its first same-origin document, as HTML requires.
* Security: the cross-origin window proxies read `closed` and `length`,
  called `close()`, `focus()` and `blur()`, set `location` and posted
  messages through properties of the other window that its page can
  redefine, while the caller's document was still the current one. A frame
  that overrode `window.focus` (or the embedder, for `parent.focus()` from
  the frame) thus ran code with the other side's document current and could
  read its DOM. The proxies now call engine functions captured when the
  realm is created, which resolve the target window to its frame natively;
  as a side effect `length` reports the target's own frame count (it
  reported the embedder's) and `closed` turns true once the frame is
  removed. Document methods such as `getElementById`, `querySelector`,
  `getItems`, `title` and `head` now throw `TypeError: Illegal invocation`
  when called on something that is not a node, and otherwise derive the
  document from the calling realm instead of the engine's current
  document; `input.list` and microdata `itemref` look in the element's own
  tree.
* Security: headless runs (`--headless`, `--dump`, `--eval`, `--export`,
  `--wpt`, and the npm and pip launchers) now apply the same Linux sandbox
  as a tab renderer, by calling the same function. Before, a compromised
  headless engine could read the whole `~/.config`, `~/.local/share`,
  `~/.cache` and `/run`, write to `$XDG_RUNTIME_DIR`, the state directory
  that holds the remote-control token, `~/Downloads` and the config file,
  and open UNIX sockets such as the session D-Bus. It now reads only the
  profile directories a tab renderer reads, writes only the cookie, data
  and cache directories plus the output files named on the command line,
  cannot create UNIX sockets or SysV IPC, and loses executable memory and
  `memfd_create` when WebGL and WebGPU are off. Headless no longer opens
  the browsing history. Renderers started by `--webdriver` now read the
  config read-only like a tab's. `--enable-webgpu` now also takes effect
  for headless and WebDriver runs, and a renderer whose WebGPU is forced on
  that way keeps the GPU access WebGPU needs even when WebGL and WebGPU
  are off in Settings. Because headless may no longer start programs, the
  undocumented `NS_HEADLESS_RENDERER` mode, where headless drives a
  separate renderer process, now fails on macOS as it already did on Linux
  and Windows; the macOS CI smoke test drives the bundled renderer through
  `--webdriver` instead.
* WebDriver: `--webdriver` started from the macOS app bundle or a Windows
  install now points its renderers at the bundled fontconfig and CA
  certificates, as the windowed and headless browser already did. Without
  Homebrew, a macOS WebDriver renderer failed with "Fontconfig error:
  Cannot load default config file" and fell back to the system's CA store
  or none.
* Layout: table cells placed directly in a table or a row group next to
  real rows are now wrapped in an anonymous row and laid out, as CSS 2.1
  asks. They were dropped and collapsed to 0x0 whenever the table also had
  a row or row group, so a `display: table` with two loose
  `display: table-cell` children followed by a `display: table-row-group`
  showed only the group's row; both rows now show, like in Chrome. Rows,
  row groups and cells placed directly inside a table cell now get their
  own anonymous table inside that cell instead of vanishing or being
  moved out of it.
* Packaging: the Arch Linux package builds release 1.0.51. It was still on
  1.0.36 and lacked `rust` in `makedepends`, so a clean chroot could not
  build it once the HTML and URL parsers moved to Rust. `packaging/arch/update.sh
  <tag>` now points the recipe at a release, and the new `arch` CI workflow
  builds, namcap-checks, installs and smoke-tests the package in an Arch
  container on recipe changes, weekly and on every tag.

1.0.51:
======
* `::first-letter` now lays out like Chrome. A large first letter only
  changed the font of the glyph: the line kept the height of the
  paragraph text, so a 36 px drop letter overlapped the line above, and
  `line-height`, `float` and backgrounds on it were ignored. The letter
  also skipped the punctuation around it, so in `"(T)est"` only the `T`
  grew. The first letter is now its own inline box that grows the line,
  takes its `line-height` and paints its background; `float: left` turns
  it into a real drop cap that the text wraps beside; it includes the
  punctuation and spaces before the letter and the closing punctuation
  after it, as CSS Pseudo-Elements 4 defines; a whole emoji, flag or
  Devanagari conjunct counts as one letter; the marker of an inside list
  item stays outside the letter; `letter-spacing` and `vertical-align`
  on the letter apply; and a letter that is not floated keeps the
  colour of an enclosing link or coloured span and moves with a
  `position: relative` span. 353 more first-letter tests of the CSS 2
  suite pass.
* Security: clicking a box that is the root of a 3D-transformed subtree
  with its own background or border no longer overflows the renderer's
  stack. The 3D hit test picked the box's own quad, hit-tested the box,
  and that re-entered the 3D pick for the same box without end; the
  renderer crashed and the tab reloaded. On Google Maps this made the
  Layers button reload the page instead of switching to satellite view.
* WebGL: `getContext("webgl")` on a canvas that already has a WebGL 2
  context returns `null`, as does `getContext("webgl2")` on a WebGL 1
  canvas. Both returned the existing context of the other version, so
  script probing for one version got the other.
* Headless: `--device-scale=N` sets the device pixel ratio the page sees
  (`devicePixelRatio`, resolution media queries), for reproducing HiDPI
  layouts without a HiDPI screen.
* Security: private browsing no longer writes anything to disk. Each
  private-mode process made a `nordstjernen-private-XXXXXX` directory in
  the temporary directory holding a copy of the HSTS list (hosts from the
  normal profile) and removed it only on a clean exit, so killed renderers
  left one behind every time; on Windows, a process without `TEMP`/`TMP`
  put them in the root of the drive, where other users can read them.
  Private mode now reads the HSTS list read-only and keeps what it learns
  in memory.
* An absolutely positioned box with `top: auto` inside a flex or grid
  item sits at the top of its parent, not below the items beside it. Its
  static position took the bottom of every earlier box in the document,
  including sibling items laid out next to it, so on Bing the "matprat.no"
  line of a sponsored result fell onto the result's title.
* CSS validation is stricter where it was too lenient: a `calc()` that
  resolves to a plain number is no longer a valid length (`width: calc(0)`),
  border, outline and column-rule widths, `outline-offset` and
  `column-width` reject percentages, and `background-image`,
  `list-style-image` and `mask-image` reject values that are not images
  (`0`, `3.14%`, `calc(2 + 3)`). `CSS.supports()` agrees. CSS Typed OM
  builds on this: `styleMap.set()` throws for values of the wrong type,
  named colors reify as `CSSStyleValue`, and dashed identifiers as
  `CSSKeywordValue`; it now passes 11,400 of the 12,336
  `css/css-typed-om` subtests.
* CSS Typed OM: `CSSStyleValue` and its numeric, math, keyword, unparsed,
  image, transform and color subclasses, the `CSS.px()`-style unit
  factories, `element.attributeStyleMap`, `CSSStyleRule.styleMap` and
  `element.computedStyleMap()`. The maps read and write through the
  existing CSSOM; `computedStyleMap()` reports computed rather than
  resolved values, without forcing a layout. Scripts and frameworks that
  feature-detect Typed OM now take their native path. It passes 11,162
  of the 12,336 web-platform-tests subtests in `css/css-typed-om`.
* Huge sizes saturate at 33,554,400 px, the largest size Chrome lays
  out, instead of breaking layout. An extreme `aspect-ratio`
  (`1e-160 / 1e160`), a length such as `height: 1e30px`, a grid track of
  `1e308px`, a percentage like `1e30%` or a `flex-grow` of `1e308` gave
  boxes infinite or NaN sizes and positions: the content after them was
  laid out at 0 px, and `offsetHeight`, `offsetTop`, `clientWidth`,
  `scrollHeight` and the other integer geometry properties read
  -2147483648 through an out-of-range float-to-int conversion, which is
  undefined behaviour in C. Lengths, percentages and grid tracks now
  saturate when styles are computed, as `calc()` results already did;
  aspect ratios, the sizes they give and flex factors saturate in
  layout; and the integer geometry properties clamp to the same limit.
  Text layout also no longer overflows Pango's integer units for boxes
  wider than about 2 million px.
* Security: a class change on an element with a long class list took
  time quadratic in its length. Style invalidation looked up every added
  or removed class name by scanning the whole other list, before asking
  whether any rule uses the name, so one script-driven change to a
  270 KB list of 40,000 names held the renderer for 46 seconds. The
  lookups now ask the rule index first and scan the other list only when
  it is at most 1 KB; a longer list counts the name as changed, which at
  worst restyles what did not need it. The same change takes 16 ms.
* Performance: a class change no longer restyles the whole subtree just
  because the page has an attribute selector on `class` somewhere
  (`[class*="col-"]`, `[class^="icon"]`). One such selector switched off
  the check that skips class names no rule uses, and queued the
  invalidation set for the `class` attribute on every change. Both now
  test the attribute selectors against the old and the new value, and
  only count when one of them gives a different answer. Only the tokens
  that were added or removed are looked up, not every class of the
  element. Toggling a class that no rule uses on `<html>` of the frozen
  CNN front page takes 1.2 ms where it took 132 ms (Chrome: 2.7 ms).
* Grid: a `1fr` row in a grid with a definite height no longer grows to
  the content of an item that has `min-height: 0`, an explicit
  `min-height`, or a scrollable overflow. Such an item has no automatic
  minimum size, so the row keeps its share of the grid and the item
  scrolls or overflows inside it. The row took the full content height,
  which pushed the rows below it out of the grid. The app shell of
  open.spotify.com (`auto auto 1fr auto` rows around a scrolling
  sidebar) fits the window again; 45 more elements there match Chrome.
* Grid: an `auto` column keeps the min-content width of its items when
  the grid is too narrow for all its columns. The column was shrunk to
  0 px, so its text was laid out in no width at all and hung out of an
  empty box. With `120px auto` in a 100 px wide grid the second column is
  as wide as its longest word, as in Chrome. An item with `min-width: 0`
  or a scrollable overflow still lets the column shrink to nothing.
* Flex: the items of a row flex container whose height comes from
  `aspect-ratio` stretch to that height. The container got its height
  from the ratio after layout, but the line was sized by its content, so
  empty items were 0 px tall and `align-items: center` centred in a line
  of content height. `min-height` and `max-height` limit the ratio height
  as they do for the box.
* A border with a style but no declared width is `medium`, 3 px.
  `border-style: solid` alone drew nothing, because a missing width
  counted as 0, and `getComputedStyle()` reported `0px`. A side whose
  style is `none` or `hidden` stays at 0. The story list on mozilla.org
  gets its 3 px side borders back; 14 more elements there match Chrome.
  A table's `frame` attribute without a `border` attribute draws `thin`
  (1 px) borders, as in Chrome, rather than taking that 3 px default.
* Border shorthands accept a math function as the width: `border-left:
  max(1px, .0625rem) solid red`, `border: calc(1px + 1px) solid`, and the
  same in `border-inline`, `border-block`, `outline` and `column-rule`.
  The width token was only
  recognised when it was a plain length, so a `max()`, `min()`, `clamp()`
  or `calc()` width was dropped: the side shorthands then drew the
  default 3 px border, and `border-inline` / `border-block` drew none.
  `border-inline` and `border-block` also take `thin`, `medium` and
  `thick` now. github.com writes its 1 px grid lines this way; 178 more
  elements there match Chrome.
* `<br>` has a box for scripts: `getBoundingClientRect()` returns a
  rectangle of zero width at the end of its line, as tall as the line's
  text, and `getClientRects()` returns that one rectangle. Both were
  empty, at 0, 0, so code that reads the position of a line break
  (caret and selection helpers, editors) saw it at the top left corner of
  the page. `offsetWidth` and `offsetHeight` stay 0, as in Chrome.
* Security: resolving a link, `src`, `action` or `data` URL with
  non-ASCII query text in a legacy-encoded page read the document's
  encoding through page-visible properties (`document.characterSet`,
  `ownerDocument`). A page that redefined one of them as a getter could
  change the attribute being resolved from inside that getter and free
  the string the resolver was still reading. The encoding now comes
  from the document's own data property or the charset the page was
  decoded with, and no page script runs during URL resolution.
* An inline flex or grid container whose first item is a childless box
  (an icon: an `<svg>`, an `<img>`, a `<canvas>`, an empty element) sits
  on the baseline that item gives it, the item's bottom edge. The
  container had no baseline of its own and was placed by its bottom
  margin edge, which made its line up to 6 px taller. Icon buttons of the
  form `display: inline-grid; align-items: center` around an `<svg>` no
  longer stretch the row they are in; 63 more elements on anthropic.com
  match Chrome.
* `getComputedStyle()`: `word-spacing` is a length, so `normal` reads as
  `0px` (it was `normal`, which `parseFloat()` turns into `NaN`). An
  absolutely positioned child of a flex or grid container reports
  `min-width` and `min-height` as `0px`, not `auto`: it is not a flex or
  grid item, so it has no automatic minimum size.
* Memory: a CSS value takes the room its kind needs. Every value was
  2,704 bytes, the size of the largest kind (a grid track list), so a
  keyword, a length or a colour cost as much as 24 grid tracks. Those now
  take 264 bytes; shadows, gradients, transforms, track lists, grid areas
  and animation lists keep their contents in a separate allocation of the
  size they need. A front page keeps 8,000 to
  19,000 values alive, so the renderer's peak memory drops by 9 to 18 %
  (median over 12 frozen sites 175 MB to 151 MB, AP News 326 MB to
  273 MB), and less memory to clear makes the load about 2 % cheaper.
* Grid: a grid item with an `auto` left or right margin and no width is
  as wide as its content and the margin takes the rest of the area, so
  `margin: 0 auto` centres it. The item was stretched across its area
  and the `auto` margins counted as 0, which only worked when a
  `max-width` happened to stop it. The centred headings on zoom.com sit
  where Chrome puts them.
* `flex-flow` sets both of its longhands. `flex-flow: wrap` only set
  `flex-wrap` and left an earlier `flex-direction: column` in place, where
  the shorthand must reset the direction to `row`; `flex-flow: column`
  likewise kept an earlier `flex-wrap: wrap`. A value with two directions,
  two wrap keywords or an unknown word is now invalid as a whole instead
  of being applied in part. The event cards in the marquee on github.com
  put the repository name and the date on one line again, and 50 more
  elements on the CNN front page match Chrome.
* Grid: a grid that is stretched by its parent (a grid item in a `1fr`
  row, a stretched flex item, a box sized by its insets) stretches its
  own `auto` rows to that height. The stretched height was used to size
  `fr` rows but not to hand the free space to `auto` rows, so an item in
  the nested grid stayed as tall as its content: 0 px for an empty tile.
  The grey and coloured tiles of the repository grid in the github.com
  footer are painted again.
* `calc()` divides a length by a length, as CSS Values 4 allows. The
  result is a number, so `calc(16px * (100vw / 1280px))` and the usual
  fluid type formula
  `clamp(20px, 20px + (48px - 20px) * (100vw - 390px) / (1920px - 390px), 48px)`
  now work. A divisor with a unit used to make the whole declaration
  invalid, so the property kept its inherited or initial value: every
  heading on anthropic.com came out at 16 px. Lengths can also be
  multiplied as long as the units cancel by the end, a percentage can be
  divided by a percentage, and em by em. A result that depends on a
  viewport unit still follows the viewport when the window is resized.
* A percentage height inside a box that gets its height from
  `aspect-ratio` resolves against the height the box really has. Two
  cases were wrong. `max-height` and `min-height` of the ratio box were
  ignored, so a child with `height: 100%` in a 2 / 1 box limited to
  100 px came out 150 px tall. And a ratio box whose own `height` is a
  percentage that cannot be resolved (the parent has no height) left its
  children without a basis, so they fell back to their content height.
  The hero collage on the Pinterest front page is 600 px tall as in
  Chrome, where it was 641 px and cropped differently.
* A shrink-to-fit box (absolutely positioned, floated, inline-block, a
  flex item or a table cell) whose inline-block child has a percentage
  `min-width` is as wide as its content again. While the parent was being
  measured, the child's `min-width: 100%` was resolved against the width
  available to the parent, so the child reported that whole width and the
  parent filled its containing block. A percentage `min-width` cannot be
  resolved while the parent's own width is still being worked out, so the
  child now counts with its content width there. The tooltips of the JW
  Player controls on weather.com are 20 px wide as in Chrome, where they
  were 660 px.
* `offsetParent` is `null` for an element that has no box: one with
  `display: none` or inside such an element, one with `display: contents`,
  and one that is not in the document. It is also `null` for `<body>`.
  All of these returned an ancestor, usually `<body>`, so the common
  visibility test `el.offsetParent !== null` saw hidden elements as
  visible.
* `getBoundingClientRect()`, `getClientRects()` and the `offset*`
  properties of a `display: contents` element inside an inline element
  report no box. The element's text still belongs to the line of the
  inline parent, and its extent was returned as if it were the element's
  own box. Chrome returns an empty rectangle and an empty list.
* Grid: a grid item with a percentage height no longer takes that
  percentage of the whole grid while the rows are being sized. Its row
  has no height yet at that point, so the percentage counts as `auto`,
  and the item is laid out again against its row afterwards (images
  too). An item with `height: 100%` in the first of two `1fr` rows used
  to become as tall as the grid and push the second row out. The product
  tiles on the Amazon front page show their four pictures again instead
  of two stretched ones.
* Grid: the rows of a `box-sizing: border-box` grid with a height are
  sized against its content height. They were sized against the whole
  border box, so in a 100 px tall grid with 10 px padding two `1fr` rows
  were 50 px each and ran 20 px past the padding, `50%` rows likewise,
  and `repeat(auto-fill, 20px)` made one row too many.
* `aspect-ratio` on a `box-sizing: border-box` box sets the ratio of the
  border box. The height was computed from the content width alone, so a
  400 px wide box with `aspect-ratio: 2 / 1`, 10 px padding and a 5 px
  border was 215 px tall where it should be 200 px. `auto <ratio>` keeps
  working on the content box, which is what Chrome does. Blocks, column
  flex containers and the percentage heights of their children all use
  the same height now.
* Grid: the rows of a grid whose height comes from `aspect-ratio` fill
  that height. The ratio gave the box its height, but the rows were sized
  as if the height were indefinite: `1fr` rows and percentage rows of
  empty items came out 0 px tall, and `auto` rows were not stretched. The
  height from the ratio, limited by `min-height` and `max-height`, now
  counts as the definite height the rows are sized against. The tiles of
  the repository grid in the github.com footer are 77 px tall as in
  Chrome, where they were 57 px.
* `aspect-ratio` accepts math functions for its two numbers, as in
  `aspect-ratio: calc(var(--w) * var(--cols)) / calc(var(--h) * var(--rows))`.
  Only plain numbers were read, so such a declaration was dropped and the
  box got no ratio. The repository grid in the footer of github.com is
  written this way and was 82 px too short. A negative result counts as 0,
  as in Chrome.
* Grid: `min()`, `max()` and `clamp()` in a track size resolve their
  percentages against the grid container. They were evaluated once, when
  the style sheet was parsed, against the viewport width, so
  `max(340px, 33.33% - 16px)` in a 1,216 px grid came out 411 px wide
  where Chrome gives 389 px, and `minmax(min(100%, 300px), 1fr)` never
  shrank below 300 px in a narrow container. The function is kept with
  the track and evaluated at layout, in column and row templates,
  `minmax()`, `fit-content()`, `repeat()` and the `grid-auto-*`
  properties. In a grid with no definite height, a row sized by such a
  function, by a percentage or by `calc()` with a percentage is first
  sized as `auto` and then resolved against the height that gives, for
  implicit rows as well. On the frozen CNN front page 715 more elements
  land where Chrome puts them.
* Grid: a track list whose tracks are not separated by white space, as
  minifiers write it (`minmax(0,1fr)340px`, `100px[mid]1fr`,
  `repeat(2,100px)minmax(0,1fr)`), is read as the same tracks as with
  spaces. A function used to take everything up to the next space as part
  of itself, so the declaration was dropped and the grid fell back to one
  column. The CNN front page lays its lead story and its right-hand rail
  out side by side again.
* Module scripts: an empty module no longer crashes the renderer. Since
  empty modules were accepted, a response with no body handed the engine a
  NULL source and `import()` of an empty file (the WPT `fetch/metadata`,
  `import-maps` and `resource-timing` module tests) killed the process. Blob
  and PDF.js modules are now copied into a NUL-terminated buffer before
  compiling, since the parser reads one byte past the given length.
* docs: second full WPT run (`docs/wpt-full-report-2026-11-22.md`):
  14,149 fully passing files (+2,253), 44.4 % file-weighted (+7.2 points),
  `encoding/` at 92 %; flags a reproducible crash in module-script loading.
* Legacy encodings: pages in Shift_JIS, EUC-JP, ISO-2022-JP, EUC-KR,
  Big5, GBK and the single-byte encodings now behave as their charset
  says. `document.characterSet` reports the encoding the page was decoded
  with instead of always "UTF-8"; a declared encoding that iconv cannot
  convert in one pass (an EUC-JP or Big5 page with one bad byte) is
  decoded with the closest WHATWG codec, replacing only the bad bytes,
  instead of falling through to a guess; and form submissions, link and
  `src`/`action`/`data` URLs and `location` navigations encode non-ASCII
  query text in the document's encoding, writing unmappable characters
  as `&#NNNN;`, as the URL and HTML standards specify. `window.frames`,
  `window.length` and `window.visualViewport` can be replaced by
  assignment like other `[Replaceable]` attributes: a page script with
  `var frames = …` at top level silently kept the WindowProxy, which
  stalled every legacy-encoding form test in WPT. WPT `encoding/`: about
  102,000 → 1,097,838 of 1,152,413 subtests; 584 form tests no longer
  time out.
* Documentation reviewed against the tree. Stale build instructions are
  corrected (GStreamer, FFmpeg, Rust and the fetched wraps in the distro
  guides, the Fedora nightly stage, renamed build options), and the
  architecture, security-model, WebAssembly, threading and compatibility
  documents describe what 1.0.51 does: shared memory under cross-origin
  isolation, WebAssembly threads and exceptions, OS media decoders, one
  IPC parser. Seven outdated documents are removed, with what was still
  true moved into `docs/quickjs.md`, `docs/Debian.md` and
  `docs/security-model.md`: the code-review and modernization reports,
  `quickjs-bellard-default.md`, `vendored-engine-updates.md`,
  `wpt-fast-scores.md`, `Debian-inclusion.md` and `tab-isolation.md`.
* The optional Rust port of the renderer IPC parser (`-Dipc_rust`,
  `src/ipc_http_rs/`) is removed. It was off by default, built by no CI
  job, and had not followed the C parser since it was added: the response
  struct has six fields it lacked, so a build with the option enabled
  stopped at start-up on its own struct-size check. The C parser in
  `src/ipc_http.c` is the only implementation again.
* Security: WebGL no longer hands a page graphics memory it did not write.
  `bufferData(size)` left every buffer except an element array
  uninitialised, `texStorage2D` / `texStorage3D` and
  `renderbufferStorage` allocated without clearing, and a resized canvas
  kept whatever the driver gave it; `getBufferSubData` and `readPixels`
  then returned stale bytes from earlier buffers and textures. All of
  these now start as zeros. `texStorage2D` / `texStorage3D` accept only
  the sized and compressed formats WebGL 2 defines.
* Security: only real loopback addresses count as loopback. A hostname
  that merely starts with `127.`, such as `127.example.com`, was treated
  as a trustworthy origin over plain http: it could register a service
  worker, and the address bar showed it without the "Not secure" chip.
  The engine and the shell now share one check that parses the address,
  so `localhost`, `*.localhost`, `127.0.0.0/8` and `::1` qualify and
  nothing else does.
* Security: a cross-origin frame or window can no longer reach another
  document's global object through an exception. Calls made through a
  cross-origin window (`postMessage`, `location.href`, `location.replace`,
  `close`, `focus`, `blur`) ran natives of the target document, and an
  error they threw was created in the target's realm: its
  `constructor.constructor` was that document's `Function`, which gave
  the caller full access to it. Such errors are now re-created in the
  caller's realm, and `postMessage` argument errors are thrown there in
  the first place.
* Security: Web Audio no longer reads past an AudioParam's automation
  array. The event count is a script-writable property, and a count of
  2^30 wrapped the bounds check to zero, so `cancelAndHoldAtTime` and the
  render path walked memory beyond the array and returned a value from it
  to the page. The count is now clamped to the 4096-event limit and
  compared without multiplying.
* IndexedDB: a single database may now grow to the origin's storage limit
  (1 GiB) instead of stopping at 256 MiB. SuperTuxKart's Medium texture
  quality failed to start after Low had been played: both data bundles
  are cached in one database and the Medium chunks hit the per-database
  cap. `navigator.storage.estimate()` now reports the origin's real
  IndexedDB usage and that limit as its quota, instead of 0 and 2 GiB.
* WebGL: an `#extension` directive for an extension the browser does not
  expose is an error only with `require`, as GLSL ES specifies; `enable`,
  `warn` and `disable` pass to the glslang validator, which warns. gl4es
  starts its fixed-function shaders with
  `#extension GL_EXT_shader_non_constant_global_initializers : enable`, so
  every one of them failed to compile in Qwasm (Quake).
* Regular expressions may have up to 65535 capture groups instead of 255.
  rspack's CSS chunk loader tests chunk ids with an alternation of more
  than 255 groups, so Discord's web client failed with "SyntaxError: too
  many captures" and showed a blank page; its invite pages now render.
* `document.open()` on a frame's document aborts the frame's pending
  navigation, as HTML specifies: the written document stays, and closing
  it fires the frame's `load` event. A frame whose `src` was still
  loading had its written document replaced when the fetch finished. A
  later `src` change navigates as usual. Acid3 95 → 96.
* Live `Range`s follow DOM mutations again: removing a node moves a
  boundary point inside it to the removal point, and inserting before a
  boundary shifts it. The polyfill wrapped `appendChild`, `insertBefore`,
  `removeChild` and `replaceChild` before the realm setup re-laid the
  DOM methods onto their final prototypes, which replaced the wrappers;
  the wrapping now runs after that setup and keeps each method's
  attributes. Acid3 94 → 95.
* `DOMException` carries the legacy code constants (`INDEX_SIZE_ERR` = 1
  through `DATA_CLONE_ERR` = 25) on the interface and its prototype, as
  Web IDL defines, in place of non-standard `…Error_CODE` names. Acid3
  92 → 94.
* Settings: "Clear browsing data…" works again. It asked through
  `window.confirm()`, which a page cannot show and which returns false,
  so the click did nothing. The button now confirms in place: the first
  click turns it into "Click again to clear", the second clears cookies,
  cache and site storage, and the browser then asks before erasing
  history. A failed request is reported instead of claiming success.
* Build: the engine library reuses the platform library's objects instead
  of compiling its eleven shared sources a second time; the icon and
  translation directories install whole, so a new language or icon needs
  no meson.build change; the meson summary lists every optional feature.
* Remote-control (MCP) screenshots no longer show faint lines across the
  page every 256 device pixels. The capture composited the page tiles at
  CSS-pixel scale, where tile edges fall inside a pixel; it now renders at
  the display's device scale, where they line up as on screen, and
  scales the finished image down.
* WebGL 2: the overloads that take a view plus `srcOffset` (and a length)
  work: `uniform*v` and `uniformMatrix*fv` (which now also honour
  `transpose` in WebGL 2), `bufferData`, `bufferSubData`,
  `getBufferSubData`, `texImage2D/3D`, `texSubImage2D/3D`, `readPixels`
  and the compressed texture uploads. They used the whole view, so every
  Emscripten build, which passes the entire wasm heap with an offset,
  failed its uniform uploads and drew nothing. A range outside the view
  is `INVALID_VALUE`. SuperTuxKart's WebAssembly port now renders.
* Web Audio: `PannerNode` has `positionX/Y/Z` and `orientationX/Y/Z`
  AudioParams, the distance and cone attributes and the legacy
  `setPosition`/`setOrientation`, and `AudioContext.listener` is an
  `AudioListener` with `positionX/Y/Z`, `forwardX/Y/Z`, `upX/Y/Z`,
  `setPosition` and `setOrientation`. Emscripten's OpenAL layer threw on
  the missing methods and stopped the game loop.
* Long WebAssembly work is no longer halted as runaway script: time spent
  executing wasm does not count toward the 60-second page JavaScript
  limit, which a game initializing in the interpreter exceeded.
* Headless PNG and PDF captures honour cross-origin isolation like the
  browser, and an error thrown in a `requestAnimationFrame` callback is
  logged with its stack. `WebAssembly.Module` and `WebAssembly.Instance`
  objects carry their `Symbol.toStringTag`.
* WebAssembly threads: `new WebAssembly.Memory({shared: true, ...})`
  makes a shared memory whose `buffer` is a `SharedArrayBuffer` over the
  wasm linear memory (reserved up to its maximum, capped at 1 GiB, so it
  never moves). A module that imports a shared memory adopts it, so the
  page and its workers run instances of the same module on one memory,
  with the atomic instructions and `memory.atomic.wait32/64`/`notify`
  working across threads. A shared `WebAssembly.Memory` (from a
  cross-origin isolated page) and a `WebAssembly.Module` can be posted to
  workers; the module is shared, not recompiled. Importing a non-shared
  memory where a shared one is declared, or the reverse, is a
  `LinkError`.
* WebAssembly runs on WAMR 2.4.6, the upstream security release: it
  bounds-checks guest pointers in `realloc`, `module_malloc` and the
  libc-builtin `strtol`/`strtoul`, validates the entry signatures used by
  thread start, and fixes a loader crash on a bad constant expression.
* WebAssembly exception handling: modules built with Emscripten's
  `-fwasm-exceptions` (the original try/catch/throw/rethrow/delegate
  proposal with a tag section) now load and run in WAMR's fast
  interpreter, so SIMD keeps working. The loader records each `try` as
  a handler range with its `catch` clauses and the frame slots that
  receive the payload, and a throw unwinds frame by frame to the
  innermost match. `WebAssembly.Tag` and `WebAssembly.Exception`
  (`is()`, `getArg()`, `traceStack`) are available, tags can be
  imported and exported, an exception that leaves wasm reaches JS as a
  `WebAssembly.Exception`, and one thrown from JS (or any JS error
  passing through an import) can be caught by wasm and rethrown
  unchanged. Traps stay uncatchable.
* Cross-origin isolation: a top-level document served over HTTPS (or
  from localhost) with `Cross-Origin-Opener-Policy: same-origin` and
  `Cross-Origin-Embedder-Policy: require-corp` (or `credentialless`) is
  cross-origin isolated. `crossOriginIsolated` is then true and
  `SharedArrayBuffer` is exposed, in the page and in the dedicated
  workers it starts; everywhere else it stays hidden. Such a document can
  no longer pull in cross-origin `no-cors` subresources that do not opt
  in with `Cross-Origin-Resource-Policy`, and that header is now honoured
  on every page: `same-origin` and `same-site` resources are refused to
  other origins and sites.
* `SharedArrayBuffer` is shared, not copied, by `postMessage` between a
  page and its workers, with reference-counted backing memory in the JS
  heap cage. `Atomics.wait` blocks in workers, and `Atomics.notify` wakes
  waiters in other threads.
* Windows: `Atomics.wait` with a timeout returned `"timed-out"` at once,
  because the wait computed its deadline on a clock the condition
  variable does not use.
* Form submission follows the HTML entry-list and encoding rules.
  `new FormData(form)` and every submission build the entry list the
  spec way: file inputs contribute their `File`s (an empty file when
  none is chosen), a hidden `_charset_` field carries the encoding,
  `dirname` adds the text direction, controls inside a `<datalist>` are
  skipped, and the `formdata` event fires so listeners can change the
  entries (re-entrant construction is refused). `enctype` and
  `formenctype` are honoured: `multipart/form-data` and `text/plain` are
  sent as such instead of always url-encoding, names and values get
  CRLF newline normalisation, and a non-UTF-8 `accept-charset` or page
  encoding turns unmappable characters into `&#N;` references. A GET
  submission replaces the action URL's query and keeps its fragment,
  `input.files` can be assigned, and `new FormDataEvent()` requires and
  exposes `formData`. Forms that target a named iframe, or live inside
  one, now navigate that frame in the headless and WPT drivers too.
* `<img>` elements inserted by `innerHTML`, cloned from a `<template>`
  or created by `cloneNode` now start loading as soon as they join the
  document, so `complete`, `naturalWidth` and `naturalHeight` are right
  and the document `load` event waits for them. `srcset` and
  `<picture>` images load the source the engine selects, and the
  spec's relevant mutations reload an image: setting `src` (even to the
  same value), `srcset`, `sizes` or `width`, a change of `crossorigin`
  or `referrerpolicy` state, and moving it into or out of a `<picture>`
  or editing that picture's `<source>` elements.
* PDF export: `--export=pdf:FILE` saves the page as a paged PDF, laid
  out with print media at the `@page` size and margins, without opening
  a window or needing `--headless` (ported from Northstar). It writes
  only the finished file, creates a missing folder, and is rejected with
  a hint for anything other than `pdf:FILE`. The command line now uses
  the same writer as `ns_browser_render_pdf`, so `--dump=print:` gains
  link annotations, the outline and the document title. Every element
  with an `id` gets a named destination, so a contents page whose links
  are `#fragment`s jumps to the right page and position; relative links
  are resolved against the page URL instead of being dropped.
* CSS module scripts: `import sheet from "./x.css" with { type: "css" }`
  (and the `import()` form) loads a `text/css` resource and exports a
  constructable `CSSStyleSheet`, ready for `adoptedStyleSheets`. Other
  MIME types are refused, and workers reject CSS modules without
  fetching them, as the spec requires. External `<script type="module">`
  files must now be served with a JavaScript MIME type; anything else
  fires `error` instead of being run.
* Workers fire `unhandledrejection` and `rejectionhandled`. A dedicated
  or shared worker only logged unhandled promise rejections; it now
  tracks them like a window does, dispatches the events on the worker
  global (`onunhandledrejection` included, cancelable, with `promise`
  and `reason`), and exposes the `PromiseRejectionEvent` constructor.
* Module scripts follow the fetch rules of the HTML spec. A module or
  `import()` whose response has an HTTP error status (404, 500, …) now
  fails instead of being run, so `import()` rejects and an error page
  served as JavaScript or JSON is never executed. A `<script
  type="module">` whose module graph cannot be fetched (a missing or
  refused dependency, a wrong MIME type, a CORS failure) fires `error`
  at the element instead of nothing, and an empty module file is a
  valid, empty module. `import.meta.resolve()` resolves a specifier
  against the module's URL and the import map.
* `<iframe loading="lazy">` frames load. A lazy frame that started off
  screen was hidden by the user-agent style sheet until it loaded, so it
  had no box, never came into view and stayed blank for good, even when
  it was at the top of the page (many video and map embeds use
  `loading="lazy"`). Deferred frames now keep their normal box, load
  once the page is scrolled within 1500 px of them (the window's scroll
  position counts, not only the root box's), load at once when
  `loading` is removed or set to `eager`, and a `src` set from script
  on a lazy frame that has not loaded yet is deferred the same way.
* `import()` in code compiled from a string resolves relative specifiers
  as the HTML spec says instead of failing with "module specifier must be
  absolute" or "no function filename for import()": `eval` and
  `Function` code uses the URL of the script that created it,
  `setTimeout`/`setInterval` strings use the URL of the script that
  scheduled them, and event-handler attributes and other code with no
  script URL use the document's base URL (a worker's URL in workers).
  Errors in timer strings started by a cross-origin script are still
  reported in full, as the spec requires.
* HTML drag and drop works inside a page. Pressing on a `draggable="true"`
  element, a link or an image and moving the mouse starts a drag:
  `dragstart` (cancelable, with the link or image address preset as
  `text/uri-list` and `text/plain`), then `drag` at the source and
  `dragenter`/`dragleave`/`dragover` at the element under the pointer,
  and on release `drop` where the last `dragover` accepted the drop,
  followed by `dragend` with the negotiated `dropEffect`. Mouse and
  pointer events are held back while the drag runs. `DataTransfer` keeps
  the spec's data store modes (writable only during `dragstart`,
  readable during `drop`, otherwise only its types are visible) and
  ignores invalid `dropEffect`/`effectAllowed` values. Text fields,
  `<select>` and editable content never start a drag, and in the window
  the mouse has to move 8 pixels first, so an unsteady click on a link
  still follows it. Sortable lists, kanban boards and other drag-and-drop
  page UIs now work, and 117 more `html/editing` web-platform-tests pass.
* Fragment navigation follows the HTML spec in the engine itself, so it
  behaves the same in the window, headless and the WPT runner. Setting
  `location.hash`, assigning a `#fragment` URL or following a
  same-document link scrolls to the target synchronously (by id, then
  `<a name>`, then the percent-decoded fragment, with `#top` and an empty
  fragment scrolling to the top), updates `:target`, and focuses the
  target or, when it is not focusable, the viewport. `hashchange` is
  fired as a task instead of synchronously from inside the setter, so
  `oldURL`/`newURL` are right when the hash changes twice in a row and a
  handler that changes the hash again gets its own event. Each fragment
  navigation adds a session-history entry (`location.replace()` replaces
  it), `history.back()`/`forward()` between them fire `hashchange` and
  restore the entry's scroll position before it unless
  `history.scrollRestoration` is `manual`, and `document.URL` and
  `documentURI` follow fragment navigations, `pushState` and
  `replaceState`. The `location.hash` setter percent-encodes the value,
  replaces lone surrogates, and does nothing when the fragment would not
  change. 38 more `html/browsers` tests pass.
* The `Origin` interface from the HTML standard: `new Origin()` makes a
  fresh opaque origin, `Origin.from()` extracts one from a URL string, a
  `URL`, another `Origin`, the global object (window or worker), a
  same-origin window, a trusted `MessageEvent` or an `<a>`/`<area>`
  link, and `opaque`, `isSameOrigin()` and `isSameSite()` compare them
  (same site by scheme and registrable domain from the public suffix
  list; opaque origins only match themselves). 285 more
  `html/browsers/origin` subtests pass.
* Canvas layers: `beginLayer()` and `endLayer()` on the 2D context and
  `OffscreenCanvasRenderingContext2D`. A layer is drawn into its own
  group with alpha, compositing and shadows reset, and `endLayer()`
  composites it onto the canvas with the states that were current at
  `beginLayer()`, so a group of shapes can be faded or shadowed as one.
  `restore()` and `endLayer()` throw `InvalidStateError` when they do not
  match the open layer or `save()`, `reset()` closes open layers, and
  reading pixels from a canvas with an open layer (`getImageData`,
  `putImageData`, `drawImage`/`createPattern`/`createImageBitmap` with
  it as the source, `toDataURL`, `toBlob`, `convertToBlob`,
  `transferToImageBitmap`) throws `InvalidStateError`. `reset()` also
  unwinds the `save()` stack it used to leave behind. 54 more canvas
  web-platform-tests pass.
* `roundRect()` on the 2D context and `Path2D` follows the spec: radii
  given as `DOMPoint`s or `{x, y}` dictionaries draw elliptical corners
  (they were read as plain numbers, so the corners came out square),
  any iterable is accepted as the radii list, an empty list, more than
  four radii or a negative radius throw a `RangeError`, a non-finite
  argument makes the call a no-op instead of drawing, radii too large
  for the rectangle are scaled down together, a negative width or height
  keeps each radius on its own corner and reverses the winding, and the
  call ends with a new subpath at (x, y). 90 more canvas
  web-platform-tests pass.
* Canvas 2D shadows are drawn for shapes outside the canvas whose shadow
  is offset onto it, for `drawImage()`, and for the transparent parts of
  gradients and patterns. The shadow used to be rendered into a
  canvas-sized buffer, so a shape drawn above the canvas with
  `shadowOffsetY` lost its shadow, and images cast none at all. The
  shadow is now a Gaussian blur (three box passes, σ = `shadowBlur`/2,
  no 64 px cap) of the shape's alpha over the region that lands on the
  canvas, composited with the current operator and clip; strokes keep
  their caps, joins and dashes in the shadow. `drawImage()` no longer
  discards the path being built. 90 more canvas web-platform-tests
  pass.
* The AppImage runs natively on Wayland. linuxdeploy's GTK hook forced
  `GDK_BACKEND=x11`, so the browser always went through XWayland and did
  not start at all on a Wayland session without it; `pack-appimage.sh`
  now drops that line. The hook also records the host's own values of
  the variables it points into the bundle (`GTK_PATH`, `GTK_THEME`,
  `XDG_DATA_DIRS`, `GSETTINGS_SCHEMA_DIR`, …), and opening a finished
  download restores them, and clears `APPDIR`/`APPIMAGE`, for the app it
  launches, so that app no longer loads the bundle's GTK modules, schemas
  and forced Adwaita theme.
* Fixed a renderer crash when the JavaScript heap ran out of memory while
  IndexedDB was building query results (the `interleaved-cursors`
  web-platform-tests). Setting a property on a primitive with no
  prototype, such as the exception value an out-of-memory allocation
  returns, read through a null prototype that the caged heap does not
  decode as `NULL`. The engine now checks the prototype's tag, and the
  IndexedDB backend propagates allocation failures instead of dropping
  them.
* `grid-template-areas` rows are split into cells as the grid spec
  tokenizes them, so a minified row such as `". .main. ."` is five
  cells, not four with a `.main.` name. lichess.org's page grid is
  written that way, and its lobby was squeezed into a narrow column
  drawn over the side panel, with the game boards missing. Areas that
  are not rectangles, or that use characters outside names and `.`, now
  make the declaration invalid, and `element.style` gives the rows in
  their canonical form.
* A `url()` in a custom property keeps the author's quoting when it is
  made absolute. Scripts read such values back as text: lichess.org cuts
  `url(` and `)` off its piece variables, and the quotes we added landed
  in the image address, so no chess piece loaded.
* Service workers: `ServiceWorker`, `ServiceWorkerRegistration` and
  `NavigationPreloadManager` are window interfaces, so testharness.js
  recognises a registered worker and `fetch_tests_from_worker` runs the
  `.any.serviceworker.html` variants (686 tests that all timed out). The
  service worker scope keeps the real Cache Storage, `Request` and
  `Response` instead of replacing them with stubs.
* Networking: an HTTP/1.x response with neither `Content-Length` nor
  `Transfer-Encoding` ends at connection close, so a TLS server that closes
  without `close_notify` no longer turns the whole page into a fetch error
  (OpenSSL's "unexpected eof"). Framed responses still fail when truncated.
  This unblocked 3,731 `.https` web-platform-tests that never loaded.
* `scripts/wpt-full.py --paths-from=FILE` reads test paths or URLs from a
  file, one per line, to rerun a list of tests.
* npm package: on x86_64 Linux with glibc 2.39 or newer (Ubuntu 24.04,
  Debian 13, Fedora 40 and newer) `nordstjernen-browser` installs the
  release AppImage, checked against `SHA256SUMS` and unpacked so no FUSE
  is needed, instead of compiling for minutes. It falls back to the
  source build when a host library is missing or the AppImage does not
  start.
* npm package: the source-build preflight checks for rustc 1.100 and
  libcurl 8.11, as meson does, so Ubuntu 24.04 is told what is missing
  before the download instead of failing in `meson setup`; glslang counts
  as installed when its header is (Arch ships no `glslang.pc`), so WebGL
  is no longer dropped there. The README names the supported
  distributions correctly, lists Rust in the install commands, and
  explains npm 12's `--allow-scripts`.
* npm package: `prepack` pins the SHA-256 of the release AppImage and the
  macOS `.dmg` in the package, as it already did for the source tarball,
  so installing no longer trusts the release's `SHA256SUMS`. A failed
  AppImage download falls back to the source build, downloads show their
  progress and are hashed as they stream, and the host-library check
  counts only 64-bit libraries. Tested on Ubuntu 24.04, Debian 13 and
  Fedora 40, 41 and 42.

1.0.50:
======
* `android/scripts/build-deps.sh` hands meson the rustc found first on the
  shell's PATH by absolute path, so on Windows a rustup toolchain with the
  Android targets wins over MSYS2's own rustc (which has no Android std).
* The right-click menu no longer scrolls or vanishes. When GTK lays it out
  taller than it measured it, the menu grows to its full height instead of
  showing a scrollbar, and near the bottom of the window or screen it opens
  upwards rather than being squeezed into the room below the pointer
  (which on Windows left a thin strip or no menu at all). The main menu
  button gets the same fit.
* about:start shows a larger logo (60 px) above the title
  "Nordstjernen Browser".
* New animated logo on about:start and about:about: the 2027 artwork (a
  serif N crossed by the north star inside a golden orbit) with a pulsing
  star, a comet circling the orbit and twinkling background stars, as a
  36-frame, 128 px looping GIF (`nordstjernen.gif` and the embedded copy
  in `src/about_logo_gif.h`).
* Web Audio AudioParam automation works: `setValueAtTime()`, the linear
  and exponential ramps, `setTargetAtTime()`, `setValueCurveAtTime()`
  and the cancel methods were no-ops, so LogicEmu's music note component
  played at gain 0 and stayed silent. Params are evaluated at the start
  of each rendered chunk, and passed events are dropped. Assigning
  `value` cancels pending automation, and a ramp with no earlier event
  starts at the current time. A realtime oscillator now carries its
  phase from chunk to chunk, so a changing frequency no longer clicks.
* WPT harness: `--wpt-batch` keeps one headless browser running and reads
  test URLs from stdin (optionally prefixed with a timeout in ms), printing
  `WPT BEGIN`/`WPT END rc=N` around each report; cookies, the HTTP cache and
  preloads are cleared between tests. `--wpt` now runs in private mode, so
  test cookies, localStorage and IndexedDB never reach the user's profile,
  and skips the fixed 400 ms settle (the result poll already ticks timers,
  frames and layout). The hook switches testharness.js to
  `explicit_timeout` and, at the driver's deadline, calls its `timeout()`,
  so a stuck test reports its finished subtests instead of nothing. The new
  `scripts/wpt-full.py` runs every testharness URL in a checkout's
  `MANIFEST.json` (workers, variants, HTTPS and HTTP/2 included) in
  parallel through those batch browsers, resumably; short tests cost about
  0.1 s instead of 0.8 s, and per-file results match the old harness.
* An open drop-down list (a `<select>`'s options or `<datalist>`
  suggestions) is painted above the rest of the page, and its rows take
  clicks there, as a native popup does. A later positioned element drew
  over it: LogicEmu's title band hid part of its colour scheme menu, and
  the hidden rows could not be picked.
* A fixed element with a transform is no longer cut off. Its layer was
  sized from where the element sits before the transform moves it, so
  a dialog centred with `top: 50%; transform: translate(-50%, -50%)` lost
  its top half: LogicEmu's import box showed no text.
* `scripts/build-logo-gif.sh` passes `-loop 0` and the frame files to
  `convert` as separate arguments again; a missing space had joined them.
* macOS: `scripts/build-ffmpeg-lgpl.sh` stopped at once under the bash 3.2
  that macOS ships (`CROSS[@]: unbound variable`: an empty array expanded
  under `set -u`), and the macOS workflow then built without FFmpeg, so
  WebM was skipped there. The script now expands the array in a form bash
  3.2 accepts. Past that, the build failed to link on Apple silicon
  (`_ff_tx_codelet_list_float_x86` undefined): the script passed
  `--enable-x86asm` on every architecture, and on arm64 FFmpeg then
  compiled references to x86 code it never builds. It no longer passes
  it; FFmpeg still uses nasm on x86 by default, and `NS_FFMPEG_NOASM=1`
  still turns it off.
* Windows and macOS: VP9 and AV1 video decode on the GPU through FFmpeg's
  hardware decoders, D3D11VA on Windows and VideoToolbox on macOS. The
  bundled LGPL FFmpeg gains the `vp9_d3d11va`/`av1_d3d11va` and
  `vp9_videotoolbox`/`av1_videotoolbox` hwaccels and FFmpeg's native AV1
  decoder, and the renderer copies each GPU frame back for the usual
  conversion. Where the GPU has the decoder (a D3D11 `VP9_VLD_Profile0` or
  `AV1_VLD_Profile0` profile, or `VTIsHardwareDecodeSupported`),
  `canPlayType()` and `MediaSource.isTypeSupported()` accept `vp09` and
  `av01`, so YouTube serves VP9 or AV1, with its resolutions above 1080p,
  instead of H.264.
  Before, both platforms refused VP9 whenever the OS had an H.264 decoder,
  and decoded it in software otherwise; AV1 did not play at all. A stream
  the GPU cannot take falls back to software VP9, and
  `NS_MEDIA_NO_HW_DECODER=1` turns the path off. AV1 is no longer reported
  as playable where the only AV1 decoder is FFmpeg's GPU-only one.
* Windows and macOS packages: the minimal LGPL FFmpeg that
  `scripts/build-ffmpeg-lgpl.sh` builds moves from 9.0.2 to 9.1
  (libavcodec 63.24, libavformat 63.16, libavutil 61.19). The library
  majors are unchanged, so the configure line and the libav code stay as
  they are; the script now pins 9.1 and keeps 9.0.2 as the fallback
  checksum. Linux builds keep using the distribution's FFmpeg (6.0 or newer).
* README: the test262 row reports Bellard's QuickJS (18 known failures of
  53,021); the old 0-of-82,248 figure was the removed quickjs-ng fork's.
  The line count, the WebAssembly runtime and the dependency section
  (Wuffs, WAMR and PDF.js are downloaded by meson wraps) are updated.
* `polyfills.js` loses 500 lines of fallbacks the engine already provides
  natively in windows and workers: the ES2022–2024 `Array`, `Object`,
  `Promise`, `Map` and `String` methods, `Symbol.dispose`, `URL.parse` and
  `URL.canParse`, `URLSearchParams`, `AbortController`/`AbortSignal`,
  `structuredClone`, `queueMicrotask` and `Event.composedPath`, plus a
  second, simpler `MediaMetadata`/`navigator.mediaSession` fallback that
  the full one always pre-empted. Their guards were never true, so
  nothing changes for pages.
* Wuffs and WAMR are no longer committed. Meson fetches the pinned
  upstream releases (Wuffs 0.4.0-alpha.12, WAMR 2.4.5) through
  `subprojects/wuffs.wrap` and `subprojects/wamr.wrap` and applies the
  local changes from `subprojects/packagefiles/`; the built sources are
  byte-identical to the old copies. About 173,000 lines leave the tree.
  Offline package builds take the tarballs from `subprojects/packagecache/`:
  `scripts/fetch-wrap-sources.sh` (formerly `fetch-pdfjs.sh`) fetches all
  three wrap sources for Debian, and the RPM, Arch and Alpine recipes list
  them as sources.
* The quickjs-ng fork (`src/quickjs/`) and the `-Dquickjs` build option
  are gone; the in-tree fork of Bellard's QuickJS is the only JavaScript
  engine. About 183,000 lines leave the tree, along with the scripts that
  only served the removed fork. `scripts/test262-run.sh` now runs
  test262 on the remaining engine.
* WebGL on Windows works with OpenGL drivers that lack
  `WGL_ARB_create_context_robustness`, such as AMD's. Draw calls were
  already checked against vertex and index buffer ranges; the checks now
  also cover instance divisors in WebGL 1 and WebGL 2 uniform buffer
  ranges, so an ordinary context is used when a robust one cannot be had.
  An out-of-range draw is an `INVALID_OPERATION`.
* WebGL shaders may define functions named `average`, `addSaturate` and
  the other `GL_INTEL_shader_integer_functions2` names. glslang 16 and
  AMD's OpenGL compiler took them for built-ins in GLSL ES 3.00 shaders,
  and every three.js material failed to compile.
* Windows: WebGL contexts made on a thread other than the one GTK renders
  on fill libepoxy's per-thread function tables first, so they no longer
  call through a null pointer.
* Docs: SECURITY.md is now a short reporting FAQ that covers all three
  browsers of the project (Nordstjernen Sol, Northstar and Southstar).
  The threat model and defence description move to
  `docs/security-model.md`, which now says that remote control also
  starts when its setting is switched on, that the in-tree QuickJS and
  Pango forks are in scope, and lists three more known gaps.
* Security: Web Authentication lower-cases the relying party ID and
  drops a trailing dot before checking it against the public suffix
  list. A page under a public suffix could ask for the suffix itself,
  spelled `Co.Uk`, and have it accepted as the relying party ID.
* A page's referrer policy is honoured: the `Referrer-Policy` response
  header and `<meta name="referrer">` of a document limit the `Referer`
  header of the requests it makes. The stricter of the page's policy
  and the browser setting applies.
* Security: `EventSource` sends cookies to another origin only with
  `withCredentials: true`, and such a stream is then accepted only when
  the server names the page's origin in `Access-Control-Allow-Origin`
  and sends `Access-Control-Allow-Credentials: true`. Cookies were sent
  on every connection and a wildcard origin was accepted.
* Security: with `tls_allow_insecure_override` on, a page loaded over
  an untrusted certificate gets an opaque origin. It cannot read or
  write the site's cookies, `localStorage` or IndexedDB, so a network
  attacker presenting a bad certificate no longer reaches data stored
  by the real site.
* Security: a freed element is dropped from the queue of pending CSS
  animation and transition events. An event queued for an element that
  was removed and reclaimed before the next frame could make the
  renderer read freed memory.
* Windows: the hourglass cursor shown while a page loads follows the
  display scaling setting (48 px at 150%, 64 px at 200%) instead of
  staying 32 px next to system cursors that scale.
* SVG `<text>` is laid out span by span: each `<tspan>` keeps its own
  position (`x`, `y`, `dx`, `dy`), font and paint, so multi-line and
  multi-colour labels in charts and diagrams render as written. Adds
  `dominant-baseline`, `textLength` / `lengthAdjust`, underline and
  line-through, and per-chunk `text-anchor`.
* `text-overflow: ellipsis` cuts the line end in `direction: rtl`
  blocks instead of always the right edge.
* A single-line text input shows spelling marks only while focused.
* `crypto.subtle.importKey()` rejects SPKI and PKCS#8 data with
  trailing bytes.
* Security: a page can no longer read the pixels of cross-origin
  frames and images through the view-transition snapshot. The snapshot
  stays inside the engine, and the transition overlay is hidden from
  `getAnimations()` and from animation events; removing the overlay
  while its fade was still running could crash the renderer.
* Security: WebGL 2 `texImage2D` / `texSubImage2D` with an `ImageData`
  source check the source length against the tightly packed size the
  upload reads, so `UNPACK_ROW_LENGTH` cannot make the driver read past
  the end of the buffer.
* Security: the animation list behind `getAnimations()` returns only
  animations on elements of the calling document. A page could use it
  to obtain elements of a cross-origin frame, or a frame those of the
  page embedding it, and read that document through them.
* Security: `label.control`, `control.labels` and label activation stay
  inside the label's own document. A `<label>` wrapping an `<iframe>`
  used to return a form control of the framed document, and a label in
  a frame could resolve `for` to a control of the embedding page.
* Security: `document.currentScript` is `null` for a document other
  than the running script's own, and `document.write()` no longer
  inserts next to another document's script. A frame whose `blur`
  handler ran while the embedding page called `focus()` could read
  that page through its script element and write markup into it.
* Security: a `MutationObserver` with `subtree` no longer reports
  mutations inside framed documents or shadow trees below its target.
  A page observing its own document used to receive the nodes of a
  cross-origin frame and could read that document through them.
* Security: a WebSocket opens only on a 101 response, and the shell no
  longer accepts a renderer's claim that a web load ended on an
  internal `about:` page.
* Moving the pointer, pressing a button or moving focus restyles only
  the elements a `:hover`, `:active`, `:focus` or `:focus-within` rule
  can reach. A stylesheet with `:has(:hover)`, a sibling rule such as
  `:focus ~ label`, or a `:has([class…])` rule used to send every such
  change, and every class change on `<body>`, through a cascade of the
  whole document; on Gmail that was about 65 ms per pointer move and
  six times per opened compose window.
* Script-heavy pages such as Gmail repaint and restyle with less work.
  An element with `opacity`, a blend mode or a mask that also has a
  `transition` or `animation` is composited over its own box instead of
  the whole width of the tile, also when a child or pseudo-element has a
  2D transform; a row of translucent icons used to composite a
  full-width strip each. Adding or removing a child no longer restyles
  every sibling subtree when a stylesheet holds an unkeyed structural
  selector such as a bare `:first-child`: only the siblings whose
  position can change, by the kinds of structural selectors in use and
  the side of the change, are restyled. A relayout no longer parses a
  frame's Content-Security-Policy for each `@font-face`, re-registers
  every `@keyframes` rule or re-issues the font requests while the
  stylesheets and the text are unchanged. `performance.memory` samples
  the heap at most every two seconds, and classic scripts that run in a
  frame's realm use the bytecode cache.
* Builds use link-time optimisation by default (the `lto` option), and
  `scripts/pgo-build.sh` makes a profile-guided build: it builds
  instrumented binaries, trains them on `data/render-tests/` and the
  QuickJS microbench, and rebuilds from the profile (the new `pgo` meson
  option, for GCC and Clang). `scripts/dev.sh build` configures
  `-Dlto=false` to keep relinking fast.
* Inline-blocks, images and other atomic inlines sit where the text
  layout puts them in a right-to-left line. They were drawn one box
  width too far to the start side, so an icon in an Arabic or Hebrew
  line overlapped its neighbour or stuck out of its container, and a
  line holding only such boxes took its alignment from whichever
  paragraph was laid out before it: the first one on a `dir=rtl` page
  was left-aligned, and a left-to-right one after it could be
  right-aligned.
* `@counter-style` rules are implemented. A list or a `counter()` /
  `counters()` function that names a custom counter style uses it: the
  `cyclic`, `fixed`, `symbolic`, `alphabetic`, `numeric`, `additive` and
  `extends` systems, with `symbols`, `additive-symbols`, `prefix`,
  `suffix`, `negative`, `range`, `pad` and `fallback`. Such a list used to
  be numbered `1.`, `2.` as if the style were `decimal`. Image symbols
  are not supported, and `extends` of a built-in style counts in decimal.
* `text-align-last` applies to a block whose text fits on one line, which
  is then its last line: `text-align-last: center` or `right` on a
  single-line heading, button or table cell now aligns it. It was read
  only together with `text-align: justify`. A block that wraps to
  several lines still aligns all of them by `text-align` unless it is
  justified.
* `@supports font-tech(...)` and `@supports font-format(...)` are
  evaluated: `font-format()` is true for `woff2`, `woff`, `opentype`,
  `truetype` and `collection`, `font-tech()` for `variations`,
  `features-opentype`, `color-colrv0`, `color-cbdt` and `color-sbix`.
  Every function in a supports condition used to be false, so a
  stylesheet that offered a variable font behind
  `@supports font-tech(variations)` fell back to the static one.
  `CSS.supports('selector(:host(...))')` and `:host-context()` are true,
  matching what shadow-tree stylesheets already do.
* `CSSKeyframesRule` and `CSSKeyframeRule` are real objects. A
  `@keyframes` rule has `name`, `cssRules`, `length`, `appendRule()`,
  `deleteRule()` and `findRule()`, and each keyframe has `keyText` and a
  live `style`; the rule was an opaque block of text before, with `name`
  and `cssRules` undefined, so scripts that inspect or patch animations
  threw. Keyframe selectors serialize as percentages (`from` is `0%`),
  and an edit reaches animations started afterwards. `@layer a, b;` is a
  `CSSLayerStatementRule` with `nameList`, and `CSSImportRule.layerName`
  reports the layer of `@import url(x.css) layer(base)`.
* `MediaList` splits its queries on commas. `rule.media.mediaText` for
  `@media screen, print` read `screen,, print` and `media[0]` was
  `screen,`, because a second helper of the same name, which splits on
  white space, replaced the comma splitter. The same mix-up broke the
  selector lists of nested rules and `@scope`. `appendMedium`,
  `deleteMedium` and assigning `CSSMediaRule.media` now change the rule's
  condition and restyle the page.
* `float: inline-start` / `inline-end` and `clear: inline-start` /
  `inline-end` are supported: they resolve to left or right from the
  containing block's `direction`. They were rejected before, so a float
  written that way did not float at all.
* A `position: sticky` box that is a direct child of its scroll container
  stays stuck for the whole scroll range. Its containing block was taken
  as the scroller's visible box rather than its scrollable content, so a
  sticky table header or toolbar inside an `overflow: auto` pane scrolled
  away after the first screenful.
* Flow-relative properties follow `direction`. `margin-inline-start`,
  `padding-inline-end`, `inset-inline-start`, `border-inline-start`, the
  `margin-inline` / `padding-inline` / `inset-inline` / `border-inline`
  shorthands, `scroll-margin-inline-*`, `scroll-padding-inline-*` and
  `border-start-start-radius` and its siblings were mapped to the left or
  right side when the stylesheet was parsed, so in a right-to-left
  element they landed on the wrong side: a list in an Arabic or Hebrew
  page was indented on the left. The cascade now resolves them against
  the element's own `direction`, in cascade order with the physical
  properties, and `getComputedStyle(el).marginInlineStart` reads the
  matching side.
* `env()` works wherever a value is allowed, not only inside `calc()`.
  `env(safe-area-inset-top)` and the other `safe-area-inset-*` and
  `safe-area-max-inset-*` variables are `0px`, any other name takes its
  fallback, and a declaration whose `env()` has neither is dropped.
  `padding: env(safe-area-inset-top, 20px)` was rejected as a whole
  before, so pages written for notched phones lost that padding, and
  `CSS.supports('padding-top', 'env(safe-area-inset-top)')` was false.
* Security: the WebGL getters accept only the parameter names WebGL
  defines. `getTexParameter`, `getBufferParameter`,
  `getRenderbufferParameter`, `getFramebufferAttachmentParameter`,
  `getProgramParameter`, `getShaderParameter`, `getVertexAttrib`,
  `getVertexAttribOffset`, `getQueryParameter` and
  `getActiveUniformBlockParameter` passed any number a page gave them to
  the OpenGL driver with room for one value, so a desktop-GL name that
  returns several, such as `TEXTURE_BORDER_COLOR`, made the driver write
  past it on the stack. Other names now return `null` and raise
  `INVALID_ENUM`. `getTexParameter` returns the LOD and anisotropy values
  as floats and `TEXTURE_IMMUTABLE_FORMAT` as a boolean.
* Security: `bufferData` with an invalid usage raises `INVALID_ENUM`
  without touching the buffer, and the size WebGL checks draws and
  `bufferSubData` against is the one the driver reports after the call.
  A failed call used to record the requested size, so later draws were
  checked against a size the buffer did not have.
* A `<progress>` or `<meter>` that is a block box (`display: block`,
  absolutely positioned, a flex or grid item) draws its bar. Only the
  inline form drew one, so such an element showed its background and no
  value. The filled part takes its colour from `::-webkit-progress-value`
  or `::-moz-progress-bar` when the page sets one, which are now parsed
  as a pseudo-element and readable through `getComputedStyle`, and from
  `accent-color` otherwise; with `appearance: none` the element's own
  background is the track. Speedometer 3.1 shows its progress as a white
  line under the test frame again.
* The README introduces the browser as an independent web browser in C,
  started in 2026, instead of as one "written from scratch". The package
  descriptions (deb, rpm, Arch, npm, pip), the AppStream metainfo, the
  Windows Store text and the docs drop the phrase too and say "written
  in C".
* Text layout no longer builds a paragraph's lines a second and third
  time when no float can touch it. Since 1.0.49 every inline run was laid
  out again to find its last line, in case a float followed it, and again
  to look for floats changing beside its lines whenever the block held
  any float at all, even one that ended far above. The last line is now
  measured only when the next box is a float, and the float checks run
  only when a float reaches below the top of the run. Layout is
  unchanged. Speedometer 3.1 in the GTK window on Windows goes from 3.87
  back to 4.55 (1.0.48 scores 4.52 on the same machine): NewsSite-Next
  and NewsSite-Nuxt take 855 ms instead of 1536 ms and Editor-TipTap
  133 ms instead of 295 ms.
* The remaining `strcmp(node->name, "...")` tests against a tag name, 331
  of them, compare the tag id, and the tag id is now kept only on
  elements, so a doctype or processing instruction never matches one.
  The tag table gains the SVG element names the engine checks for and
  the parser did not list: `clipPath`, `feBlend`, `feFlood`,
  `feGaussianBlur`, `filter`, `foreignObject` (as SVG spells it; the
  parser's lowercase entry stays), `linearGradient`, `marker`, `mask`,
  `pattern`, `radialGradient` and `switch`. The same names are in
  Southstar and Northstar.
* A text node keeps the hash of its text, which the stylesheet cache uses
  to recognize a `<style>` element it has seen, in the eight bytes an
  element uses for its attribute filter, instead of in a hash table shared
  by the whole process behind a lock. The hash is now also forgotten when
  the parser appends to a text node, which it was not before. Pages,
  layout and the time a page takes are unchanged.
* Elements know their tag as a number. The HTML parser hands each element
  the id it already computed for its name, and code that asked whether a
  node is, say, a `<div>` by comparing strings (475 places) compares that
  id instead. SVG and MathML elements no longer carry their namespace as
  a hidden attribute; two flag bits say which namespace they are in, and
  only elements in other namespaces keep the URI. A `<template>` inside
  `<svg>` or `<math>` is no longer treated as an HTML template: it has no
  `content` and the parser does not give it a document fragment of its
  own, as in other browsers. In web-platform-tests the html5lib
  `template.dat` case that covers it now passes (it runs three ways) and
  so does `domparsing/svg-template.html`.
* A DOM node takes 112 bytes instead of 176, so a page's tree needs 36%
  less memory: 2.7 MB instead of 4.2 MB for a long Wikipedia article,
  83 MB instead of 130 MB for the single-page HTML Standard. The fields
  that only document roots, `<template>` and `<script>` elements use (the
  id, class and tag indexes, the parser's string arena, template content
  and script source positions) moved into a side structure that a node
  gets on first use, the per-node pointer to the JavaScript wrapper's
  invalidation function became a flag bit, and the fields were reordered
  so the struct has no padding. Parsed trees, layout and
  web-platform-tests results are unchanged.
* A page's HTML is parsed while it downloads. A navigation feeds the
  streaming parser each piece of the body as the network delivers it, so
  the tree is finished when the last byte arrives instead of being built
  afterwards: on a throttled load of a 1.5 MB Wikipedia article the 16 ms
  of decoding and parsing that used to follow the download now happen
  inside it. This covers `text/html` responses in UTF-8, declared or not;
  a response in another charset, one with invalid UTF-8, and one served
  from the cache or turned into a viewer page are parsed from the complete
  body as before, and give the same tree.
  Scripts still run once the document is complete and nothing is painted
  earlier, so pages do not appear sooner yet. `NS_HTML_STREAM_LOAD=0`
  turns it off.
* The HTML parser takes its input in pieces. The Rust crate gains a
  `Parser` that is fed chunks and resumed: the tokenizer suspends wherever
  more input could still change the token it is reading (inside a tag, a
  character reference, a `</script` that may or may not close the script)
  and continues from there, and it can stop at each `</script>` so an
  embedder can run the script and insert what `document.write` produced at
  the insertion point. The tree is the same however the input is cut:
  all 3,890 tree-construction tests in web-platform-tests that run without
  script give the same result fed whole, one byte at a time or in random
  chunks, as do over three million generated documents. C code reaches it
  through `ns_html_stream_new` / `ns_html_stream_feed` /
  `ns_html_stream_finish`; `NS_HTML_PARSE_CHUNK=N` sends every document
  parse through it in N-byte chunks. Page loads still parse the whole
  decoded body in one call, and `document.write` keeps its own code path.
* Security: a page could hang its tab with a few hundred kilobytes of
  markup. Each time the adoption agency moved a node that had children,
  the tree sink walked every ancestor of the new parent to rule out a
  cycle, so `<a><div>x` repeated 20,000 times (180 KB) took 3.4 seconds to
  parse and four times as much did not finish in 100 seconds. The sink
  now skips the walk when the node is one the parser just created and
  filled from the very element it is being appended to, and the tree
  builder no longer nests elements deeper than the DOM's depth limit of
  512: past it, new elements become children of the element at the limit,
  as in Blink and Gecko. The two inputs now parse in 7 ms and 30 ms.
* Documents and markup strings keep their U+0000 bytes on the way to the
  parser, which replaces or drops them as the HTML Standard says. A
  document used to be cut off at its first NUL byte, as were strings
  assigned to `innerHTML` and markup written into a frame's document with
  `document.write`. `compatMode` on a frame's document reports that
  document's own quirks mode instead of always `CSS1Compat`. With the
  doctype and whitespace fixes below, `html/syntax/parsing` in
  web-platform-tests goes from 7,984 to 8,140 of 8,195 subtests, the same
  whether documents are parsed whole or in 7-byte chunks; what remains
  needs scripts to run while the parser is paused, and `<template>`
  elements in the SVG namespace.
* `<!DOCTYPE>` with no name gives a doctype whose `name` is the empty
  string instead of `html`; whitespace between `</head>` and `<body>`
  stays in the tree as a text node, as the Standard asks, instead of being
  removed after the parse; and characters after a `<col>` inside a
  `<template>` keep their whitespace when the rest is dropped.
* Parsing and freeing a typical page takes 2 to 8% fewer instructions
  (Wikipedia, BBC News, Hacker News, MDN, NRK, the Rust `Vec`
  documentation): the tokenizer works out a line and column only for
  `<script>` start tags, the one place they are used, copies tag and
  attribute names a run at a time, and resolves `&amp;`, `&lt;`, `&gt;`,
  `&quot;`, `&nbsp;` and `&apos;` without the entity table. A document
  with carriage returns is normalized run by run instead of byte by byte.
* The media-metadata pass after a parse runs when the page carries the
  metadata it reads (an `og:video` or `twitter:player` meta, a JSON-LD
  script that mentions `VideoObject`, a `VideoObject` microdata item) or a
  `<video>`, instead of when some element has `player` as its id or in its
  class, and it looks for the element to annotate only once it has found a
  video. An element marked up as a schema.org `VideoObject` is preferred
  over the `player` id and class.
* Text of more than 4 GB between two tags is split over several text
  nodes instead of being dropped.
* Build: the Rust floor rises from 1.91 to 1.100, and the HTML parser
  uses what the newer compiler offers: `if let` guards in the tree
  builder and the script-data tokenizer states, `array_windows` for the
  end of a CDATA section, `core::hint::cold_path` on the NUL-byte
  branches and `Vec::extract_if` when several active formatting elements
  are dropped at once. Parsed trees are unchanged and parsing is neither
  faster nor slower. Debian, Fedora 44, openSUSE Tumbleweed, Alpine 3.24,
  FreeBSD and NetBSD do not package Rust 1.100 yet, so
  `scripts/ensure-rust.sh` installs the stable toolchain with rustup
  where the system `rustc` is too old, or Alpine edge's `rust` package on
  Alpine, where a browser built with rustup's musl toolchain does not
  start its renderer; the CI workflows and the nightly distribution
  builds call it. A package built with only the
  distribution's own compiler has to wait for 1.100 to arrive there.
* A document whose doctype names HTML 4.01 Frameset or Transitional with
  an empty system identifier, as in `<!DOCTYPE HTML PUBLIC "-//W3C//DTD
  HTML 4.01 Transitional//EN" "">`, renders in quirks mode, the same as
  one with no system identifier, as the HTML Standard now asks (it used
  to get limited-quirks mode). A non-empty system identifier still gives
  limited-quirks mode.
* A `<frameset>` after a `<template>` in the head replaces the body again,
  as the HTML Standard now asks: inserting the body that the "after head"
  insertion mode implies resets the frameset-ok flag to "ok", so the
  template's "not ok" no longer carries over. The parser passes the three
  new `template.dat` tests in web-platform-tests, and with them every
  tree-construction test there that does not run script.
* Parsing an HTML document no longer walks the finished tree for
  declarative shadow roots or media metadata when the parser saw no
  `shadowrootmode` attribute, no `<video>` and no `player` id or class,
  and the media pass reads every `<meta>` and JSON-LD script in one walk
  instead of one per property. The shadow root pass also checks whether
  a host may take a shadow root only when it finds a template asking for
  one, instead of comparing every element's name against the list of
  valid hosts. A parse takes 8 to 18% fewer instructions on Wikipedia,
  MDN, BBC News and the HTML Standard. The pass now reads the template's
  mode before removing the attribute that holds it, and a namespaced
  attribute takes its local name from the copied name's own length.
* `<selectedcontent>` shows the selected option. When the parser closes
  an `<option>` that its `<select>` has chosen, the select's first
  `<selectedcontent>` receives a copy of the option's children, as the
  HTML Standard's "children parsed" steps ask: the `<option selected>`
  wins over the first option, a `multiple` or `size` select is left
  alone, and `<script>`, `<iframe>`, `<frame>`, `<embed>` and `<object>`
  are left out of the copy. A `<selectedcontent>` placed after the
  options picks up the one already chosen. The four html5lib tests for it
  pass, leaving only the processing-instruction cases lexbor also failed,
  and the work stays linear on pages with thousands of options or
  selectedcontent elements.
* The HTML tokenizer scans text, attribute values, comments and raw text
  eight bytes at a time and counts newlines the same way, and the list of
  active formatting elements reuses the attribute lists it keeps instead
  of allocating new ones for every `<a>`, `<b>` or `<i>`. Parsing takes
  11 to 29% fewer instructions; Wikipedia, BBC News and MDN pages parse 6
  to 18% faster.
* The HTML parser has no quadratic paths left on deeply nested or
  misnested markup. The fix earlier in this release covered the ones the
  switch from lexbor had brought in; a sweep of every tag against 24 kinds
  of deep stack found more that were just as slow with lexbor: `<rt>` or `<option>` under a
  deeply buried `<ruby>` or `<select>`, repeated `</body>`, end tags for
  custom elements or inside deep SVG and MathML, thousands of distinct
  open formatting elements, `<a>` after them and an adoption agency run
  across them. Half a megabyte of such markup took 3 to 22 seconds and
  now takes 10 to 50 ms. Parsed trees are unchanged.
* Named character references are found with one lookup among the names
  that share their first letter, instead of a search of the whole table
  for every prefix of the name: text full of entities parses 1.7 times
  faster.
* The HTML parser stays fast on deeply nested markup. Since the switch to
  the Rust parser, every block start tag, every reconstruction of
  formatting elements and every run of foster-parented text searched the
  whole stack of open elements, so 500 KB of nested `<div>` took 11
  seconds to parse and any page or `innerHTML` string built that way
  could hang its tab. The stack now counts its elements by tag and knows
  which ones are still open, so those questions are answered without a
  walk: the same input parses in 17 ms. A tag with tens of thousands of
  attributes no longer costs seconds in the tokenizer's duplicate check
  either. Parsed trees are unchanged.
* Attributes are added to a parsed element in constant time, so a tag
  with 50,000 attributes builds in milliseconds instead of 9 seconds, and
  a repeated `<html>` or `<body>` tag merges its attributes through a name
  set instead of looking each one up. The parser's DOM builder also
  refuses any move that would put a node inside its own subtree, so a
  tree builder bug can no longer make freeing the document free a node
  twice.

1.0.49:
======
* `fetch()` streams. The promise resolves as soon as the status and
  headers arrive, and `response.body` is a ReadableStream fed with each
  chunk as it comes off the network; `text()`, `json()`, `arrayBuffer()`
  and `clone()` read the same stream. Aborting the signal after the
  response has resolved errors the body stream, and cancelling the stream
  cancels the download. Before, `fetch()` resolved only once the whole
  body had been downloaded, so a player that measures its own downloads
  saw every request as one long wait: YouTube learned a 1.6-second
  request latency on a 200 Mbit/s line and settled at 360p. It now
  measures about 70 ms and picks 1080p. A request that would reuse a
  preload or join an identical in-flight request still takes the
  buffered path.
* Media Source Extensions: a SourceBuffer accepts appends that split a
  segment at any byte, as the specification requires. Appended bytes are
  collected until a whole initialization segment (through `moov`, or the
  WebM Segment header and Tracks) or media segment (through `mdat`, or a
  whole Cluster) is present, and only then timed and handed to the
  decoder. Players that append each chunk of a streamed response as it
  arrives stalled within the first second, since every partial chunk was
  probed as if it were a complete segment.
* A `<link rel="stylesheet">` (or preload) inserted by script, or whose
  `rel`, `href` or `as` changes, starts loading at once. Its load was
  queued behind dynamically inserted scripts and could wait many seconds
  for its `load` event even when the sheet was already applied. YouTube
  waits for that event before moving its player into the page layout, so
  the video sat on top of the recommendations for about 20 seconds.
* Smoother video playback on script-heavy pages such as YouTube. A
  script that changes only the `transform` in an element's inline style
  (`el.style.transform = ...`, as a player's progress bar and scrubber do
  every frame) no longer triggers a full relayout of the page. The
  element's computed transform is updated in place and the page is
  repainted; a relayout follows at most once a second to bring scrollable
  overflow up to date. Changes that also touch another property, use
  font-relative units, or reach an element with a transition still take
  the full path. On a YouTube watch page this cut relayouts by about
  70% (from roughly 28 to 7 a second, each about 17 ms), which leaves the
  renderer free to keep decoded video frames queued ahead and lets the
  page fetch the next media segment on time.
* The animated logo on about:start and about:nordstjernen loops forever
  instead of stopping after its first repeat. The GIF's NETSCAPE2.0
  loop count was 1; it is now 0, and `scripts/build-logo-gif.sh`
  generates it that way.
* A float inside an inline element with padding, a border or a margin
  (`<a style="padding:5px"><img style="float:left"></a>`) is placed at
  the containing block's edge instead of being pushed right and down by
  the inline's own box. An inline element turned into a block for its
  block-level or floated content no longer applies its inline margins,
  borders and padding as block edges.
* A float wider than its containing block now respects floats outside
  that block (CSS 2 9.5.1 rules 3 and 7): it no longer overlaps a float
  on the other side, and it overflows its container only when no float
  sits beside it on its own side, moving down past them instead.
* A float in the middle of a paragraph no longer breaks the line. Text
  after `Some text <img style="float:left"> more text` continued on a new
  line below the float; it now continues on the same line, with the
  space kept, as in other browsers.
* A float that follows inline content is placed on the current line only
  when it fits beside that line's content, and otherwise just below the
  line, measured from the line's real top instead of one text line above
  the paragraph's bottom. A float after a tall inline-block was placed
  too low.
* An element with both a CSS `filter` and `opacity`, a blend mode or a
  mask is filtered first and made translucent afterwards, the order the
  Filter Effects spec gives. The opacity used to be applied inside the
  filter layer, which a wide blur draws at a fraction of the resolution,
  so a faint glow such as the `filter: blur(80px); opacity: 0.15` one
  behind the logo on c3-lang.org was blurred from a few dozen alpha
  levels and showed blocky steps. A filtered element without opacity, a
  blend mode or a mask paints straight into its filter layer, without
  an extra group.
  (Backport of northstar-web-browser#277.)
* A paragraph next to floats returns to its full width on the first line
  below them, wherever the float band ends; before, only a paragraph
  that started beside a float was split there. A line of inline-blocks
  that starts with an inline-block now goes beside a float when that
  first inline-block fits, instead of dropping below the float whenever
  any later item (margins included) was too wide.
* Lines and boxes beside floats avoid every float over their whole
  height, not only at their top edge. A line of text or inline-blocks that
  started beside one float and ran into another float starting a little
  lower overlapped it, and a definite-width `overflow: hidden` box did the
  same; both now move down to where they fit. A paragraph is split before
  the first line that would cross the top of a float, and that line is
  placed afresh.
* The default page background is white (#FFFFFF), as in every other
  browser, instead of #FEFEFE. A white element on an unstyled page
  showed as a faint strip, and WPT reftests that draw white over the
  canvas could never match their references: 23 more pass across
  `css-flexbox`, `css-backgrounds`, `css-color`, `css-align` and
  `CSS2/floats`, with no regressions.
* A block that starts a new formatting context (`overflow: hidden`,
  `display: flow-root`, ...) no longer drags earlier floats down with
  its top margin. When floats placed at the very top of a block were
  followed by such a box, its margin was collapsed through the parent
  and every already placed float moved down with it, leaving a gap
  above the float and pushing the new box below it. The parent's
  position is now settled first and the margin applies to the new box
  alone, as Blink and Gecko do, unless the box fits beside those floats.
* A float inside an empty wrapper (`<div><div style="float:left">`) is
  no longer moved twice when the following block's top margin collapses
  through their parent. The float landed that margin too low a second
  time, leaving a gap above it and making the container taller.
* A block with a definite width that starts a new formatting context is
  placed beside floats whenever its border box fits there, measured with
  its inline-start margin and any negative end margin, instead of
  needing at least 120px of room. A narrow `overflow: hidden` box no
  longer drops below a float it fits next to. Its start margin is
  measured from the container edge and may overlap a float on that
  side, so `margin-left: 40px` beside a 20px float places the box at
  40px, not 60px.
* Scaled images keep sharp, solid edges. A non-repeating background image
  and an `<img>` were painted with Cairo's EXTEND_NONE, so bilinear
  scaling blended their outermost pixels with transparency: an upscaled
  small image (a 1x1 swatch stretched by `background-size`, an icon
  enlarged by `cover`) showed a soft halo and let the colour beneath bleed
  through. Both paths now clamp to the edge like other browsers and fill
  only the image's own rectangle. In WPT reftests this passes 38 more
  `css/css-backgrounds` tests (224 to 262 of 579) and 17 more
  `css/css-flexbox` tests (676 to 693 of 1029), with no regressions in
  `css-color`, `css-align` or `CSS2/floats`.
* Windows: sound plays in the Microsoft Store (MSIX) package instead of
  stopping with "Failed loading SDL3 library." MSYS2's SDL2.dll became
  sdl2-compat, which loads SDL3.dll at start-up rather than linking it,
  so the packaging scripts never saw it and left it out of the bundle.
  A packaged app does not search PATH, so the MSIX could not find it
  anywhere; the zip and installer missed it the same way on a machine
  without MSYS2. The audio helper and microphone capture now use SDL3
  directly (below), so SDL3.dll is an ordinary dependency, and the
  Windows CI starts the packaged bundle, audio helper included, with
  only the system folders on PATH.
* Audio: the `nordstjernen-audio` helper and microphone capture use SDL3
  instead of SDL2. Homebrew, MSYS2 and most current Linux distributions
  already ran SDL2 as sdl2-compat over SDL3, loading both libraries; now
  only SDL3 is loaded, and the macOS package no longer needs SDL3 copied
  in beside the shim. Building the helper needs SDL3 3.2 or newer
  (`libsdl3-dev`, `SDL3-devel`, `sdl3-dev`, `sdl3`), which Debian 13,
  Ubuntu 25.04, Fedora 43, Alpine 3.22, Arch, openSUSE Tumbleweed,
  FreeBSD, NetBSD, Homebrew and MSYS2 provide; older systems build
  without audio. The system volume mixer lists the helper as
  "Nordstjernen Web Browser".
* The .deb and .rpm packages include the PDF viewer and the UI
  translations. They installed only the binaries, icons and
  licence files, so PDF.js — which 1.0.48 moved out of the binary into
  `share/nordstjernen/pdfjs` — and the `share/nordstjernen/i18n`
  catalogues were missing: PDFs showed the "viewer unavailable" notice
  and the UI stayed in English. The .zip, macOS and Windows packages were
  not affected.
* The .deb, .rpm, source RPM and Alpine packaging scripts take the
  maintainer from `NS_PACKAGER` (for example `Name <address>`) instead of
  a hard-coded address; unset, they name the maintainer without one.
* UI: the Nordstjernen "N" logo is back at the right end of the GTK
  toolbar, after the menu button; clicking it opens nordstjernen.org.
  1.0.45 removed it and left only the "Visit nordstjernen.org" menu item,
  which stays.
* Build: `-Dprofile=claude` is a development build profile for Claude's
  cloud containers (Ubuntu 24.04). It lowers the libcurl floor from 8.11 to
  8.5. A libcurl without the ws/wss protocols then gives a warning instead
  of stopping `meson setup`, and that build has no WebSocket: the
  constructor throws. The default profile and its floors are unchanged.
* NetBSD: JavaScript runs again, and the build completes.
  - The JavaScript heap cage reserves its address range with no access
    and opens pages as it needs them. NetBSD's PaX MPROTECT, on by
    default, caps a mapping at the access it was created with, so
    opening a page failed and no JavaScript runtime could start: since
    1.0.46 pages had no script, and since 1.0.47 the build stopped with
    "quickjs-bellard-bcgen: cannot create a context". On systems that
    support it (NetBSD), the cage now asks for read and write access as
    the most the range can have, through `PROT_MPROTECT`. Both engines
    get the fix.
  - Bellard's QuickJS `quickjs-libc.c` declared `environ` and the
    `sighandler_t` type only on FreeBSD and macOS, so NetBSD stopped with
    "'environ' undeclared" and "unknown type name 'sighandler_t'".
    NetBSD, OpenBSD and DragonFly now get the same declarations, as the
    quickjs-ng engine already gave them.
  - Bellard's QuickJS called `malloc_usable_size()` on every system it
    did not recognise, and NetBSD's libc has no such function, so linking
    `qjs-bellard` failed. Outside Linux, FreeBSD, macOS and Windows it
    now counts 0 bytes for the allocator's slack, as quickjs-ng does.

1.0.48:
======
* The PDF viewer:
  - Local PDFs (`file://`) display instead of opening to a blank page.
    PDF.js started its worker from a script that imported a `blob:` URL
    made by the page, and the module loader only looked that URL up in
    the worker's own blob table. It now also finds blob URLs that other
    contexts of the same origin made, as browsers do.
  - The viewer says "This PDF could not be displayed." when PDF.js fails
    to start, instead of staying blank.
  - Japanese, Chinese and Korean text set with PDF's predefined CMaps
    renders, and the 14 standard PDF fonts use PDF.js's own font files,
    so they look the same on every system: PDF.js's CMaps and standard
    fonts are now installed and loaded.
  - The viewer page no longer carries 2 MB of PDF.js as text and base64.
    It imports the library, worker and data files as `about:pdfjs/<file>`,
    which the module loader serves from the installed files, so opening a
    PDF parses only the PDF.
  - Headless runs (`--dump`, WebDriver, MCP) show PDFs in the viewer
    instead of their raw source. Headless and the browser now prepare
    non-HTML documents (images, PDF, JSON, XML, text) with the same code.
* Pages reach their first paint sooner: fontconfig is asked which font
  matches a family, weight, slant, width and language once, and every
  font size then shares the answer and the fallback order. Before, each
  size was matched and sorted again while layout waited: 117 matches
  and 24 sorts on a Wikipedia article, about 250 ms. Over 20 frozen
  sites the first paint went from 5.5 to 4.1 times Chrome's first
  contentful paint (Wikipedia article 359 to 206 ms, eBay 1,102 to
  490 ms). Fonts that come in fixed sizes or carry an optical size,
  such as the macOS system font, are still matched per size, and the
  fonts chosen are the same as before.
* PDF.js is no longer compiled into the browser. The build installs the
  pinned release's files in `share/nordstjernen/pdfjs/`, and the viewer
  reads them the first time a PDF opens, so PDF.js can be updated without
  rebuilding the engine, which is 2.1 MB smaller. `NS_PDFJS_DIR` points
  the browser at another copy. Without the files, a PDF shows a notice
  with a link to download it. The portable Linux, BSD and Windows bundles
  (and so the Microsoft Store package) now also carry the UI translation
  catalogues, which they used to leave out.
* `-webkit-line-clamp` cuts the text only in a vertical `-webkit-box`
  (`display: -webkit-box` or `-webkit-inline-box` with
  `-webkit-box-orient: vertical`), as in Chrome. Before, every block
  with the property lost the lines past the clamp and got an ellipsis,
  so a card title that sets the clamp on a plain block, a flex item or
  a list item showed one line where Chrome shows all of them.
* Text fields behave like text fields under the mouse:
  - A click in an `<input>`, `<textarea>` or contenteditable element puts
    the caret where you click, not at the end; Shift-click extends the
    selection.
  - Dragging selects text inside the field, double-clicking selects a
    word and triple-clicking selects everything, so typing, Delete and cut
    act on that selection.
  - `selectionStart`/`selectionEnd` follow the caret as you click, drag,
    type and move it with the keys.
  - The first line of a `<textarea>` no longer starts one space to the
    right of the lines below it.
  - A focused password field no longer paints its leading dots as
    selected.
  - Clicking a field just above a `<textarea>` no longer hits the
    textarea instead.
* The desktop browser follows the system's "reduce motion" setting. When
  animations are switched off for GTK (`gtk-enable-animations`), pages
  see `prefers-reduced-motion: reduce`, in CSS and in `matchMedia()`.
  The engine then skips CSS transitions and animations and scrolls
  instantly instead of smoothly, as it already did on Android.
  Open tabs pick up a change without a restart. Before, desktop pages
  always saw `no-preference`.
* A flex item with `width: max-content` or `min-width: max-content`
  keeps that width when its flex container is measured at min-content.
  Before, the container counted the item at its narrowest wrap, so a
  header group that had to shrink squeezed the item and wrapped its
  text: the "Sign in" link in the AP News header stood on two lines.
* `word-break` and `overflow-wrap` work on inline elements. A link or
  span with `word-break: break-all`, `overflow-wrap: anywhere` or
  `overflow-wrap: break-word` inside a paragraph now breaks its own
  text that way while the words around it stay whole, and an inline
  element can switch back to `normal` inside a block that breaks
  anywhere. Before, only the block's own values counted, so a long URL
  in a link overflowed its column. The legacy `word-break: break-word`
  now breaks an overlong word, `word-break: keep-all` no longer switches
  `overflow-wrap` off, and the min-content width of text that may break
  anywhere is its widest character, as in Chrome.
* about:start and about:nordstjernen follow the operating-system
  language: their headings, buttons, search hints and status words come
  from the UI catalogues, with translations into the 13 fuller ones
  (German, Spanish, French, Italian, Japanese, Korean, Dutch, Polish,
  Portuguese, Russian, Turkish, Ukrainian and Chinese). The renderer now
  loads the catalogue before it enters its sandbox. The built-in pages
  draw a visible outline around the focused link, button or field when
  you move with the keyboard.
* The page text from `--dump=text`, the embedding API and the Java
  `Page.text()` leaves out decorative images (`alt=""`), and shows an
  image whose source is a `data:` URL as `[image]` rather than its whole
  base64 payload.
* about:nordstjernen has a "Copy details" button that puts the version,
  operating system, privacy, sandbox, Safe Browsing, library and feature
  rows on the clipboard as plain text, ready to paste into a bug report.
* about:nordstjernen is reorganised:
  - The header gives the version, build date, operating system and
    architecture on one line, next to a Settings button.
  - Privacy, sandbox and Safe Browsing share one card.
  - Libraries and features fold away under "Technical details".
  - The license section is a sentence and three buttons.
  - Every on/off row uses the same check mark, which also reads well in
    dark mode, and long values (user agent, curl) get a line of their own.
  - The version, the copyright line and the platform no longer repeat.
* about:start shows your top sites in the desktop browser again. The
  page was built inside the sandboxed renderer, which has no access to
  the history database, so the list was always empty there; the browser
  process now builds it, as it does about:history. Top sites are labelled
  by site rather than by page title, and each has a remove button that
  forgets the site's history. A Bookmarks row shows up to eight
  bookmarks, and a private window says that it keeps no history. The
  heading with the version number is gone, and the search box now says
  that it also takes addresses.
* The audio helper no longer links vorbisfile and opusfile. They only
  decoded Ogg audio after FFmpeg had already failed to, and FFmpeg, which
  is required on Linux and Windows, plays Ogg Vorbis and Opus itself. A
  macOS or BSD build without FFmpeg now treats Ogg audio as it treats
  WebM: `canPlayType()` says no.
* Canvas `fillRect()`, `strokeRect()` and `clearRect()` leave the current
  path alone, as the HTML spec requires. They used to paint whatever path
  the page had built in the rectangle's style and then discard it, so
  `beginPath(); arc(); strokeRect(); fill()` outlined the arc and filled
  nothing.
* Dead code removed: twelve exported functions nothing called, seven
  config keys nothing read (`ai_model_mirror`, `reduced_motion`,
  `camera_enabled`, `microphone_enabled`, `window_width_px`,
  `window_height_px`, `layout_viewport_px`), four struct fields that were
  written but never read, and an unused icon macro. 109 functions that
  only their own file calls are now `static`, so the compiler flags them
  if they fall out of use.
* README: the optional build dependencies are a table, with each
  library's build switch and role.
* Scripts in a document written into an `<iframe>` with
  `document.open()` / `document.write()` now run, in the frame's own
  realm, whether or not the page calls `document.close()`. Before, the
  markup was parsed on `close()` but its `<script>` elements never
  executed, and a document that was written and left open stayed empty.
  JetStream 2 loads every benchmark this way, so it never got past its
  first test.
* A regular expression that begins with `^` no longer scans the whole
  string before it reports a failed match, and a search for a literal
  first character or character class skips ahead to the next position
  that can start a match. The default JavaScript engine gains the search
  prefilter the quickjs-ng engine already had. A failed `/^\s+/.test()`
  on a 1 MB string took 3 ms and now takes under a microsecond.
* `String.prototype.match()` with a global built-in `RegExp` collects
  its matches without creating a result object per match, which makes
  it about 3.5 times faster. Together with the prefilter, JetStream 2's
  WSL test builds its standard library in 6 seconds instead of 98.
* A `WeakMap` entry whose value refers back to its key is now garbage
  collected. The default JavaScript engine kept every such pair alive
  for as long as the map lived, which is the common
  `map.set(element, { element, ... })` pattern: a hundred entries that
  each held a 4 MB array kept 380 MB in use, and now keep none.
* The JavaScript realm of an `<iframe>` that was removed from the page
  is released once nothing refers to it, instead of living until the
  next navigation. A removed frame's timers and animation frame
  callbacks stop, and the frame loads afresh if it is inserted again.
  Frames with requests, sockets or workers still running, cross-origin
  frames, and frames that used WebAssembly, WebGL, WebGPU or Web Audio
  are kept as before. A page that created and dropped fifteen frames
  holding 20 MB each grew to 320 MB and now stays under 90 MB.
* Memory: an element whose `attributes` was read is freed again once
  nothing refers to it. The `NamedNodeMap` was cached in a table that
  held it strongly, and the map refers to its element, so every such
  element lived until the page was left; jQuery and Backbone read
  `attributes` all the time. The map is now cached on the element
  wrapper, where the garbage collector sees the cycle.
* Memory: when an `<iframe>` is removed, the engine also lets go of the
  custom element definitions the frame registered, its listeners on its
  own detached nodes, its `Attr` objects, pinned wrappers of its
  detached nodes, and the window links to it, so the frame's realm can
  be freed. Over six Speedometer 3.1 iterations of four TodoMVC suites
  the JavaScript heap grows to 17 MB instead of 53 MB, and
  Svelte-Complex-DOM and Backbone run about 25% faster.
* `window.postMessage()` delivers its message again. The `message`
  event reached the listener with `data`, `origin` and `source` all
  `null`, both between windows and frames and to the posting window
  itself, so any page that talks to its iframes, or uses `postMessage`
  to schedule work, saw empty messages. `MessageChannel` ports were
  not affected. The cause was in the default JavaScript engine: a C
  function made with `JS_NewCFunctionData` ran without a stack frame
  of its own, so the engine took its writes for page script and
  dropped them on the event's read-only attributes.
* A Content-Security-Policy given in a `<meta http-equiv>` element of a
  document in an `<iframe>` now applies to that frame. Only the frame's
  HTTP header was read, so such a frame could still `eval()` and load
  what its policy forbade.
* `XMLHttpRequest` with `responseType = "document"` now sets
  `responseXML` to the parsed document, as well as `response`; with the
  default `responseType`, an XML response (`text/xml`,
  `application/xml`, `+xml`) is parsed into `responseXML`. Both were
  always `null`.
* `input.files` on a file input is a `FileList` (`instanceof FileList`,
  `[object FileList]`, iterable) instead of a plain array.
* html5test.co scores 546 of 588, up from 540.
* Security: loading the same ES module again in one tab no longer
  crashes the tab. A module of 1 KB or more is kept as compiled
  bytecode, and the copy read back on the second load was run without
  its imports being resolved, so the engine followed a null pointer.
  Speedometer 3.1 crashed this way at the start of its second
  iteration, in TodoMVC-WebComponents.
* A promise reaction now runs in the realm of its handler. When a
  script in an `<iframe>` settled a promise that belonged to the parent
  page, the page's `then` callbacks and `await` continuations ran with
  the frame as the current realm, so DOM objects they created were
  tied to the frame and kept it alive after it was removed.
* Releasing a removed frame's realm also lets go of detached nodes that
  belonged to the frame's document.
* `js_eval_budget_ms` may now be set above 60 seconds (up to one hour),
  and the page-script monitor follows it instead of halting at 60
  seconds regardless. The default is unchanged. The new
  `NS_JS_EVAL_BUDGET_MS` environment variable sets it for one run, which
  long-running benchmarks need.

1.0.47:
======
* SVG SMIL animation runs. `<animate>`, `<set>`, `<animateTransform>`
  and `<animateMotion>` (with `path` or `<mpath>`) animate inline SVG:
  `values`/`from`/`to`/`by`, `keyTimes`, `keySplines`, `calcMode`,
  `repeatCount`/`repeatDur`, `fill="freeze"`, `additive`, `accumulate`,
  and `begin`/`end` as offsets or as another animation's `id.begin` /
  `id.end`. `<svg>` gains `pauseAnimations()`, `unpauseAnimations()`,
  `animationsPaused()`, `getCurrentTime()` and `setCurrentTime()`, and
  the animation elements gain `beginElement()`, `endElement()`,
  `getStartTime()`, `getSimpleDuration()` and `targetElement`, with the
  `SVGAnimateElement` family of interfaces. Before, nothing moved and a
  page calling `pauseAnimations()` threw a `TypeError` (#1103).
* SMIL follow-up: `begin` and `end` accept events (`begin="click"`,
  `begin="button.mouseover+1s"`, `end="other.begin"`); animation
  elements fire `beginEvent`, `endEvent` and `repeatEvent` (a
  `TimeEvent`, with `onbegin`/`onend`/`onrepeat`); and an SVG used as an
  image (`<img>`, CSS background) animates.
* Mouse events inside an inline `<svg>` now target the shape under the
  pointer instead of the `<svg>` element, so a click or hover handler
  on a `<path>` or `<circle>` runs.
* Security: a page can no longer save files without the user taking
  part. A download goes through when the user has just loaded the page
  or clicked or typed in it; a further download the page starts on its
  own shows the permission bar ("This site wants to download a file"),
  and after "Not now" the page's remaining attempts are dropped until
  the user acts again. Before, a page could save any number of files
  into the download folder with no click and no prompt.
* Security: a download name can no longer begin with a dot. Leading
  dots become underscores, so a page cannot place a hidden file such as
  `.bash_aliases` in the download folder.
* `docs/security-review-report.md` gains a review of the GTK shell,
  run under sanitizers on a virtual display. It confirms that a page
  can start downloads with no click and no prompt, and that download
  names may begin with a dot; the URL bar, popups, script dialogs,
  fullscreen, clipboard and permission prompts held up.
* Security: an error raised by a script loaded from another origin
  without CORS now reaches `window.onerror` as "Script error." with no
  file, position or error object, as HTML requires. Before, the page
  that embedded the script received the full message, which exposed
  fragments of cross-origin responses loaded as a script. The same
  applies to scripts on `file:` pages, to redirects that end on another
  origin, and to `importScripts()` in workers. A script with the
  `crossorigin` attribute whose response passes the CORS check keeps
  its full error details.
* Security: Content-Security-Policy `style-src` now applies to inline
  styles. A `<style>` element needs `'unsafe-inline'`, a matching nonce
  or a matching hash; a `style` attribute needs `'unsafe-inline'`, or
  `'unsafe-hashes'` with a matching hash. `style-src-attr` is honoured
  on its own instead of being folded into `style-src`. Styles set from
  script through `element.style`, `cssText` and constructable style
  sheets are not affected.
* `docs/security-review-report.md` reviews the source for security
  vulnerabilities at commit `21339ac`, with a sanitizer build, two
  fuzzers and about 200 web-policy probes run against the renderer. No
  memory-corruption bug was found. Confirmed: script errors from
  cross-origin scripts are not muted, CSP `style-src` is not applied to
  inline styles, and `import()` of `data:`/`blob:` modules skips
  `script-src`. The review changed no source file.
* Windows: the browser follows the display scale setting at 125%, 150%
  and 175%. GTK on Windows scales widgets by whole factors only, so at
  those settings only the interface text grew; the tab strip, toolbar
  icons, buttons and web pages stayed at 100% size. Pages are now laid
  out and painted at the display scale (`devicePixelRatio` 1.5 at 150%)
  and the browser's own interface scales with it. Page zoom still reads
  100%. `NS_UI_SCALE` overrides the factor. Ported from Northstar #240.
* Removed the last XSLT surface: the empty `XSLTProcessor` constructor
  and the `xslt` value of `<link as>`. The engine never ran XSLT, so
  feature detection now reports that truthfully, in line with its
  removal from other browsers.
* JS: the performance timeline reports long tasks. A task that keeps
  the main thread for 50 ms or more adds a `longtask` entry and a
  `long-animation-frame` entry (with `blockingDuration`), delivered to
  `PerformanceObserver` and listed by `performance.getEntriesByType()`.
  Script attribution (`scripts`) and the style and layout breakdown are
  not measured and read as empty or zero.
* HTML: `prerender` and `prerender_until_script` speculation rules are
  honoured as a prefetch of the target document, for same-origin URLs
  and matching links. The page is fetched ahead of the navigation, not
  rendered ahead of it, so `document.prerendering` stays false.
* CSS: `random()` is supported in style sheet declarations, with the
  optional step and the sharing options (`auto`, a dashed identifier,
  `element-shared`, `fixed <number>`). A value stays the same for an
  element across restyles and differs between elements.
* CSS: `sibling-index()` and `sibling-count()` now resolve to each
  element's own position in ordinary declarations; they evaluated as 1
  outside container queries.
* CSS: `text-decoration-inset` with `auto` or one length shortens (or,
  when negative, extends) underlines, overlines and line-throughs at
  both ends. The two-value form is not supported yet.
* JS: text modules. `import text from "./file.txt" with { type: "text"
  }` and the dynamic `import(url, { with: { type: "text" } })` load a
  resource as a string, for `http(s):`, `data:` and `blob:` URLs.
* JS: `Response`, `Request` and `Blob` have `textStream()`, a
  `ReadableStream` of decoded text. A response returned by `fetch()` is
  now an instance of `Response`, so it inherits prototype methods.
* SVG: the Path Data API. `SVGPathElement` has `getPathData()` (with
  `{ normalize: true }` reducing a path to absolute `M`, `L`, `C` and
  `Z`), `setPathData()` and `getPathSegmentAtLength()`.
* JS: the Media Session API is available: `navigator.mediaSession` with
  `metadata` (`MediaMetadata`), `playbackState`, `setActionHandler()`,
  `setPositionState()` and the promise-returning
  `setMicrophoneActive()` / `setCameraActive()` /
  `setScreenshareActive()`. The media keys delivered to a page (play,
  pause, stop, next, previous, seek) run the page's action handlers.
* Compression dictionary transport (RFC 9842) is supported. A response
  with `Use-As-Dictionary` is kept as a dictionary for the URLs its
  `match` pattern covers; later requests to them send
  `Available-Dictionary` (and `Dictionary-ID`) and accept the `dcb`
  (Brotli) and `dcz` (Zstandard) codings, which are decoded against the
  dictionary after its hash is checked. `<link
  rel="compression-dictionary">` fetches a dictionary ahead of use.
  Dictionaries are held in memory per renderer and picked up again from
  the HTTP cache when the dictionary resource is next requested.
* Security: the `Connection-Allowlist` response header is enforced. A
  document that sends it may only connect to URLs matching one of its
  patterns (`response-origin`, or URL patterns with `*` wildcards and
  regular-expression groups): subresources, `fetch()`, XHR, WebSocket,
  EventSource and preconnects to anything else are blocked, on every
  redirect hop. A header that cannot be parsed blocks every connection.
  Navigations are not restricted, and
  `Connection-Allowlist-Report-Only` is not acted on.
* HTML and URL parsing moved from the vendored lexbor library to the
  project's own parsers in safe Rust, shared with Southstar: `src/html5_rs/`
  (WHATWG tokenizer and tree builder) and `src/url_rs/` (WHATWG URL with
  UTS #46 IDNA). The HTML parser builds DOM nodes directly instead of
  building a second tree and copying it, which cut peak memory by about 45% when
  parsing a 15 MB document. Text after `<frameset>` is now
  handled as the standard says, and international host names follow UTS #46
  more closely. `src/lexbor/` (about 289,000 lines of C) is gone.
* Build: Rust (`rustc` 1.91 or newer) is now a required toolchain. meson
  compiles the parser crates with plain `rustc`; no Cargo and no crates
  are used. The Android build needs the matching `rustup` target, and the
  release containers fall back to `rustup` where the distribution's
  `rustc` is older.
* WebCrypto: `crypto.subtle` supports ChaCha20-Poly1305 (generate,
  import, export, encrypt, decrypt, wrap and unwrap; 256-bit keys, 96-bit
  nonces, additional data), and the `raw-secret` key format for every
  symmetric algorithm.
* Security: Permissions Policy is supported. The `Permissions-Policy`
  response header and the `<iframe allow>` attribute (with
  `allowfullscreen`) decide which features a document and its frames may
  use, inherited down the frame tree with the standard default
  allowlists. It is enforced for `fullscreen`, `clipboard-write`,
  `sync-xhr`, `focus-without-user-activation` and the WebAuthn features,
  `navigator.permissions.query()` reports a disallowed feature as
  `denied`, and `document.featurePolicy` exposes the result.
* HTTPS-First now asks before it falls back to plain HTTP. When a site
  does not answer over HTTPS, a warning page explains the risk and offers
  to continue; the choice lasts for the tab. Loopback, private-network
  and single-label hosts, and addresses that fail to resolve, are not
  asked about.
* Build: libcurl 8.11 or newer, built with the `ws`/`wss` protocols, is
  now required (`meson setup` fails otherwise), so WebSocket is always
  available. Ubuntu 24.04's libcurl 8.5 is too old; Ubuntu 25.04 and
  Debian 13 qualify.
* `localStorage`: a page that writes and then navigates straight away
  no longer loses the write. Changes are still saved a second later,
  but they are now flushed before the next document reads storage.
* `:hover` matches in `matches()`, `closest()` and `querySelector*()`,
  not only in style sheets, so script checks such as jQuery's
  `.is(':hover')` see the element under the pointer.
* `HTMLMediaElement.error` holds a `MediaError` after an audio source
  fails to load or decode; it stayed `null`.
* Canvas games run much lighter: drawing to a 2D canvas repaints the
  page instead of laying the whole document out again, and
  `requestAnimationFrame` callbacks run once per frame instead of once
  per batch of pending events (a page with timers or a WebSocket ran
  them at well over 60 Hz).
* Fixed a memory leak: every URL the engine parsed or resolved stayed
  allocated for the life of the thread, so a page that was laid out
  repeatedly grew without bound.
* `keypress` events report the character code in `keyCode`, as other
  browsers do.
* Remote control: `screenshot` no longer fails on a page that redraws
  every frame.
* `text-shadow` set on an inline element (a link or span inside a line)
  is painted; only the block's own shadow was. Shadows of right-aligned
  and centred text are no longer cut off, and a shadow list may hold 16
  shadows instead of 8.
* A CSS `background-image` on a `<canvas>` element is loaded and
  painted.
* Layout: an empty block with `clear` set, but no float to clear, lets
  its margins collapse through like any other empty block.
* Security: lexbor is updated to upstream `e651d6b`, which fixes a
  double free and a read of an unset pointer when memory runs out while
  a document or its parser is being created.
* Packaging: the Arch, Alpine and RPM recipes carry the pinned PDF.js
  tarball as a second source, and `scripts/fetch-pdfjs.sh` fetches it
  for a Debian source package, so offline package builds include the
  PDF viewer.
* PDF viewer: a Find field searches the whole document, including
  pages not yet shown, and a Print button prints every page, one per
  sheet. Printing from the menu prints the pages currently shown.
* PDFs inside `<iframe>`, `<object>` and `<embed>` open in the PDF
  viewer. An iframe used to show the file's raw bytes and the other two
  showed nothing.
* PDF viewer: a toolbar shows the page position and offers zoom, fit to
  width and download; password-protected files ask for the password;
  small pages are no longer stretched to the window width.
* CSS: the legacy `-webkit-gradient(linear|radial, ...)` image syntax is
  supported, and `-webkit-`-prefixed aliases of standard properties
  (`-webkit-animation*`, `-webkit-transition*`, `-webkit-transform*`,
  `-webkit-box-shadow`, `-webkit-background-size`, the flexbox
  properties and others) now apply instead of being dropped.
* Layout: text on a line that a later float joins is aligned in the
  space the float leaves, so centred text no longer overlaps a
  right-floated sibling.
* `WebSocket.protocol` reports the subprotocol the server selected.
* Audio: a page may hold 128 loaded `<audio>` elements instead of 16,
  so games that preload a pool of sound channels get all of them.
* Security: frames inside a document sandboxed by its
  `Content-Security-Policy` header inherit its opaque origin; they could
  read the site's cookies. The PDF viewer relies on this, and its own
  policy now allows only its nonce-marked script.
* PDF viewer: selectable text lines up with the page, pages far from
  view are released, oversized pages are scaled to a safe canvas size,
  `#page=N` opens at that page, the layout follows the window width,
  and the "cannot show" notice offers the file as a download.
* PDF documents open in a built-in viewer based on PDF.js instead of
  page images from poppler: text can be selected, links
  work, and pages render as they scroll into view. The viewer runs as
  sandboxed script with no network access and no access to the site's
  cookies or storage. The PDF.js release is fetched at build time
  (`-Dpdfjs`). poppler is no longer used: the `poppler` build option
  and the poppler-glib dependency are gone, and a build without PDF.js
  shows a notice with a link to the file.
* Security: a `Content-Security-Policy: sandbox` header on a top-level
  document now gives the document an opaque origin for cookies,
  storage, IndexedDB and fetch, as it already did for framed documents.
* XML parsing (`DOMParser`, XHR, XHTML documents and frames) now checks
  well-formedness properly: content after the root element, duplicate
  attributes, `<` in attribute values, undefined entities, bad character
  references, unbound namespace prefixes and similar errors are reported
  instead of accepted. Internal DTD entities are expanded, within a
  size budget. Elements may nest 512 deep instead of 256.
* Security: an XML text run of `&` characters no longer takes quadratic
  time to parse.
* `CompressionStream` and `DecompressionStream` now compress and
  decompress inside Workers. They passed bytes through unchanged there,
  which broke PDF.js and any other script that inflates data in a
  worker.
* `docs/code-review-report.md` reviews the source for unused,
  duplicate and insecure code, code a library could replace, hardening
  libraries and Mozilla-project dependencies, with a ranked list of
  proposed changes, and follow-up studies of expat for XML parsing and
  of PDF.js as the PDF viewer.
* Security: detached DOM nodes are no longer freed while the last
  layout may still point at them; they are released after the next
  layout instead. Fixes a possible use-after-free when a page removed
  elements and loaded a frame in the same turn.
* Security: unmapping a WebGPU buffer after its device was destroyed no
  longer copies into the released mapping; an MP4 file's tracks share
  one sample budget; a re-fetched image releases its previous decoded
  pixels.
* Security: Private Network Access now also checks requests that reuse
  an open connection, and `rel=preconnect` is checked against the page
  that asked for it. A site's address space, once seen, can only be
  re-recorded as more public, so a later navigation cannot relabel a
  public page as private (DNS rebinding).
* Security: `X-Frame-Options` and CSP `frame-ancestors` are checked
  against every ancestor frame up to the top page, not only the
  immediate parent, and a multi-valued `X-Frame-Options` is denied when
  any value says `DENY`.
* Security: a settings change requested by a page is limited to the
  settings the settings page offers, values longer than the
  confirmation dialog shows are refused, and clearing the history from
  a page needs the settings page to be open and a confirmation.
* Security: printed pages reach the browser shell as raw, size-checked
  pixels instead of PNG files; an external SVG `<use>` target that
  redirects to another origin is dropped; more program file types ask
  before a download is saved.
* Security: every GitHub Action the CI and release workflows run is
  pinned to a commit instead of a movable version tag, Dependabot waits
  seven days before proposing a new action release, and checkouts no
  longer leave the workflow token in the clone's git configuration.
* Security: the browser shell checks the popup messages it relays
  between tabs instead of trusting the sending renderer. A message is
  dropped unless its claimed origin is the sending tab's own, the one
  recorded when the popup was opened, or opaque; an opener call is
  relayed only while the popup is at its opener's origin, with the
  origin stamped by the shell and the call path validated. Popup
  message payloads are capped at 64 MB on both ends.
* Security: a service worker can only answer the fetches that were
  routed to it. The result it reports carried a request id that was not
  tied to the worker, so one worker could substitute the response of a
  fetch another worker in the same tab was handling.
* Security: a `ScriptProcessorNode` in a cross-origin iframe no longer
  runs its `onaudioprocess` handler as the top document. The realtime
  Web Audio pump now renders each `AudioContext` inside its own realm,
  and `URL.createObjectURL()` and `cookieStore` take the calling
  realm's URL instead of the ambient one.
* Security: a page can no longer rewrite the messages a popup and its
  opener exchange. They were serialised with `JSON.stringify` in the
  page's realm, so a page-defined `Object.prototype.toJSON` could forge
  `MessageEvent.origin` or turn a `postMessage` into a call of a
  function on a cross-origin opener. They are now serialised in C.
* View transitions animate: `document.startViewTransition()` captures
  the page as it is, runs the update, and cross-fades from the old
  picture to the new state over 250 ms. `ready` resolves when the fade
  starts and `finished` when it ends; `skipTransition()`, a new
  transition and the reduced-motion preference end it at once. This is
  the default whole-page cross-fade only: elements with
  `view-transition-name` do not move or resize separately and the
  `::view-transition-*` pseudo-elements cannot be styled yet.
* CSS: `interpolate-size: allow-keywords` works for `width` and
  `height`. A transition between a length and `auto`, `min-content`,
  `max-content` or `fit-content` now animates through the element's
  laid-out size instead of jumping, in both directions, so accordions
  and expanding panels need no script.
* CSS: `color-scheme` now decides colours. An element's used scheme
  comes from its `color-scheme` value, or from
  `<meta name="color-scheme">` when that is `normal`, together with the
  light/dark preference. `light-dark()` and the system colours
  (`Canvas`, `CanvasText`, `Field`, `ButtonFace`, `LinkText`, ...)
  resolve against it per element, the page canvas and default text
  colour follow the root's scheme, and built-in form controls are
  painted with system colours, so a page that opts into dark gets dark
  controls. A page that uses `light-dark()` without opting in now gets
  the light values; it used to follow the preference alone.
* HTML: interest invokers. A link or button with `interestfor="id"`
  shows interest in its target after the pointer rests on it for half
  a second or when it receives keyboard focus: the target gets an
  `interest` event and, if it is a popover, opens; moving away, focusing
  elsewhere or pressing Escape fires `loseinterest` and closes it.
  `:interest-source` and `:interest-target` match while interest lasts,
  and `interestForElement` and `InterestEvent` are available. The
  `interest-delay` properties are not supported; the delay is fixed.
* HTML: `fetchpriority` on `<img>`, `<script>` and `<link>` now changes
  the request's HTTP priority instead of only being reflected to
  script. `high` raises the urgency by two steps and `low` lowers it by
  two, so a hero image marked `high` is asked for ahead of other images.
* Keyboard focus is visible by default: the built-in style sheet gives
  `:focus-visible` a 2px outline, so links, buttons, form controls and
  `tabindex` elements show a ring when reached with Tab unless the page
  styles its own. `outline` is now painted for inline elements and for
  checkboxes and radio buttons, which drew none before, authored or not.
* A modal `<dialog>` dims the page behind it through a default
  `::backdrop` colour, which pages can override.
* JS: `document.startViewTransition()` exists and runs the update
  callback, returning a `ViewTransition` whose `updateCallbackDone`,
  `ready` and `finished` promises settle in order; `skipTransition()`,
  `types` and `document.activeViewTransition` are present. The DOM
  change is applied without an animation: snapshots and the
  `::view-transition-*` pseudo-elements are not rendered yet, so pages
  that call the API work but do not cross-fade.
* CSS/JS: the Custom Highlight API is supported: `new Highlight(...)`,
  the `CSS.highlights` registry and the `::highlight(name)`
  pseudo-element, which paints `color` and `background-color` over the
  registered ranges without changing the DOM. Higher `priority` paints
  on top.
* JS: `fetchLater(url, { method, body, activateAfter, signal })` queues
  a request that is sent when `activateAfter` elapses or the document
  goes away, whichever is first, and returns a result whose
  `activated` turns true once it is sent. Secure contexts only; pending
  requests are limited to 64 KiB and 64 entries per document.
* HTML: `<script type="speculationrules">` prefetch rules are honoured.
  URLs in a list rule, and links matched by a document rule
  (`href_matches`, `selector_matches`, `and`/`or`/`not`) whose
  `eagerness` is `immediate` or `eager`, are fetched ahead of time with
  `Sec-Purpose: prefetch`, like `<link rel="prefetch">`. Only same-site
  URLs are fetched, at most 20 per document. `prerender` rules are
  ignored. `HTMLScriptElement.supports()` is added and reports
  `speculationrules`.
* CSS: `@starting-style` is supported, at the top level and nested in a
  style rule. An element that is styled for the first time, or that
  leaves `display: none`, transitions from the values its
  `@starting-style` rules give it, so popovers, dialogs and inserted
  elements can animate in with plain CSS.
* CSS: `text-decoration-skip-ink` works. With the initial value `auto`
  a solid underline breaks where it would cross a glyph's descender;
  `none` draws it straight through as before. Underlines with a custom
  thickness or offset on inherited decorations now use the element's
  font size instead of assuming 16px.
* CSS: `resize` works. A textarea, and any box with `overflow` other
  than `visible` and `resize` other than `none`, shows a grip in its
  bottom-right corner; dragging it sets the element's inline `width`
  and `height`, limited to the axes the property allows. Textareas
  default to `resize: both`.
* CSS: `field-sizing: content` sizes a text input to its value (or its
  placeholder when empty) and a textarea to its lines, growing and
  shrinking as the text changes; `min-width`, `max-width` and an
  explicit `width` still apply.
* CSS: `scroll-behavior: smooth` and the `behavior: 'smooth'` option of
  `scrollTo()`, `scrollBy()`, `scroll()` and `scrollIntoView()` now
  animate the scroll over 300 ms, for the viewport and for scrollable
  elements, and so do `scrollTop` / `scrollLeft` assignments and
  same-document fragment navigation under a smooth scroller.
  `behavior: 'instant'` and the reduced-motion preference keep the jump.
  `window.scrollTo({ top })` no longer resets the horizontal position.
* CSS: `overscroll-behavior: contain` and `none` stop a wheel scroll
  from passing to the page once the scroller under the pointer has
  reached its end.
* CSS: `background-blend-mode` blends each background layer with the
  layers and background colour beneath it. The property parsed before
  but painted nothing, so `@supports` sent pages down a branch that did
  not work; the same held for the two properties above.
* Removed legacy compatibility surface that no current site needs:
  the `-ms-flexbox`, `-ms-inline-flexbox` and `-ms-grid` values of
  `display`; the `moz*` and `ms*` fullscreen methods, properties and
  change events (the standard and `webkit*` ones stay);
  `chrome.loadTimes()` and `chrome.csi()` (`window.chrome` stays as an
  empty object); the blinking animation of `<blink>`; and the
  `__shady_*` method copies installed for the ShadyDOM polyfill.
* Windows: `NS_MEDIA_NO_HW_DECODER=1`, the documented name, now turns
  off hardware decoding. The Media Foundation path read
  `NS_MEDIA_NO_HW_DECODE` instead.
* Docs: `AGENTS.md`, `docs/tab-isolation.md`, `docs/Linux.md` and the
  packaging scripts no longer describe a gdk-pixbuf image fallback, an
  external-player fallback or a GTK 4.6 floor.
* Security: a host name written with a trailing dot (`evil.co.uk.`) is
  matched against the public-suffix list without the dot. libpsl does
  not recognise `co.uk.` or `github.io.` as public suffixes, so such a
  host could set a `Domain=co.uk.` cookie sent to every `*.co.uk.` host,
  and unrelated tenants like `a.github.io.` and `b.github.io.` counted
  as one site for SameSite cookies and storage partitioning.
* Security: a `<video>` whose source redirects to another origin taints
  the canvas it is drawn to. The origin check used the URL the element
  asked for, not the one the bytes came from, so a page could point a
  video at its own redirect, draw the frames and read back another
  site's video with `getImageData`, `toDataURL` or WebGL `readPixels`.
* Docs: `docs/modernization-report.md` reviews the tree against
  GoogleChrome/modern-web-guidance: a support matrix for the features
  the guidance recommends, the legacy compatibility surface that can go,
  dated patterns in the C code and docs, and an ordered work plan.
* Hardening: a sandboxed renderer or audio helper may open a netlink
  socket for the routing protocol only, which is what name resolution
  uses; the other netlink families are refused.
* Security: the window process refuses a layer update that claims more
  than 4096 viewport layers. The count came from the renderer unchecked
  and the snapshot loop ran once per layer, so a compromised renderer
  could stall the user interface.
* Security: only the Safe Browsing warning page itself can follow its
  "continue anyway" link. Any page on the same host as a listed URL
  could navigate to it, which skipped the warning without a click and
  allow-listed the whole host.
* Security: an opaque (`no-cors`) `fetch()` response reports
  `redirected` as false. It reported the real value, which told a page
  whether a cross-origin URL redirects for the signed-in user.
* Security: when libpsl carries no built-in public-suffix list, a cookie
  with a `Domain` attribute is stored for the setting host only. The
  public-suffix test was skipped in that case, so `Domain=com` was
  accepted.
* Security: a renderer that runs without executable memory (WebGL and
  WebGPU both off) and the audio decoder can no longer call
  `memfd_create`. The seccomp filter refused `mprotect(PROT_EXEC)` and
  anonymous executable mappings but has to allow file-backed ones for
  loading libraries, and a memfd is a file: write code into it, map it
  executable. SECURITY.md now says what this mode does not cover.
* Security: web pages can no longer read the browser's own `about:`
  pages. `fetch()` and `XMLHttpRequest` accepted `about:start`, and every
  `about:` response passed the CORS check, so any site could read the
  start page and with it the user's most-visited sites. A request that
  is not a navigation now gets an `about:` page only from another
  `about:` page, and the navigation gate and the fetch path share one
  list of privileged pages.
* SECURITY.md is rewritten at about a third of its length and checked
  against the code: it now covers the remote-control server, the
  renderer's Seatbelt exec denial, the newer CSP directives and the full
  set of image, PDF and media decoders, and it drops the external-player
  handoff, the runtime reuse on same-origin navigation and other claims
  the code no longer matches.
* Security: a navigation that reuses the JavaScript runtime drops its
  record of fetches that are still in flight. Their entries stayed in the
  table that an `AbortSignal` handler looks requests up in, and each
  entry pointed at request state that was freed when the response
  arrived, so a handler kept from the previous document could reach
  freed memory.
* Security: settling a WebAuthn request no longer uses its pending
  record after page script may have freed it. A getter the page put on
  `Object.prototype`, or a replaced `DOMException`, ran while the reply
  was being turned into the promise's result and could abort the request,
  which freed the record and its resolver functions that the engine then
  read and called.
* Security: `insertAdjacentHTML` with `beforebegin` or `afterend` moves
  every parsed node into the document before any page script can run.
  Bookkeeping for the first inserted node could call a page-defined
  getter that detached the reference element; the remaining nodes then
  stayed in the temporary fragment, were still entered in the document's
  id, class and tag indexes, and were freed with the fragment, leaving
  the indexes pointing at freed nodes.
* Security: the `DataTransfer` of a clipboard or drag event is created in
  the realm of the frame that receives the event. It was always built
  with the top page's `DataTransfer`, so text pasted into a cross-origin
  frame passed through the embedding page's (replaceable) `setData`
  first, and the frame received an object of the page's realm.
* Security: `relatedTarget` on mouse, pointer, drag and focus events
  never names a node of another document. Moving the pointer across the
  edge of an `<iframe>` gave the frame an element of the embedding page
  and gave the page an element of the framed document, across origins.
  The embedding page now sees the `<iframe>` element and the frame sees
  `null`.
* Security: a message that cannot be copied into the receiving frame is
  delivered as `null`. When the copy of `postMessage` data into the
  receiver's realm failed, the receiver was handed the sender's original
  object, and a receiving frame could make the copy fail on purpose or
  remove the engine's delivery hook, gaining an object of the sender's
  realm across origins. The delivery hook is no longer visible to pages.
* Security: `storage` events reach only frames that share the storage
  area. A write to the page's `localStorage` or `sessionStorage` was
  announced to every frame, cross-origin ones included, with the page's
  own Storage object attached, so an embedded third-party frame could
  watch each key and value and read and write the rest of the storage.
* Security: imported modules follow CORS and the document's CSP. A
  static or dynamic `import` of a cross-origin URL was fetched and used
  without an `Access-Control-Allow-Origin` check, so a page could read
  any cross-origin JSON through a JSON module, and `script-src` was not
  applied to imports. A cross-origin import now needs the header, is
  sent without cookies, and is refused when `script-src` or the
  mixed-content rule forbids it.
* Security: an import map applies only to the document that declared it.
  The tab kept one import map for every frame, so a cross-origin frame
  could add entries that redirected the embedding page's later module
  imports to scripts of the frame's choosing. Entries are now kept per
  frame and dropped when the frame loads another document or the page
  navigates.
* Security: the `document.cookie` accessor on `Document.prototype` reads
  and writes cookies for the document of its own realm only. It used the
  URL of whatever document was current and one cached value for the whole
  tab, so a cross-origin frame that called the accessor directly could
  read the embedding page's cookies, and a frame sandboxed without
  `allow-same-origin` could read and set its origin's cookies.
* Security: `Range.prototype.toString` stays inside one document. The
  native text walk climbed out of a frame's document into the embedding
  page and descended into embedded frames and shadow trees, so a page
  could read a cross-origin frame's text and a frame could read the page
  around it.
* Security: the table methods (`createTHead`, `createCaption`,
  `insertRow`, `deleteRow` and the rest) and a NodeIterator's reference
  node no longer reach into an embedded frame's document or a shadow
  tree. Called on a table that contained an `<iframe>`, they searched the
  framed document as well and returned or changed its nodes, across
  origins.
* Security: WebGPU objects are registered in every JavaScript runtime.
  The WebGPU classes were set up only in the first runtime a renderer
  created, so after a navigation their finalizers never ran and a canvas
  context could outlive its runtime and be handed to a later page. A
  canvas context is now only reused inside the runtime that made it.
* Security: `OffscreenCanvas.getContext('webgpu')` returns null in a
  worker, as the WebGL contexts already did. It used to create a context
  from the worker thread in the table the main thread paints from.
* The default JavaScript engine is now Fabrice Bellard's QuickJS, forked
  in-tree at `src/quickjs-bellard/` from upstream master `e585640`. The
  quickjs-ng fork stays in the tree: `-Dquickjs=quickjs-ng` builds it.
  See `docs/quickjs-bellard-default.md`.
* Security: the heap hardening is ported to Bellard's QuickJS. Its heap
  lives in the 4 GB cage, values and heap pointer fields are 32-bit cage
  offsets, host pointers, native function pointers and realms sit in
  tables outside the cage, class and atom lookups are bounded, and
  ArrayBuffer backing stores must be cage memory. test262 gives the same
  result as the unmodified engine.
* The rest of the quickjs-ng fork's browser support is ported to
  Bellard's QuickJS, so the default build no longer differs from the
  quickjs-ng build there: the state kept on platform objects such as
  `XMLHttpRequest` is hidden from page script and attribute writes go
  through the interface's setter, engine-implemented members print as
  `[native code]` and stay out of a page's stack traces, interface
  methods refuse a foreign `this`, named access on a frame's window
  resolves in the frame, the engine's global helpers are not enumerable,
  `Intl` follows the browser's language, `RegExp.$1`, `fn.caller` and
  `Error.captureStackTrace` exist, and the engine's own scripts are
  embedded as bytecode instead of being parsed in every process.
* Bellard's QuickJS gains the browser hooks the quickjs-ng fork had: a
  Content Security Policy without `'unsafe-eval'` refuses `eval()` and
  `Function()` on it too, cross-frame calls, promise jobs and native
  functions run in the right realm, and views on an imported
  `WebAssembly.Memory` survive instantiation. `Intl` and `Temporal` are
  built from upstream's own implementations.
* Security: external stylesheets are made valid UTF-8 before they are
  parsed. A CSS string ending in a truncated multi-byte sequence became
  generated-content text that several text walkers could read a few
  bytes past.
* Security: the camera code no longer trusts the frame geometry a V4L2
  device reports. Sizes are capped, odd YUYV widths are refused, the
  driver's line stride is used, a frame is converted only when the
  buffer holds all of it, and the output starts zeroed, so a virtual or
  faulty device cannot make the renderer read past the frame buffer.
* Security: `window.find()` no longer searches the text of embedded
  frames, which let a page test whether a string occurs in a
  cross-origin `<iframe>`.
* Security: a cross-origin `<iframe>` could end up sharing the
  `document.fonts` object with the page that embeds it, and through it
  reach functions of the other document. Only the top-level document
  keeps a persistent `document.fonts` object now. Script run from queued
  tasks such as the `canvas.toBlob` callback also runs with its own
  frame's URL again, and `XMLHttpRequest`, `WebSocket`, `EventSource` and
  `sendBeacon` take their origin from the document that created them
  rather than from whichever document happened to be running, so such a
  callback can no longer issue same-origin requests to the embedding
  page.
* Security: a frame sandboxed without `allow-same-origin` can no longer
  get the embedding site's origin through a worker. Workers started from
  it have the origin `null`, may only load `blob:` and `data:` scripts,
  and send their requests without cookies; `SharedWorker` and service
  worker registration are refused there. A service worker now controls
  only requests from documents of its own origin, a request it declines
  to answer keeps its credentials mode, and internal request markers are
  no longer passed to its fetch handler. Worker and `importScripts`
  scripts must be served with a JavaScript MIME type.
* Security: on Linux the audio helper now runs as two processes. The one
  that decodes media files never opens a sound device and holds no
  socket; it writes mixed PCM into a pipe. A second process owns the
  PulseAudio, PipeWire or ALSA connection and only copies range-checked
  samples from the pipe to the device, so a decoder compromised through
  a media file cannot reach the sound server. Audio output gains roughly
  30–40 ms of latency.
* Security: on Linux a renderer can open the camera and sound devices
  only when it was started for a tab whose site holds the camera
  permission and has asked for the camera. Every other renderer's
  sandbox leaves `/dev/video*` and `/dev/snd` out, so a compromised
  renderer cannot record silently. The first time a site is allowed to
  use the camera in a tab, and when a tab that had it navigates to
  another site, the tab's renderer is replaced and the page reloads;
  session storage, the pending form submission and the navigation's
  initiator carry over.
* Security hardening: decoded video frames start from a zeroed buffer,
  so a short colour conversion cannot leave uninitialised memory in a
  frame a page can read back through a canvas; an SVG mask whose surface
  failed to render is skipped instead of dereferenced; and
  `TextDecoder` no longer leaves a stray exception pending when its
  stream state is not a buffer.
* Security: WebGPU operations that wait for a driver callback
  (`mapAsync`, `requestAdapter`, `requestDevice`, `popErrorScope`,
  `onSubmittedWorkDone` and canvas readback) no longer hand the driver a
  pointer into their own stack frame. If the wait timed out, a callback
  delivered later would have written into a dead frame.
* Security: SVG files used as images or as external `<use>` targets are
  now made valid UTF-8 before they are parsed, like every other
  document. Several text walkers assume valid UTF-8 and could read a few
  bytes past the end of a string that ended in a truncated multi-byte
  sequence.
* Security: a zstd-compressed response is no longer cut short when the
  decoder still holds output after consuming the last input bytes.
* Security: `new WebAssembly.Memory()` and `memory.grow()` now throw
  `RangeError` when the JavaScript heap cage cannot supply the memory,
  instead of writing through a null pointer and crashing the renderer.
* Security: two DOM walkers that recursed without a depth limit — the
  one collecting `<foreignObject>` elements under an inline `<svg>` and
  the one collecting an iframe document's images — now stop at the same
  depth as every other walker, so a very deeply nested document cannot
  exhaust the renderer's stack through them.
* Docs: SECURITY.md is brought back in line with the code — the SQLite
  cookie store, FTP top-level navigations, the audio helper's socket
  rules and its retained sound-server connection, and the list of
  settings that apply without a prompt.
* Security: on Linux a renderer or media helper can no longer read all
  of `~/.config`, `~/.local/share`, `~/.cache` and `/run`. It now gets
  only the font, graphics-cache, media-plugin, MIME and spell-check
  directories it uses there and the resolver, udev and driver
  directories under `/run`, so other applications' credentials,
  removable media and other browsers' profiles are out of a compromised
  renderer's reach.
* Security: renderers and the audio helper are started with an allow-
  listed environment — locale, home and XDG directories, display, proxy
  and certificate settings, graphics, media and `NS_*` variables —
  instead of everything the browser was launched with, so API tokens,
  `SSH_AUTH_SOCK` and the session bus address are no longer in a
  renderer's memory.
* Security: a sandboxed Linux renderer no longer connects to the
  desktop's X11 or Wayland display to get an OpenGL context for WebGL.
  When the EGL stack lacks the surfaceless platform it now tries the EGL
  device platform (which also covers the NVIDIA driver), and if neither
  exists WebGL is off in that renderer instead of handing it a display
  connection. `NS_WEBGL_ALLOW_DISPLAY=1` restores the old fallback.
* Security: the Linux renderer's seccomp filter no longer allows System
  V shared memory, semaphores or message queues, so a compromised
  renderer cannot attach other applications' shared-memory segments. The
  audio helper keeps them for ALSA's dmix; microphone capture through an
  ALSA dsnoop device no longer works inside the renderer.
* Security: on Linux a renderer or media helper that cannot load its
  seccomp filter now exits instead of continuing with a warning, as it
  already did for Landlock, and a socket rule that fails to install no
  longer opens every socket family. `NS_ALLOW_NO_SECCOMP=1` restores the
  old tolerance.
* Security: on Linux a compromised renderer can no longer signal other
  processes through `rt_sigqueueinfo`, `rt_tgsigqueueinfo` or
  `fcntl(F_SETOWN/F_SETSIG)`, nor change another process's resource
  limits through `prlimit64`; the seccomp filter now restricts those
  calls to the renderer's own process.
* Security: more file types prompt before they are saved — disk images,
  Office macro documents, Windows shell and installer formats, and
  further shell and macOS script types. The move of a finished download
  out of the staging directory now checks that the file it moved is the
  regular file it inspected, so a compromised renderer cannot swap in a
  directory.
* Security: Content-Security-Policy now honours `script-src-elem`,
  `script-src-attr`, `style-src-elem` and `style-src-attr`; a policy
  that restricted scripts only through `script-src-elem` used to enforce
  nothing. Directives are split on every ASCII whitespace character, so
  a `<meta>` policy with a line break after the directive name is no
  longer ignored.
* Security: the address bar no longer shows a URL's userinfo, so
  `https://bank.example@evil.test/` displays as `https://evil.test/`,
  and history records it the same way. Percent-escapes are decoded for
  display only in the path, query and fragment, and only into printable
  non-ASCII letters; escaped spaces, slashes, `@` and their Unicode
  look-alikes stay escaped. The bar shows a long URL from its start
  instead of its end.
* Security: the private-network guard no longer skips documents without
  a network origin. A top-level `data:` page, or a sandboxed frame's
  WebSocket or EventSource, counted as an unknown address space and
  could reach localhost and LAN hosts from a public site; such documents
  are now treated as public (`file:` pages stay local).
* Security: a sandboxed `<iframe>` without `allow-same-origin` now has an
  opaque origin on the network too, not only for storage and cookies.
  `fetch`, `XMLHttpRequest`, `sendBeacon`, `WebSocket` and `EventSource`
  from such a frame send `Origin: null`, are always cross-origin, are
  preflighted, and carry no cookies unless the request asks to include
  credentials; before, they ran with the embedding site's origin and
  cookies and could read its pages. A sandboxed frame can no longer
  navigate the top-level page without `allow-top-navigation` (or
  `allow-top-navigation-by-user-activation` plus a user gesture), and
  can open a new window only with both `allow-popups` and
  `allow-popups-to-escape-sandbox`, because a popup cannot yet inherit
  the sandbox. `window.open(url, '_self')` inside a frame navigates that
  frame instead of the whole tab.
* Security: a corrupted JavaScript heap can no longer make an
  ArrayBuffer's free or resize hook release memory outside the heap cage.
  The buffer's data pointer was masked into the cage whenever scripts
  read through it, but handed unmasked to the hooks that free, resize and
  transfer it and to the SharedArrayBuffer serializer. Those hand-offs
  are masked now too (`docs/heap-hardening.md`, review finding H4).
* Security: a native function's `magic` number, declared argument count
  and `this`-type brand no longer come from the JavaScript heap. Many
  builtins use the magic number as an index into their own tables, and
  the brand chose which class a DOM method accepts as `this` through an
  unchecked index; a corrupted heap could forge any of them. They now
  live in the trusted code-pointer table entry with the function itself
  (`docs/heap-hardening.md`, review finding H2b).
* Security: a corrupted JavaScript heap can no longer run code in another
  JavaScript runtime's realm. Functions name their realm by an index into
  a process-wide table, which a page's heap shares with its workers and
  the extension host; a forged index ran page code with another runtime's
  context, on another thread or with the extension host's globals. Realm
  lookups now check that the context belongs to the calling runtime
  (`docs/heap-hardening.md`, review finding H3).
* Security: a corrupted JavaScript heap can no longer call a native
  function through the wrong signature. The heap names native functions
  by an index into a table outside the cage, but the table did not record
  how each function is meant to be called, so a forged index or calling
  convention could run, say, a script-facing function as an ArrayBuffer
  reallocation hook, handing it arguments it would read as pointers.
  Every entry now records its call kind and every call checks it
  (`docs/heap-hardening.md`, review finding H2).
* Security: a corrupted JavaScript heap can no longer make the engine
  call a function pointer read from outside its class table. An object's
  class id, stored in the heap, chose the class whose call, finalizer,
  garbage-collector and exotic-property hooks the engine runs, and was
  used without a bounds check; a forged id read those pointers from
  memory past the table. Class lookups from an object now abort on an
  unregistered id (`docs/heap-hardening.md`, review finding H1).
* Security: WebAssembly's runtime structures no longer live in the
  JavaScript heap cage. Every allocation the WebAssembly runtime made came
  from the cage, including the memory instance that holds a module's
  memory base and bounds, its import tables of native functions and its
  execution stack, so a corrupted heap could aim wasm loads and stores
  anywhere in the process. Only linear memory, which scripts address
  directly, stays in the cage (`docs/heap-hardening.md`, review finding
  C3).
* Security: the JavaScript engine's atom table, atom hash and shape hash
  now live outside the heap cage. The atom table and shape hash hold raw
  pointers the engine reads strings through and counts references on, so
  a corrupted heap that overwrote one entry had an arbitrary read and an
  increment or decrement anywhere in the process. Atom indexes read from
  the heap are now bounds-checked against the table
  (`docs/heap-hardening.md`, review finding C2).
* Security: a corrupted JavaScript heap can no longer make the engine
  hand heap memory to the C library's `free()`. The engine chose how to
  release a block from a header stored inside the heap cage; a forged
  header sent a cage address to libc `free()` or `realloc()`, or made the
  free path write through an address computed from the header. While the
  cage is active the block's address now decides, and the cage allocator
  validates every block it takes back (`docs/heap-hardening.md`, review
  finding C1).
* Security: a corrupted JavaScript heap can no longer make the engine
  call a native function of its choosing through a lazily created
  builtin. Such a property kept a raw pointer to its static definition,
  whose C function pointer the engine registers when the property is
  first read; it now holds an index into a table outside the heap cage
  (stage 3a.2 batch 8 of `docs/heap-hardening.md`). Accessor getters and
  setters, variable references in property slots and every pointer in
  ES module records are now 32-bit cage offsets as well, which completes
  stage 3a.2.
* Security: the last raw pointers inside the JavaScript engine's internal
  structures, other than module records and bytecode, are now 32-bit
  offsets into the heap cage (stage 3a.2 batch 7 of
  `docs/heap-hardening.md`): a typed array's links to its object and
  buffer, a regular expression's pattern and compiled program, Map and
  Set hash buckets, record owners and iterator cursors, weak-reference
  records, promise resolution state, async-generator back pointers,
  iterator-helper buffers and function source text. A corrupted heap can
  no longer point any of them outside the cage.

1.0.46:
======
* Build: `-Dquickjs=quickjs` builds Bellard's newest QuickJS (`e5ac135`),
  which brings seventeen upstream fixes, most for memory safety, and
  applies twelve local security patches: four for faults reported
  upstream that it still has, and eight ports of the fork's own fixes for
  faults its code shares. `scripts/bump-bellard-quickjs.sh` moves the pin to
  upstream's newest commit and checks that the patches still apply.
* Fixed: an async generator answers every request queued while it was
  running or returning. Once it had finished, it settled one queued
  `next()` and left the rest pending forever, keeping the generator
  alive; `next()` calls queued behind a `return()` never settled at all.
* Security: a function with more than 65534 block scopes (for example
  33000 `for` loops) no longer crashes the renderer. The scope limit
  raised a SyntaxError that most callers ignored, so parsing went on and
  unwound the scope stack past its bottom, reading outside the parser's
  scope array. The parser now stops at the next token once the limit is
  reached.
* The browser name in the title bar now carries the running version,
  "Nordstjernen Web Browser 1.0.x", as the window title already did.
* Pages served as `application/xhtml+xml` are parsed as XML, as Chrome
  does. They went through the HTML parser, so `<style><![CDATA[ ... ]]>`
  kept the CDATA markers in the style text and every rule in it was
  dropped, `<script><![CDATA[` was a syntax error, `&gt;` inside a style
  sheet stayed `&gt;`, and `document.contentType` said `text/html`. Now
  CDATA sections and character references are decoded, the HTML named
  entities (`&times;`, `&mdash;`) resolve as under an XHTML doctype,
  `<template>` children go into its `content`, the doctype keeps its
  public and system identifiers, type selectors and attribute selector
  names and values in style sheets match case-sensitively, `getAttribute`,
  `setAttribute`, `removeAttribute` and `toggleAttribute` match attribute
  names exactly (an element moved into an HTML document lowercases the
  name it looks up there), an inline script wrapped as
  `/* <![CDATA[ */ ... /* ]]> */` runs, and `contentType` is
  `application/xhtml+xml`. A script element whose text is split over
  several text or CDATA nodes now runs as one program, also in HTML; each
  node ran on its own, so `/* a` in one and ` */ 1;` in the next were two
  syntax errors. The XML parser, which `DOMParser` and XML iframes share,
  now also turns `\r\n` and a lone `\r` into `\n` and a tab or newline
  inside an attribute value into a space. A document that is not
  well-formed still falls back to the HTML parser instead of Chrome's
  error page. Example: the shared WPT reference
  `ref-filled-green-100px-square.xht` shows its green square; in
  css/CSS2/margin-padding-clear and css/CSS2/abspos 578 more reftests pass
  (606 of 711, was 29).
* Security: `ShadowRealm.prototype.evaluate` and `importValue` no longer
  crash the renderer. The heap hardening stored the realm as a
  context-table index, but the getter still read it as a heap offset.
* Fixed: `Date` setters such as `setMinutes(NaN)` now make the date
  invalid, and `DataView` `byteOffset`/`byteLength` return 0 for a view
  whose buffer was detached or shrunk instead of throwing.
* Security: the engine refuses a SharedArrayBuffer backing store that an
  embedder's allocation hook returns from outside the heap cage, frees it
  through that hook and throws a TypeError. The bundled libc allocates
  worker SharedArrayBuffers in the cage, so the `qjs` tool and the test262
  runner no longer crash in the Atomics tests. The browser installs no such
  hook and was not affected.
* Build: the QuickJS CMake tree builds the cage allocator, so
  `run-test262` and `qjs` link again.
* Security: the engine's intrusive lists (GC object list, typed-array
  views, map records, job queue, module lists) verify that both
  neighbours point back before every insert and unlink, so a corrupted
  link aborts instead of writing a pointer to an address of the
  attacker's choosing (stage 3a.2 batch 1 of `docs/heap-hardening.md`).
* Maintenance: the QuickJS heap hardening is kept in `quickjs-cptr.h`,
  `quickjs-hardening.h` and `quickjs-cage.c` rather than inside
  `quickjs.c`, and `scripts/quickjs-cage-rewrite.py` lists the
  compressed fields and re-applies or checks their accesses after an
  upstream refresh (`docs/vendored-engine-updates.md`).
* Security: the pointer fields inside JavaScript objects and shapes are
  now 32-bit cage offsets rather than raw addresses (stage 3a.2, batches
  2 and 3 of `docs/heap-hardening.md`): an object's shape, property
  array, fast-array values, mapped-arguments and closure variable arrays
  and home object, a shape's prototype and hash-chain link, and the
  opcode, constant-pool, closure-variable, variable-definition and line
  tables of compiled functions, the weak-reference chains of objects and
  symbols, string-slice parents, and every internal class structure
  behind the object's opaque slot (ArrayBuffer, typed arrays, Map and
  Set, Proxy, promises, generators, iterators, bound functions and the
  bytecode pointer of functions). A corrupted field can therefore only
  name cage memory, and the encoder refuses a pointer from outside the
  cage instead of truncating it. Intl objects keep their libc-allocated
  structure in the tagged pointer table.
  tables of compiled functions. A corrupted field can therefore only name
  cage memory.
  and home object, and a shape's prototype and hash-chain link. A
  corrupted field can therefore only name cage memory.
* CI: the scheduled `sysroot-bump` workflow no longer fails when the
  repository forbids GitHub Actions from opening pull requests; it pushes the
  bump branch, warns with the compare link and the two ways to enable the
  pull request (the Actions workflow-permission setting or the
  `SYSROOT_BUMP_TOKEN` secret), and ends green.
* QuickJS robustness: `String.prototype.normalize` and `localeCompare`
  sorted each run of combining marks with an insertion sort, so a string of
  alternating marks cost time quadratic in its length (200,000 marks took
  29 s, with no way to interrupt it). Long runs now use a linear counting
  sort on the combining class (8 ms for the same input).
* QuickJS robustness: `JS_ReadObject` rejects a symbol tag that names a
  string atom and no longer leaks an atom reference per symbol read; the
  writer clears its cycle mark when it refuses a SharedArrayBuffer, so the
  next serialization of that buffer does not report a false circular
  reference, and skips the tombstone records a suspended Map/Set iterator
  leaves behind instead of misaligning the stream; shrinking `length` on a
  sparse array with many index properties now removes all of them.
* QuickJS robustness: number parsing clamps the decimal exponent before
  adjusting it, so `Number("0.0000000001e-2147483639")` is 0 rather than
  the result of a signed overflow; a function with more than 65534 scopes
  is a SyntaxError instead of wrapping scope indexes; `Atomics.wait`
  timeouts beyond the nanosecond range wait indefinitely instead of
  overflowing; `JS_GetUint8Array` reports the current length of a
  length-tracking view over a shrunk resizable buffer.
* QuickJS robustness: `Array.prototype` `copyWithin`, `concat`, `reverse`,
  `slice`/`splice`, `flat`, `sort` and `fill` now poll the interrupt handler
  in their generic loops, so an array-like with a length near 2^53 and no
  elements can no longer spin the renderer past the script watchdog.
* QuickJS robustness: `BigInt` exponentiation no longer leaks its running
  product when the result is too large; setting `Error.stackTraceLimit`
  releases the previous value and a non-function `Error.prepareStackTrace`
  no longer leaks a reference per error; a failed allocation in
  `Function.prototype.bind`, in destructuring-label allocation or while
  emitting a class brand check now fails cleanly instead of dereferencing a
  null pointer or writing before the label array.
* Security (QuickJS): the runtime allocators refuse requests above a
  quarter of the address space. Sizes close to `SIZE_MAX` (a negative length
  converted to an unsigned size) wrapped in the arena's header and alignment
  arithmetic and in the memory-limit check, turning such a request into a
  tiny block instead of an out-of-memory failure.
* Security (QuickJS): string concatenation appended in place to a string
  that was the last reference to a registered property-name atom, leaving
  the atom table holding the old hash for the new contents; two distinct
  atoms could then spell the same property name. In-place appends now skip
  atom strings.
* Security (QuickJS): a property key taken from a substring longer than
  1 KiB became an atom that still referenced the parent string, and freeing
  the atom never released that reference; a page looping over such keys
  grew memory without bound and the engine could not reclaim it.
* Security: JavaScript values are now 8 bytes and hold a 32-bit offset
  into the heap cage instead of a raw pointer (`JS_CAGE_BOXING`, stage
  3a.1 of `docs/heap-hardening.md`), so a property slot, array element,
  stack slot or constant can only ever name memory inside the cage, and
  all of them take half the space. The cage moved into the engine
  (`src/quickjs/quickjs-cage.c`): `JS_NewRuntime()` reserves it on first
  use and the in-tree `qjs`/`qjsc` tools run the same layout as the
  browser. It is 4 GB per process and the runtime refuses to start
  without it; AddressSanitizer and 32-bit builds keep the classic
  layouts. `NS_JS_HEAP_CAGE=0` is gone.
* Security: the JavaScript runtime and every context now live in trusted
  memory outside the heap cage, and heap objects refer to a context
  through an index into a trusted context table instead of a raw
  pointer (C functions, bytecode, wrapped functions, promise jobs,
  FinalizationRegistry records, Atomics waiters, auto-init property
  records). The job-queue and C-module init function pointers join the
  code pointer table. A forged realm can therefore only select a live
  context, and the class table with its finalizer and call hooks is out
  of reach of a corrupted heap (stage 3p of `docs/heap-hardening.md`).
* Security: host objects and native function pointers no longer sit as
  raw addresses in JavaScript heap objects (stage 2b of
  `docs/heap-hardening.md`). `JS_SetOpaque` stores the browser's DOM
  nodes, WebGPU handles, workers, sockets and other host pointers in a
  table outside the heap cage tagged with the class id, and
  `JS_GetOpaque` returns nothing when the tag does not match; C function
  objects, C-function data records, C closures and ArrayBuffer
  reallocation hooks hold an index into an append-only code pointer
  table instead of a code address. A corrupted heap can therefore at
  most name another live object of the same class or another registered
  function, never an arbitrary address. The document gains an inventory
  of the raw pointers that remain and the stage that removes each.
* Security: ArrayBuffer data pointers and the cached typed-array element
  pointers are now masked into the JavaScript heap cage on every read, so
  a forged buffer with an arbitrary address and length reaches cage or
  guard memory only (stage 2a of `docs/heap-hardening.md`). Every
  ArrayBuffer backing store must now lie inside the cage: WebAssembly
  linear memory and WAMR's own allocations come from a shared heap inside
  it, and WebGPU `getMappedRange()` returns a cage copy that is written
  back on `unmap()` instead of aliasing the driver's memory.
* Security (QuickJS): `dbuf_printf` passed a negative `vsnprintf` result
  (an oversized width or precision) to the buffer as an unsigned length,
  which copied until the process faulted; it now records an error instead.
  `std.sprintf`/`printf` in the `qjs` tool also reject widths and precisions
  over nine digits.
* Security (QuickJS): `JS_WriteObject` (structured clone for `postMessage`
  and IndexedDB) fetched array elements with an ordinary property get, so an
  accessor on the array or on `Array.prototype` ran page code while the
  serializer still held raw shape and Map-record pointers of the enclosing
  objects (use-after-free). Only own data properties are written now; an
  accessor element is a TypeError and a hole serializes as `undefined`.
* Security (QuickJS): `JS_ReadObject` with object references kept only raw
  pointers to the objects it had created; a serialized object with a repeated
  property name, or a Map with a repeated key, freed the earlier value while
  a later back-reference could still name it (use-after-free). The reader
  now holds a reference to every table entry until it finishes.
* Security: the JavaScript heap now lives in its own reserved address
  range (`src/js_cage.c`), separate from the process heap that holds the
  DOM, layout, network buffers and IPC framing, with inaccessible guard
  regions on both sides. Every QuickJS runtime (page, dedicated worker,
  extension host) allocates from a heap of its own inside that range
  through the engine's public allocator hook, so the engine source is
  untouched. The allocator keeps all bookkeeping outside the range,
  decommits released memory and aborts on foreign, misaligned or repeated
  frees. This is the first stage of the V8-style heap hardening tracked
  in `docs/heap-hardening.md`; `NS_JS_HEAP_CAGE=0` falls back to the
  process heap.
* Security (QuickJS): a RegExp read back with `JS_ReadObject` (structured
  clone for `postMessage` and IndexedDB) carried its compiled regexp bytecode
  verbatim, and only the header was validated before the regexp executor
  ran it. The reader now keeps the pattern and flags and recompiles the
  expression, so no bytecode from the serialized form is ever executed.
* Security (QuickJS): the rejection handler `AsyncDisposableStack` chains
  onto a disposer's returned promise was created with length 0 and read its
  first argument unconditionally; a page that replaced `Promise.prototype.then`
  and called the handler with no arguments made the engine read past the
  argument array. The handler is now declared with length 1 and checks the
  argument count.
* Security (QuickJS): `FinalizationRegistry.prototype.unregister` freed each
  matching entry's held value while still walking the registry's entry list;
  when that value was the target of the next entry, the next entry was freed
  under the loop (use-after-free). Matching entries are now unlinked first and
  freed afterwards, as the registry finalizer already does.
* Security (QuickJS): a function whose captured-variable count exceeded
  65535 (reachable with a direct `eval` in a function with tens of thousands
  of parameters and locals) had that count and the per-variable indexes
  truncated to 16 bits, so the interpreter read and wrote `var_refs` slots
  outside the frame. Compilation now fails with a SyntaxError, as it already
  does for too many arguments, locals or closure variables.
* Security (QuickJS): `for (await using x of y)` inside a non-async function
  (in module code or a class static block) was accepted by the parser; the
  resulting `await` ran in an ordinary frame and left closures pointing at a
  dead C stack. The parser now rejects it with a SyntaxError, as it already
  did for the other `await using` forms.
* WebDriver: `nordstjernen --webdriver[=PORT]` serves the W3C WebDriver
  protocol on the loopback interface, so Selenium, WebdriverIO and other
  clients can drive the browser (`browserName: "nordstjernen"`). The server
  (`src/gtk/webdriver.c`) is an engine-protocol shell: each WebDriver window
  is a sandboxed renderer of its own, ticked and rendered on a frame cadence
  as a tab is. Sessions and capabilities, navigation and history, windows,
  frames and window rects, element lookup by every strategy with implicit
  waits and shadow roots, element state, click, clear and send keys through
  the renderer's own input path, sync and async scripts with promise
  results, cookies (HttpOnly included), the actions API with real double
  clicks, context clicks and trusted wheel events, screenshots of the
  viewport or an element, and print to PDF. Sessions are private unless
  `ns:options` asks for the profile. The page-side helper
  (`data/js/webdriver-page.js`) runs in a QuickJS context of its own beside
  the page, reached through the new `/webdriver` renderer endpoint; cookies
  go through the new `/cookies` endpoint. Requests with a foreign `Host`, an
  `Origin` header or a form-style body are refused. See docs/webdriver.md.
* CI: the Linux, macOS, Windows and Java workflows put the pinned
  wgpu-native release into meson's package cache through the GitHub REST
  API (`scripts/prefetch-wrap.sh`) before `meson setup`, because the
  github.com release-download pages were answering 504. The wrap's
  checksum is checked first, and on any failure meson downloads the
  release itself as before.
* CI: the Windows workflow uses the MSYS2 that the runner image already
  ships (`release: false`) instead of downloading the MSYS2 installer from
  its GitHub release, which failed the same way; packages still come from
  the MSYS2 mirrors.
* Android: fetch-prebuilt-deps.ps1 fetches the dependency sysroot through
  the GitHub REST API (the release by tag, then each asset by id) instead
  of the github.com release-download pages, which were answering slowly
  enough to time out with 504. Each request is retried on a timeout, a
  408/429 or a 5xx response, up to five attempts with growing waits, and
  is authenticated with GH_TOKEN when that is set.
* Testing: `scripts/wpt-reftest.py` runs the web-platform-tests reftests,
  which `wpt-run.sh` skips and which hold most of the CSS layout tests.
  It renders each test and its references at 800x600 with `--dump=png`
  and compares them as wptrunner does, `<meta name="fuzzy">` included.
  `--baseline` lists the tests a change fixed or broke against an earlier
  run and exits 1 on a newly failing one, and `--chrome` runs the same
  tests in Chrome to separate Nordstjernen's failures from Chrome's.
* Security: a web page can no longer take over the remote-control (MCP)
  helper. The helper cached itself under `Symbol.for('nordstjernen.remote')`,
  so a page could plant its own object there and decide what `read_page`,
  `find`, `form_input` and the other page tools reported to the agent, and
  where its clicks went. The renderer now runs the helper in a QuickJS
  context of its own, out of page script's reach; the `--mcp` server and the
  Java agent send a JSON request (`remote_call`, `/remote-call`) instead of
  helper source.
* The browser starts on about:start again. Since 1.0.42's session store a
  plain launch reopened the tabs of the previous run; the stored tabs are
  now reopened only by the watchdog after a crash, and a normal start
  discards them.
* macOS: the Homebrew cask is gone. The `homebrew` workflow no longer
  updates nordstjernen-web/homebrew-tap on release, and the README and
  docs/macOS.md no longer offer `brew install --cask`; install from the
  release `.dmg`. Building from source still uses Homebrew for the
  dependencies.

1.0.45:
======
* The New Tab page shows "Nordstjernen Web Browser" and the version under
  the logo again, as in 1.0.44.
* about:nordstjernen names the Safe Browsing API in use (Google Safe Browsing
  v5, local-list mode).
* Fix: links to a Settings section (about:nordstjernen's "Change in
  Settings", History's "Clear browsing data…") opened an empty page,
  because an about: page was looked up with its `#fragment` or `?query`
  still attached. The page name is now matched without them, which also
  stops `about:history#x` from skipping the web-content gate.
* about:nordstjernen lists the installed WebExtensions (name, id, version,
  content scripts and blocking rules) and says where to install unpacked
  ones. The page is now readable only from built-in pages, as
  about:settings is, since the extension list fingerprints the user.
* Security: Google Safe Browsing. Every navigation and redirect is checked
  against Google's phishing, malware and unwanted-software lists (Safe
  Browsing v5, local-list mode) as well as the local blocklist, and a match
  shows a warning page that names the threat. The hash-prefix lists are kept
  on the device and verified against Google's checksum; only a 4-byte prefix
  is sent to Google, and only when an address matches one. On by default,
  switched off with Settings → Privacy → "Block dangerous sites". The API key
  is read from `NS_SAFE_BROWSING_API_KEY` at build time, which the release
  workflows take from a repository secret; a build without a key keeps the
  local blocklist only. about:nordstjernen gains a Safe Browsing section with
  the status, each list's size and update times, and the tab's check, lookup
  and block counts.
* Security: browsing history is now owned by the shell alone. The
  `history.sqlite` store moved to the state directory (which sandboxed
  renderers have no Landlock rule for, as with the remote-control token),
  renderers no longer open it, and `about:history` is rendered by the
  shell and handed to the renderer as a page rather than read from the
  database inside the content process. A compromised renderer can no
  longer read or tamper with the user's history. Recording and the
  "Clear browsing data" action run in the shell; the renderer signals a
  requested clear over the render side-channel. Existing history is moved
  from the old data-directory location on first start.
* Forms: a `<select>` styled with its own background or border draws its
  arrow inside its padding box. With an explicit `width` the arrow was
  placed from the start of the text plus the CSS width, so padding and
  border pushed it past the right edge of the control.
* Paint: a rounded border whose sides differ in width or colour splits
  its corners within the corner area. Each side was clipped to a triangle
  reaching the point where two corner diagonals meet, which for a thick top
  border lies past the bottom of the box, so the top colour drew a strip
  along the bottom edge and the bottom colour covered the middle of the top.
* Text: `font-variant-numeric` reaches the shaper as OpenType features
  (`tnum`, `pnum`, `lnum`, `onum`, `frac`, `afrc`, `ordn`, `zero`). It was
  parsed but ignored, so `tabular-nums` columns of times and prices kept
  proportional digits and did not line up.
* UI: the window chrome turns dark with the dark colour scheme, using the
  same slate tones as the built-in pages, the status pill no longer shows
  "Done" after every load, built-in pages declare their own favicons
  (History, Settings, About, folder listing, error and Safe Browsing
  pages), and the New Tab address bar is empty. On macOS the window buttons
  sit on the left as traffic lights at native spacing, page scrollbars
  overlay the page and fade when idle, and the tab strip carries no title;
  the toolbar's Nordstjernen button moved into the menu. Tabs are 220 px
  wide and shrink evenly, with separators, and the active tab keeps its
  close button when it is the only one. A new tab focuses the address bar. The address bar shows a "Not
  secure" chip on plain HTTP and invalid certificates and a red
  "Dangerous" chip on a Safe Browsing block (loopback addresses get no
  chip), built-in pages show a "Nordstjernen" chip and file pages a "File"
  chip, error tabs are titled with the host, New Tab tiles carry short
  site names, and both search fields name
  the search engine. The
  file:// folder listing and the Safe Browsing warning use the shared page
  style with a dark variant. New Tab lists the most visited sites (not in
  private windows). Settings marks the current section, puts Cookies
  before Browsing data and shows off switches at 3:1 contrast without
  animating them on load. History day headers are always English, without
  the double space, and tiles take the letter of the registrable domain.
  A failed connection reads "This site can't be reached" instead of
  claiming the device is offline, with the address and the libcurl message
  under Details. Settings saves the home page on change (New Tab page or a
  custom address) without a Save button; About lists Security first.
* macOS: the renderer's Seatbelt profile denies starting programs and
  sending Apple Events. Only the renderer opts in, so the browser window
  and the headless driver can still launch their renderer.
* Security: requests for the settings, config, history and view-source
  backends are refused unless they come from one of the browser's own
  pages. A request with no top-level URL used to be let through; now only
  a browser-initiated top-level navigation qualifies, judged by its own
  URL. The navigation gate and the backend share one check.
* The iOS port is removed: the `ios/` UIKit shell, its cross-compile and
  sysroot scripts, the `-Dios` meson option, `docs/iOS.md` and the
  `TARGET_OS_IPHONE` guards in the engine are gone. iOS is not supported;
  Android keeps the GTK-free engine build.
* Android: the prebuilt dependency sysroot is pinned by
  `android/sysroot.lock` (an immutable per-commit release tag plus the
  sha256 of its `SHA256SUMS`) instead of following the rolling `latest`
  release. The fetch script refuses a release whose
  `SHA256SUMS` no longer hashes to the locked value, CI verifies the
  build-provenance attestation when one is present (required once an
  attested release is locked), and the new `sysroot-bump` workflow opens a
  pull request with the dependency manifest diff whenever a newer attested
  sysroot release is published.
* Network: the libcurl protocol allow-list is built from the protocols the
  linked libcurl provides, so an `ftp`-less libcurl (the mobile dependency
  sysroots now compile in only HTTP(S), FTP(S) and WebSocket, after the
  dependency repository's security review) no longer makes the
  `CURLOPT_PROTOCOLS_STR` call fail and fall back to libcurl's defaults.
* Android: `fetch-prebuilt-deps` verifies each sysroot asset's GitHub
  build-provenance attestation when an authenticated `gh` CLI is available
  (`NORDSTJERNEN_REQUIRE_ATTESTATION=1` makes it mandatory; a missing
  attestation, as after a Sigstore outage, only warns) and accepts the new
  immutable per-commit release tags for pinning. The sysroot itself picks
  up brotli 1.2.1 (CVE-2026-111497), curl 8.23.0, expat 2.10.0, freetype
  2.15.0 and sqlite 3.54.1.
* CI: the Android workflows hand `gh` the job token, so the attestation check
  can run instead of failing every Android build, and the FreeBSD and NetBSD
  builds find glslang under `/usr/local` and `/usr/pkg` (neither ships a
  `glslang.pc`), which had failed their configure since WebGL began requiring it.
* Layout: `grid-auto-flow: column` places items pinned to a column
  before the auto-placed ones and adds rows for them, and counts the rows
  that row-placed items span. An item pinned to a full column was pushed
  into a new column, so a two-column story grid grew to 24 columns with
  the lead story collapsed and the headlines drawn over each other.
* Frames: `scrollTo`, `scrollBy` and the root element's `scrollTop` /
  `scrollLeft` inside an iframe no longer scroll the top-level page, and
  `scrollIntoView` from a cross-origin frame no longer moves it. An ad
  frame calling `scrollTo(0, 0)` repainted the top page at its start
  while the page itself stayed scrolled, so a scrolled news page showed
  its header and first stories instead of the content at that position.
* Layout: auto horizontal margins on a float compute to zero. A
  `float: right` box with `margin-right: auto` and a set width took the
  free space as margin and ended up at the left edge, with the text that
  should wrap beside it pushed below it.
* CSS: `vw`, `vh`, `vmin` and `vmax` lengths resolved by the shared
  dimension helper (the `<img sizes>` attribute, font sizes and a few
  paint paths) came out as the bare number, so `sizes="40vw"` meant 40px
  and responsive images picked the smallest candidate and were drawn at
  a few dozen pixels wide.
* Text: a web font that has a glyph for an emoji code point is used for
  it. Emoji-presentation characters were always shaped with the system
  colour emoji font, whatever `font-family` said, so icon fonts that map
  such code points (fontello, for instance) showed a colour emoji instead
  of their icon: linux.org.ru's tag icon was a red bookmark. Loaded web
  fonts in the family list are now tried before the emoji font; system
  fonts are not, so ordinary emoji stay in colour.
* Lists: an `inside` disc, circle or square marker is followed by a 1 em
  gap, as in Chrome, instead of a word space, and whitespace at the start
  of the item no longer adds to it. List text started about 10 px further
  left than in other browsers and wrapped at different words; the Top 10
  list on linux.org.ru now breaks its lines where Chrome does.
* Layout: an image whose width comes from its height and aspect ratio
  contributes its real width to a flex container's size. The max-content
  measure of a replaced element that had not been laid out yet fell back
  to a fixed 200 px, so a `display:flex` link holding a 93 px logo
  (`<img height=30>`) took 200 px of the row. On mail.ru that pushed the
  project links right and the page's overflow logic hid two of them.
* Fetch: a `Request` has a `signal`, and its attributes live on
  `Request.prototype` as in other browsers. The attributes were own data
  properties of each object and `signal` did not exist, so
  `fetch(request)` could not be aborted through the request, and the
  widely used AbortController polyfill, which checks
  `Request.prototype.hasOwnProperty('signal')`, decided the browser needed
  it and replaced `window.fetch`. On mail.ru that assignment threw,
  because the page makes `fetch` read-only, and stopped its start-up: the
  news list, weather and calendar stayed grey placeholders.
* Security: an animated WebGL canvas that shrinks no longer overflows its
  picture. On Windows and macOS an animated canvas is copied out through
  two pixel buffers sized for the frame; resizing the canvas replaced
  the picture but kept the buffers, and a frame still in flight was then
  copied whole into the smaller picture, a heap overflow of the page's
  own pixels. The buffers are now dropped on resize, and a frame is only
  copied into a picture of the size it was read for.
* Security: a WebGL call keeps its own GL context while page script runs
  inside it. Converting an argument can run page script (`valueOf`, a
  getter, `toString`), and that script could call a second WebGL
  context, which made the second context current for the rest of the
  first call. `readPixels` then sized its copy by one context's rules and
  wrote with the other's pack state, an out-of-bounds write into the
  page's buffer with an offset the page chose; texture uploads read past
  their source the same way, and multi-draw validated against the wrong
  buffers. Every such conversion now restores the calling context.
* Security: web fonts and external SVG references are fetched for the
  document, not for its `<base href>`. A page's base address only says
  how to resolve relative URLs, but the engine also gave it to the
  network layer as the page making the request. With
  `<base href="https://bank.example/">` a page's `@font-face` or
  `FontFace` load became a first-party request to the bank, with its
  `SameSite=Strict` cookies, and slipped past the page's own CSP
  `font-src`; an external `<use>` reference was judged same-origin
  against the base address too. Both now use the document's address.
* Security: a form only collects the fields of its own document. A
  frame's document hangs under the `<iframe>` element, and finding a
  field's form walked straight through it, as did a `form="id"` lookup,
  so a page that put a cross-origin frame inside its own `<form>` (a
  bank's login frame, say) submitted the frame's fields, the password
  typed into it included, to an address of its choosing. Form owners,
  form scans and validation now stop at a document, and a form inside a
  frame is scanned from the frame's own document.
* Security: a form submitted with the keyboard is a page navigation. The
  renderer remembers the address a page asked to open so the shell can
  tell a page's navigation from one the user typed, but the key release
  that follows Enter erased it before the shell opened the address. A
  form sent to another site by pressing Enter therefore went out like a
  typed address, with that site's `SameSite=Strict` cookies,
  `Sec-Fetch-Site: none` and the target's own `Origin`. The address is
  now kept until the next navigation replaces it.
* Forms: pressing Enter in a field submits with the form's default
  button, and a `method="dialog"` form never navigates. Enter submitted
  with the text field itself, so a login form whose button said
  `formmethod="post"` went out as a GET and the password landed in the
  address bar, history and server logs. A dialog-method form submitted
  by a click or Enter also navigated with every field in the query
  string; it now closes its `<dialog>`, or does nothing outside one, as
  the standard says. The headless mode had the same faults and now also
  honours `formmethod` and `formaction`.
* Security: a navigation started by a `data:` document is cross-site. The
  engine names the page that starts a navigation by its origin and
  dropped the name when the page had none, so the request looked as if
  the user had typed the address. A page could navigate itself to a
  `data:` document that submits a form to another site, and the POST
  went out with that site's `SameSite=Strict` cookies,
  `Sec-Fetch-Site: none` and the target's own `Origin`, which beat every
  CSRF defence short of a token. Such navigations now carry an opaque
  initiator: no Strict cookies, `Sec-Fetch-Site: cross-site` and
  `Origin: null`.
* Security: the tab icon is fetched as an image of the page. The icon a
  page names in `<link rel=icon>` was requested with no page behind it,
  the way the browser fetches for itself, so it carried the icon site's
  own first-party cookies, `SameSite=Strict` ones included, and skipped
  third-party cookie blocking, the Private Network Access guard, CSP
  `img-src` and the HSTS-store rule. Any page could aim it at another
  site to forge a logged-in GET, or use it as a tracking pixel with
  first-party cookies. It now goes out as a cross-site image request of
  the page, and only `http:`, `https:` and `data:` icons are fetched.
* Security: the audio helper is confined like a renderer. It decodes
  the media a page plays, yet its sandbox skipped the renderer's extra
  rules, so a decoder bug there could write the settings and the
  remote-control token, open Unix sockets such as the session D-Bus, and
  write anywhere in `/tmp` and Downloads. The helper now gets read-only
  config and runtime directories, no state or Downloads directory, no
  new Unix sockets once its sound device is open, no anonymous
  executable memory, and a private temporary directory under the
  browser's cache.
* Security: a framed document can no longer climb out of its frame. A
  frame's document hangs under the `<iframe>` element of the page that
  embeds it, and `getRootNode()`, `previousSibling`/`nextSibling` of the
  document, and the TreeWalker and NodeIterator parent steps followed
  that link into the embedding page. Script in a cross-origin frame (an
  advertisement, say) got the parent's `document`, could read and change
  its DOM and run script as the parent through an inserted inline
  handler. A document is now the root of every one of those walks.
* Navigation: a form, a link or `window.open()` that names a frame loads
  that frame. `target="name"`, `formtarget` and the second argument of
  `window.open` were only understood as `_blank`, `_top` and friends; any
  other name was treated as the current window, so a form posted into a
  hidden `<iframe name=...>` replaced the page with the server's reply
  and a link meant for a sibling frame loaded in place of its own. The
  name is now looked up among the frames of the document, then of the
  whole page for documents of the same origin, and the request, POST body
  included, goes to that frame. `window.open` into an existing frame is
  not a popup and needs no user gesture.
* Frames: `innerWidth` and `innerHeight` in a cross-origin frame are the
  frame's size. A frame's window reads them from its frame element, but
  the engine's own update of the window metrics assigned the top window's
  size to whichever realm was current, and assigning to these properties
  replaces the reading accessor with the value. A cross-origin frame has
  a realm of its own, so its sizes froze at the top window's: a 300 x 200
  frame in a 900 x 800 window reported 900 x 800.
* Network: `fetch()` and XMLHttpRequest GETs say `Sec-Fetch-Mode: cors`.
  The header was derived from the method alone, so every GET that was not
  a navigation went out as `no-cors`, which describes an `<img>` or a
  `<script>`, not a script-made request; servers that screen requests by
  their fetch metadata refused them. Requests the engine already knows to
  be CORS requests (fetch, XHR, sendBeacon) and font loads now say
  `cors`. A frame navigation with GET no longer carries an `Origin`
  header. Reddit's front page stopped after its first 8 posts and now
  continues to 66.
* Layout: a percentage height on `<html>` or `<body>` inside a frame is
  a percentage of the frame. The root elements took the top window's
  height as their base wherever they were, so `html, body { height: 100% }`
  in a 300 x 200 frame of an 800 px tall window made the frame's document
  800 px tall: an application shell in a frame overflowed it and its
  bottom edge was cut off. The base is now the height of the frame the
  document is shown in, and follows the frame when it is resized.
* Layout: an `<iframe>` styled `display: flex`, `grid`, `inline-flex` or
  `table` shows its document. The frame's box became a flex or grid
  container and its document, which is not an element, was not laid out
  or painted at all; `display: table` gave the frame the height of the
  page. A frame lays its document out itself, so only the outer display
  type applies and the inner one is used as `flow-root`;
  `getComputedStyle` still reports the authored value. Gmail's Chat view
  sizes its main frame with `display: flex`: the pane was blank and now
  shows the conversation list.
* Service workers: the request for a service worker's script carries
  `Service-Worker: script`, as the specification requires. Servers use
  the header to tell a registration from a page fetching the file;
  `chat.google.com/serviceworker.js` answers 400 without it and 200 with
  it, so the Chat frames in Gmail never got their worker.
* Frames: `message`, `hashchange` and `popstate` listeners on a frame's
  window follow the listener rules. A frame keeps these three in lists of
  its own, and the lists held bare functions: a listener given as an
  object with `handleEvent` was never called, one added twice ran twice,
  `{once: true}` was ignored, and an exception a listener threw vanished.
  They now behave as on the top window, and the exception is reported as
  an `error` event on the frame's own window.
* Scripts: script elements a page inserts run in the order they were
  inserted. An element inserted while a script, a timer or an event
  handler was running went on one queue, one inserted from a
  MessageChannel or `message` handler on another, and each pass ran the
  head of both, so of three chunks inserted A, B, C the third could run
  before the second. Code loaders that fetch chunks in parallel with
  `async = false` and schedule through a MessageChannel rely on the order;
  Gmail's widget frames ran a chunk before the one defining its helpers
  and reported "not a function". The queues are now drained one root at a
  time, oldest insertion first.
* Frames: XMLHttpRequest and `navigator.sendBeacon` called while a
  script-inserted or module script is being evaluated inside a frame
  resolve their URL against the frame's document. The engine entered the
  script's own URL as the document URL for the length of the evaluation,
  so a relative request went to the host the script was served from, with
  that host as its `Origin`; an application frame whose bundle comes from
  a CDN sent its start-up requests to the CDN. Gmail's widget frames
  posted their error reports to `www.gstatic.com` this way.
* Frames: `Document.prototype` in a cross-origin frame carries the
  document's members. A frame's realm got its document with every method
  as an own property and a bare `Document.prototype`, so
  `Document.prototype.createElement.call(document, 'div')` and
  `Object.getOwnPropertyDescriptor(Document.prototype, 'cookie')` failed
  with "Cannot read properties of undefined", reading
  `Document.prototype.write` threw, and a script that replaced
  `Document.prototype.createElement` saw none of the calls. The frame's
  prototypes now get the members the top document's do and the frame
  document's own methods move onto its prototype.
* Frames: a frame reaches a same-origin sibling through its cross-origin
  parent. `parent[name]`, `parent.frames[name]` and `parent[index]` gave
  an opaque proxy for every child of a cross-origin parent, also for a
  child with the reader's own origin, so a callback path such as
  `parent['brain']._frameReady` threw SecurityError. The frame now gets
  the sibling's real window when the origins recorded for the two realms
  match, its own window for its own name, and the proxy otherwise. Gmail's
  Chat frames start this way: the Chat view's navigation was empty with
  five SecurityErrors in the console and now lists the conversations.
* Security: closing a page used a freed table. Tearing a page down
  destroyed its canvas-state table and left the pointer in place, then
  freed the DOM nodes that scripts had detached; freeing a node looks its
  canvas state up, in the table that was already gone. Leaving a YouTube
  watch page for another site hung the renderer in that lookup about two
  times in three. The pointer is cleared with the table.
* Security: a cross-origin frame could reach the real window of its
  parent, of a sibling frame or of the top page, and with it their
  documents. The proxy a frame holds for a foreign window kept its cache
  in a WeakMap and built `postMessage` arguments with `concat`, both
  through prototypes the frame's own page can replace, so an overridden
  `WeakMap.prototype.has` or `Array.prototype.concat` was handed the
  window behind the proxy. A message from one frame to another carried a
  `source` proxy made for the top page, whose `parent` and `top` are the
  top page's window. The proxy now calls the built-ins it captured before
  any page script ran, the `source` of a message is chosen by the engine
  for the realm that receives it, and whether two windows share an origin
  is read from the origin recorded when each frame's realm was created,
  never from `origin` or `location`, which a page can redefine.
* Network: the HSTS store is kept in memory and written only when it
  changes. Every request handed libcurl the HSTS file, which libcurl read
  at the start of the transfer, on the one thread that drives all
  transfers, and rewrote when the transfer ended. On Windows that read
  could wait 15 s on the antivirus scanner, and every request in flight
  waited with it. libcurl now gets the entries through its read and write
  callbacks; the file keeps its format and is saved when a host is added,
  removed or changed.
* HTTP cache: a body the page stored or read a moment ago is served from
  memory. A second request for the same URL used to read the body file
  back from disk straight after writing it; on Windows that open waits for
  the antivirus scanner, and it was made holding the cache lock, so one
  slow open held up every other request. Bodies up to 2 MB, 16 MB in all,
  are kept per renderer, and a copy is only used while the cache index
  still describes the same response.
* Network: the alt-svc cache file is used only when HTTP/3 is enabled.
  libcurl read `altsvc.txt` when each request was set up and rewrote it
  when each request ended, though its records only ever lead to HTTP/3,
  which is off unless `NS_FORCE_HTTP3` is set. On Windows, opening a file
  that was rewritten a moment ago can wait on the antivirus scanner for
  seconds; on x.com three requests were seen parked in that open for 15 s.
* Fixed: the first change after a burst of script layout reads could take
  0.7 s to show. The layout dampener, which rations relayouts for a page
  that keeps mutating itself with nobody at the keyboard, also counted the
  layouts a script forces by reading sizes, which it can neither skip nor
  ration. A page that measured a few elements while starting up (YouTube's
  player) tripped it, and the next real update waited out the ration. Only
  the relayouts the dampener can hold back are counted now.
* Performance: changing a DOM tree that is not in the document no longer
  forces a layout of the document. `append`, `prepend`, `replaceChildren`,
  `removeChild`, `remove`, `replaceChild`, `before`, `after`, `replaceWith`,
  `innerHTML`, `outerHTML`, `textContent`, `innerText`,
  `insertAdjacentHTML/Element/Text`, `splitText` and `normalize` marked the
  whole document dirty even on a detached element or a `DocumentFragment`,
  so a script that builds a widget off-document and reads a size as it goes
  (YouTube's player does) paid for a full layout at every read. On a
  1,500-row page, building 100 detached nodes that way went from 1.5 s to
  under a millisecond.
* Java: `org.nordstjernen.swing.BrowserView`, a Swing component that shows
  a page and lets the user work it: painting, scrollbars, wheel and keyboard
  scrolling, zoom, text selection and the clipboard, dropped files, back
  and forward, find, and following the navigations a page asks for. What
  the surrounding application decides (title and address to show,
  downloads, permission prompts, context menus, new windows) comes to a
  listener. The Java browser is now that component plus its chrome, about
  half the size it was.
* Java browser: a page's timers keep running while nothing moves. The
  window stopped asking the renderer for anything once three frames came
  back unchanged, so a `setTimeout` or a late response did nothing until
  the mouse moved. It now ticks the page when the renderer says its next
  timer is due. The title and address follow a script that changes them
  (`document.title`, `history.pushState`), and the context menu offers
  "Open Link in New Window".
* Security: nested `display: inline-block` boxes no longer take exponential
  time to lay out. Measuring an inline run that contains atomic boxes laid
  out every atomic child for its natural width, again for its minimum
  width and a third time for real, and the run's measurement cache was
  switched off whenever a run held an atomic, so each nesting level tripled
  the work: twelve levels took fifty seconds and sixteen never finished. The
  natural and minimum widths of a run are now cached for the current layout
  pass when its atomics are inline-blocks, inline-tables or replaced boxes
  without percentage sizes, whose contributions do not depend on the
  available width; forty levels lay out in a fraction of a second, and the
  layout of the bundled render tests is unchanged.
* Security: WebGPU no longer lets a page drive the renderer into
  wgpu-native's fatal paths. `createBuffer` with an invalid descriptor used
  to produce a buffer the browser still treated as mapped, so one
  `getMappedRange()` call aborted the process; and the canvas readback the
  compositor performs each frame submitted its copy command without
  validation, so a destroyed current texture, an unusable `configure()`
  format or usage, a tiny `maxBufferSize` limit or a destroyed device
  aborted the renderer on the next paint. Buffer, target-texture and
  readback creation and the readback copy now run inside a validation
  error scope, and a failed step is dropped instead of submitted.
* Security: WebGL refuses `vertexAttribPointer` and `vertexAttribIPointer`
  when no array buffer is bound, and refuses every draw call when no program
  is in use, with `INVALID_OPERATION` as the specification requires. Both
  were forwarded to the driver, so on Windows, where the context is a
  compatibility profile, a page could record a client-memory pointer at an
  address of its choosing and have a program-less fixed-function draw read
  renderer memory from it into pixels it could then read back.
* Java: a browser for agents, `org.nordstjernen.agent`. `AgentBrowser`
  has tabs that keep their own scroll position and history, follow the
  navigations a page asks for, open its windows as new tabs, save downloads
  and settle after each action; a page is read as an outline of roles and
  names with element references (`ref_12`) to click, type into, hover,
  scroll to or set. `BrowserTools` offers those actions as named tools with
  JSON Schemas for any tool-calling framework, and `McpServer` serves them
  over the Model Context Protocol on stdio
  (`java -cp nordstjernen-java.jar org.nordstjernen.agent.McpServer`), with
  the same tool names as the desktop browser's `--mcp`. It is headless,
  needs no display and adds no dependency.
* HTML from a string. `ns_browser_open_html`, an `html` field on the
  protocol's `/open`, and `Page.setContent(html, baseUrl)` in Java show
  markup the caller already holds; the base URL resolves relative links and
  decides the origin, and may be a `file:` directory. `HtmlRenderer` is the
  one-call form: `renderer.pdf(html)` and `renderer.png(html, width)`.
* A resource policy for embedders. `POST /policy` and Java's
  `ResourcePolicy` say what a renderer may load: nothing at all, the public
  web only (no local files, no private or loopback address, also when a
  public name resolves to one), or an allow or deny list of hosts. It is
  checked on every hop of every request, redirects, `fetch`, preconnects,
  WebSocket and EventSource included, and again on the address a connection
  is made to.
* Java: `ContextOptions` takes a user agent, `Accept-Language`, a proxy,
  JavaScript and image switches and the colour scheme. `NS_ACCEPT_LANGUAGE`
  joins the engine's environment overrides.
* Fixed: with images turned off in Settings, the browser still fetched the
  images of a page. The layout-driven image fetch did not look at the
  setting; only the one-shot command-line renderer did.
* Fixed: clicking a `<label>` now focuses its text field, select or
  textarea, by mouse and from `label.click()`; before, only checkboxes and
  radio buttons reacted. And a focused button or link no longer counts as a
  focused text field, which had stopped the arrow, Page Up/Down and Space
  keys from scrolling the page after a button was clicked, and raised the
  on-screen keyboard on Android for any focused element.
* Fixed: a click on the right half of an inline box went to whatever came
  after it. A text field followed by a label lost every click on its right
  half to that label's control, and the last half-character of a link was
  not part of the link, which left a one-character link half dead. The
  lookup asked for the caret position nearest the point where it wanted the
  character under it. An image or inline-block inside a link is now the
  target of its own clicks rather than the link, and
  `document.elementFromPoint()` uses the same lookup, so it returns a link
  or span under the point where it used to return the enclosing block.
* Security: `window.open()` can no longer open `file:` URLs or privileged
  `about:` pages from a web page. The popup path skipped the navigation
  policy that `location` assignment goes through, the shell opened whatever
  URL the renderer named, and the popup's fresh renderer had no referrer, so
  the `file:`/`about:` gates took the load for a chrome-initiated one. The
  engine now applies the same policy to popups as to navigations, the shell
  accepts only `http(s):`, `data:`, `blob:`, `about:blank` and, from a local
  page, `file:` popups, and a popup's load carries its opener's origin as the
  initiator so a remote opener cannot reach local files or settings.
* Security hardening: the IndexedDB backend derives its storage partition
  from the calling realm, not from the shared top-level key, so a frame or
  realm other than the main document gets a `SecurityError` instead of the
  embedding page's databases, in private mode as well. A cross-origin frame
  could not reach the backend in practice (its `indexedDB` getter is denied
  before the polyfill runs), but the partition no longer relies on that.
* Security: canvas 2D state no longer outlives the document that drew it.
  The table of canvas surfaces was keyed by the node's address and cleared
  only at renderer exit, so after a navigation a new page whose `<canvas>`
  landed at a recycled address could receive the previous page's drawing
  context and pixels, and a resize could re-initialise that context through
  a frame's already freed JavaScript context. The table is now dropped on
  every navigation, an entry goes away with its node, and state is
  re-initialised through the main realm's context.
* Security: a synchronous `XMLHttpRequest` now pauses the page's other
  tasks while it blocks, as the platform requires. It used to pump the main
  loop with timers, message tasks and other requests' callbacks still
  running, so a sync request issued from another request's
  `readystatechange` handler could complete that request underneath its own
  streaming callback and free the state it was still using. Only the
  blocking request itself is delivered during the pump, and a request's
  completion is deferred while one of its chunk handlers is on the stack.
* Security: a streaming `XMLHttpRequest` checks CORS against the URL that
  is actually answering, not the one script asked for. A same-origin
  endpoint that redirected to a cross-origin resource without CORS headers
  let the page read that resource's status, headers and body at readyState
  2 and 3, before the final delivery check refused it. Each streamed chunk
  now carries the URL of the hop it came from; the handler validates CORS,
  connect-src and mixed content against it, exposes headers only when it is
  same-origin, and reports it as `responseURL`.
* Printing: paged PDF from a program. Until now only the command line
  (`--dump=print:FILE`) could reach the paginator; the C API, the engine
  protocol and Java all wrote one page as tall as the document, laid out for
  the screen. `ns_browser_render_pdf`, `POST /pdf` and
  `Page.pdf(PdfOptions)` return the paged document as bytes, with options
  for the sheet, margins, landscape, content scale, page ranges, print or
  screen styles, title, author and creation date, and header and footer
  texts with `{page}`, `{pages}`, `{title}`, `{url}` and `{date}`. Links
  stay clickable, headings become the document outline, the title is in the
  metadata, and the page sees `beforeprint` and `afterprint`. The Java
  browser's "Save page as PDF" uses it.
* Printing: better page breaks. A table row is kept whole, `orphans` and
  `widows` are honoured (two lines each by default), a heading stays with
  what follows it, `break-before: avoid` and `break-after: avoid` work, and
  a `break-inside: avoid` box taller than a sheet is split between its
  children instead of at an arbitrary pixel row.
* Java: a browser API, `org.nordstjernen.browser`. `Engine`,
  `BrowserContext` and `Page` replace the two earlier families
  (`RemotePage`/`RemoteBrowser` and their numbered `select(int kind, …)`
  style). A page runs in a renderer process of its own and can be used from
  any thread; every request has a deadline; results are records and enums;
  `screenshot()` returns PNG bytes and `render()` raw pixels, so the API
  needs no `java.desktop`. A context is a profile: `engine.newContext()`
  gives one whose pages share cookies with each other and nothing else, in
  a directory deleted on close, and there are persistent, in-memory and
  user-profile contexts as well. The Swing browser runs on the new API,
  `RemoteBrowser` is a deprecated shim over it, and CI now runs a page
  through the renderer process and builds the jar with Maven as well as
  Gradle. See `java/README.md` and `java/examples/PageExample.java`.
* Java browser: `window.open()` opens a window, and permission requests
  are answered. The Swing shell never told the engine it could open
  popups, so a page that called `window.open()` was navigated away
  instead, and a sign-in or payment flow that expects its opener to stay
  put lost it. The shell now opens a window with a renderer of its own for
  each popup, gives it a working `window.opener`, carries `postMessage`,
  opener calls and message ports between the two, closes it on
  `window.close()` and tells the opener when the user closes it. It also
  reads the `X-Capability` side channel and answers each request, where it
  used to understand only the deprecated camera header, leaving any other
  request suspended for good. `RemoteBrowser` gains `setPopupsSupported`,
  `setOpener`, `popupPoll`, `popupDeliver`, `capabilityRequests` and
  `resolveCapability`.
* Build: `-Dlibav=disabled`, `-Dpoppler=disabled` and `-Denchant=disabled`
  leave FFmpeg, PDF viewing and spell-checking out, for a renderer that
  only has to lay out and paint pages (a server, an embedding runtime).
  FFmpeg stays required on Linux and Windows by default. Together with the
  existing `gtk`, `audio`, `gstreamer`, `avif`, `jxl`, `webgpu` and
  `glslang` switches the Windows renderer shrinks from 23.6 MB with 122
  DLLs to 12.7 MB with 43. The engine now links `ws2_32` itself on Windows
  instead of relying on FFmpeg to pull it in.
* Java: the jars carry `License.md`, `COPYING` and
  `THIRD-PARTY-LICENSES.md` under `META-INF/` (the Gradle, Maven and nightly
  builds all left them out), the Maven sources jar no longer contains the
  native libraries, and `java/README.md` says where releases are actually
  published: GitHub Packages, at the release version, not Maven Central at
  1.0.29.
* Downloads: saving a `blob:` or `data:` link no longer writes an empty
  file. The renderer streams a download into its staging file chunk by
  chunk, but a response that is not fetched over the network arrives whole,
  with no chunks, and the body was dropped. This affected every shell.
* Java browser: downloads go through the renderer. The Swing shell used to
  fetch the URL again itself with `java.net.http`, so the request carried
  none of the page's cookies (a download behind a login saved the login
  page), announced itself as `User-Agent: Nordstjernen`, and could not
  resolve a `blob:` URL at all. It now uses `/download-start` and
  `/download-poll` like the GTK shell, shows progress in the status bar,
  checks that the reported file lies in the renderer's staging directory
  before moving it, and marks the saved file with its origin (the mark of
  the web on Windows). `RemoteBrowser` exposes `downloadStart`,
  `downloadPoll` and `downloadCancel`, and `Downloads.moveIntoPlace` does
  the checked move. On Windows the audio helper also accepts streams the
  renderer staged under GLib's real cache directory (`INetCache`), which
  the Java shell looked for in the wrong place.
* Java: `RemotePage.renderFullPage()` returns the whole page. It rendered
  through the renderer's framebuffer, which `RemotePage` sizes at 2560 by
  4096 pixels, so a longer page came back silently cut at 4096. The
  renderer has a new `/screenshot` request (`ns_browser_render_png` in the C
  API) that paints the document, or a region of it, in one pass and answers
  with PNG bytes; `RemotePage` and `RemoteBrowser` expose it as
  `screenshotPng`. A `position: fixed` element appears once in the result.
* Java (in-process `Page`): text with emoji survives, and three other
  defects are gone. Strings crossed the JNI bridge as modified UTF-8, which
  has no four-byte sequences, so a title, page text, link or file path
  holding an emoji or any other character outside the Basic Multilingual
  Plane was corrupted in both directions; they now cross as UTF-16.
  `render()` painted into a native buffer, copied that into a second one,
  into a `byte[]` and then pixel by pixel into the image; the engine now
  paints into one direct buffer that is copied once. The bundled native
  libraries were unpacked into a new temp directory on every start and never
  removed on Windows; they are unpacked once into a per-user cache
  directory (`nordstjernen.cache.dir`). `java/scripts/build-native.sh`
  builds the bridge under MSYS2, so the in-process API works on Windows.
* Printing: a page break no longer cuts a line of text in half. The
  paginator guessed where the lines of a paragraph were by stepping its CSS
  `line-height` down from the top of the text, which drifts as soon as one
  line is taller than the rest: a larger word, an inline image, a
  superscript. It now takes the line boxes the painter uses, so the cut
  falls between two lines.
* Printing: `--dump=print:FILE` lays the page out at the sheet's content
  width again. The headless driver started with a viewport of 1000 pixels,
  which the print path took for an explicit `--viewport`, so a page was
  laid out 1000 wide and clipped to the 698 pixels of an A4 sheet: the right
  third of every line was missing unless `--viewport=698` was passed.
  `--help` now lists `print:FILE`.
* Printing: a forced page break is honoured in a document shorter than one
  page. `break-before: page` and `page-break-before: always` were only
  looked at while more than a sheet of content remained, so a two-part
  letter or an invoice with its terms on a second page printed as one
  sheet. A forced break with nothing before it on the sheet (a first
  heading) or nothing after it (`break-after` on the last element) no
  longer produces a blank page.
* Java: the renderer-process client can no longer hang or be fed a planted
  binary. Every request has a deadline (two minutes by default,
  `nordstjernen.timeout.ms` or `RemoteBrowser.setTimeout`); a renderer that
  does not answer is stopped and the call fails with
  `RendererTimeoutException`, and a crashed one fails the next call at once
  with its exit code and, for the two common causes (no Landlock, a missing
  DLL), what to do about it. The client now sends the `/hello` handshake and
  refuses a renderer of another protocol version, bounds the header lines
  and the `Content-Length` it accepts, reports a non-200 reply instead of
  ignoring it, and closes within a few seconds whatever state the renderer
  is in. The renderer is looked up beside the jar, in the checkout's
  `builddir/src/` and on `PATH`, never in the working directory.
* pip/npm installers: a missing glslang or GStreamer no longer stops the
  build. The installer warned that it was building without WebGL, then
  ran `meson setup` without `-Dglslang=disabled`, which fails because
  glslang is required unless disabled (GStreamer likewise on Linux). It
  now passes `-Dglslang=disabled` / `-Dgstreamer=disabled` for the
  features it reports as left out. The pypi workflow takes a post-release
  number, so the fix ships for 1.0.44 as `nordstjernen-browser
  1.0.44.post1`, which still builds the 1.0.44 browser.
* Media: closing a tab stops its sound at once. The audio helper of a tab
  playing video or audio was shut down only when the last reference to
  the tab went away, so a YouTube video kept playing after its tab was
  closed.
* pip: `pip install nordstjernen-browser` installs the browser. The package
  carries a small launcher; the first `nordstjernen` run (or
  `nordstjernen-install`) builds the release from its checksum-verified
  source against the system libraries, or on Apple silicon copies the
  notarised release, into the user data directory. Publishing a release
  uploads the package to PyPI through Trusted Publishing. See
  `docs/pip.md`.

1.0.44:
======
* Web Authentication: passkeys and security keys work.
  `navigator.credentials.create()` / `get()`, `PublicKeyCredential` (with
  `isUserVerifyingPlatformAuthenticatorAvailable()`,
  `getClientCapabilities()`, `toJSON()` and the `parse*OptionsFromJSON()`
  helpers) and the attestation / assertion response objects are
  implemented, including `getPublicKey()`. The request travels from the
  sandboxed renderer to the shell, which checks the origin against the tab,
  validates the RP ID against the Public Suffix List and builds
  `clientDataJSON` itself before handing the ceremony to the platform. On
  Windows that is `webauthn.dll`: Windows Hello, USB/NFC/BLE security keys
  and phones. Linux, BSD and macOS expose the API and reject requests until
  their backends land. GitHub's sign-in page now offers "Continue with
  Google", "Continue with Apple" and "Sign in with a passkey", which it hid
  from browsers without the API. See `docs/webauthn.md`.
* Release: packages cannot carry browser profile data. Every pack script
  runs `scripts/check-no-profile-data.sh` on its staging tree before
  archiving, and the release workflow runs it again on the finished
  `.zip`, `.deb` and `.rpm` files: a cookie store, history, session or
  site-storage database, the remote-control token file or any SQLite file
  fails the build. The 1.0.41–1.0.43 packages were checked and contain
  none.
* macOS: the browser installs with Homebrew, `brew install --cask
  nordstjernen-web/tap/nordstjernen`. Publishing a release points the cask
  in the nordstjernen-web/homebrew-tap repository at that release's
  notarised `.dmg` (the `homebrew` workflow, which needs the
  `HOMEBREW_TAP_TOKEN` secret).
* Media: live MSE streams sit on the player's timeline. `SourceBuffer`
  `timestampOffset` is applied: each media segment's `tfdt` is shifted by
  the offset in its track's timescale before the segment is buffered; it
  was ignored, so a live HLS stream transmuxed with a negative offset was
  buffered hundreds of seconds away from where the player looked for it.
  `seekable` follows the MSE rules for an infinite duration: the live
  seekable range set by `setLiveSeekableRange()` joined with what is
  buffered, else 0 to the buffered end, else empty — it reported
  `[0, Infinity]`, and a player seeking to its end threw "currentTime
  must be finite". x.com's live broadcasts now show the live player
  instead of "Infinity:NaN:NaN".
* DOM: `slotchange` fires. When the nodes assigned to a `<slot>` change —
  children inserted into or removed from a shadow host, a `slot` attribute
  changed, a slot inserted, removed or renamed — the slot receives a
  bubbling `slotchange` event in a microtask, as in Chrome. Components that
  track their slotted content through it never saw any: Reddit's consent
  card hid its "Godta alle" / "Avvis valgfrie" buttons as an empty footer.
* JavaScript: installing a document defines its own properties instead of
  assigning them. When a document was installed again in the same realm,
  `Node.prototype`'s getter-only `nodeType`, `nodeName` and `baseURI`
  made the assignments throw, and the pending exception surfaced as the
  error of the next script to run — x.com's client entry module failed
  with "Cannot set property nodeType which has only a getter".
* Painting: the rounded clip of a replaced element (`<img>`, `<video>`,
  `<canvas>`) with `border-radius` sits on its content box, with the radii
  inset by border and padding. It was drawn at the margin-box origin, so an
  image with a left margin lost everything past its width measured from
  the margin edge — Facebook's landing collage was cut off on the right.
* Fonts: weight synthesis follows Blink. A face lighter than 600 is
  emboldened whenever weight 600 or more is asked for (fontconfig waited
  for 700), and the emboldened glyphs keep the regular face's advances, so
  synthesised bold text wraps where it does in Chrome. Facebook's
  "Utforsk tingene du elsker" heading (a 500 face at weight 600) was drawn
  regular, then broke mid-word once emboldened.
* Security: a sandboxed renderer can no longer signal other processes.
  The seccomp filter allows `kill` and `tgkill` only against the
  renderer's own PID and drops `tkill` and `pidfd_send_signal`; on Landlock
  ABI 6 kernels the ruleset also scopes signals to the sandbox domain, and
  renderers' rulesets scope abstract UNIX sockets too. A compromised tab
  could previously `kill(-1, SIGKILL)` every process of the user.
* Security: WebGL shaders are validated before they reach the GPU driver.
  `shaderSource()` checks the WebGL source rules (character set, identifier
  length, reserved `webgl_` names, nesting, allowed directives, `#version`
  and `#extension`) and then parses and links the shader with the Khronos
  glslang front end as GLSL ES 1.00 or 3.00, with the ES 1.00 Appendix A
  limits; a rejected shader is replaced by a `#error` line, fails to
  compile and reports the validator's message in `getShaderInfoLog()`.
  glslang is now a required desktop build dependency (`glslang-dev`,
  `glslang-devel` or `glslang`; `-Dglslang=disabled` drops WebGL). The GL
  context is created with robust buffer access
  (`EGL_EXT_create_context_robustness`, `WGL_ARB_create_context_robustness`)
  or not at all. `getShaderSource()` now returns the page's own source.
* Security: WebGPU enables only the Vulkan, Metal and D3D12 backends of
  wgpu-native, whose shader translation injects bounds checks; the GL
  backend, which does not, is no longer used, so the software fallback is
  lavapipe rather than llvmpipe. The WGSL source passed to
  `createShaderModule()` is capped at 4 MiB. `NS_WEBGPU_VALIDATION=1` turns
  on wgpu's backend validation layers for development.
* Security: the shell↔renderer IPC parser reads every numeric `X-*` header
  through a range-checked parser clamped to ±2³⁰ instead of `atol`, the
  JSON number helper reports an out-of-range value as absent, and the
  shell validates a tiled render reply's width, height and stride against
  the viewport and the shared framebuffer exactly as it already did for
  linear frames.
* Security: a page can run at most 64 workers at once (dedicated, shared
  and service workers together). Each worker is an OS thread with its own
  JavaScript runtime, and a loop creating workers could previously spawn
  threads until the kernel refused and peg every core. Beyond the limit a
  `Worker` or `SharedWorker` fires `error` and `register()` rejects with
  `QuotaExceededError`, each with a console line naming the limit;
  terminating a worker frees a slot.
* Security: the response-side CORS check and the canvas origin-clean check
  no longer treat every `blob:` URL as readable; a blob URL is readable
  only by documents of the origin that created it, the same rule the fetch
  layer already applied.
* Security: `EventSource` follows redirects in the engine instead of inside
  libcurl. Each hop is checked like the engine's own redirect loop — at most
  10 redirects, no https→http downgrade, `connect-src` and the safe-browsing
  list re-checked per hop, and the partition's cookies re-evaluated for the
  new URL — where libcurl used to follow up to 20 hops on its own.
* Fullscreen is a site capability. The site settings popover gains a
  Fullscreen row; a blocked site's `requestFullscreen()` rejects with a
  `TypeError` and `fullscreenerror`, and with Ask the promise waits until
  the prompt bar is answered. Allow stays the default and a user gesture is
  still required.
* Pointer lock is a site capability. The site settings popover gains a
  Pointer lock row; a blocked site's `requestPointerLock()` fails with
  `pointerlockerror`, and with Ask the request waits in the page until the
  prompt bar is answered. Allow stays the default and a user gesture is
  still required.
* Pop-up windows are a site capability. The site settings popover gains a
  Pop-up windows row; a blocked site's `window.open()` returns null (the
  page is told in the console) and with Ask the window waits behind the
  prompt bar. Allow stays the default: popups still require a user
  gesture as before.
* Downloads are a site capability. The site settings popover gains a
  Downloads row (Ask / Allow / Block) next to Camera and WebGL; a blocked
  site's download offers are dropped, and with Ask the offer is held while
  the prompt bar asks, then started or dropped. Allow stays the default, so
  nothing changes for sites the user has not restricted.
* Documentation: the software architecture diagram is redrawn as a layered
  figure (supervisor, shell, the shell/renderer boundary with the profile
  and media helpers beside it, the renderer's subsystems, then every
  significant in-tree and system library as its own box) by a Pillow-only
  generator, `scripts/arch-diagram/build_diagram.py`, which reads module
  line counts and the version from the tree. `docs/Software-Architecture.md`
  describes the capability model and the versioned engine protocol.
* Architecture: site permissions are now capabilities from one vocabulary
  shared by the window process and the renderer (`src/capability.h`): a
  name, a label, a prompt, a default state and whether a change needs a
  reload. The renderer reports a page's request through a generic
  `X-Capability` event instead of a camera-specific one, the window process
  answers through the same ledger channel for every kind, the site
  settings and the prompt bar are generated from the vocabulary, and the
  ledger falls back to each kind's default (WebGL shows as allowed rather
  than "ask"). `/capability` answers a single request; `/camera`, `/webgl`
  and `X-Camera` remain as deprecated aliases for older shells.
* Architecture: the shell and the renderer now agree on a versioned engine
  protocol. The first request to a new renderer is `/hello`, which reports
  the protocol version, engine name and build version, and a renderer that
  does not answer or speaks another version is refused at spawn with a
  clear message. The contract is documented endpoint by endpoint in
  `docs/engine-protocol.md`, and `docs/Direction.md` states who the browser
  is for and the architectural commitments (pluggable engine, revocable
  capabilities, sessions as persistent data, isolation first).
* DOM: read-only attributes such as `nodeType`, `tagName`, `form`,
  `naturalWidth` or `validity` no longer carry a setter that silently
  swallows assignments. As in other browsers, assigning to them is ignored
  in sloppy-mode scripts and throws a `TypeError` in strict mode, and
  `Object.getOwnPropertyDescriptor(...).set` is `undefined`. About 120
  idlharness subtests.
* DOM: interface members now have the property attributes Web IDL
  requires. Attributes, operations and constants on every interface
  prototype and interface object are enumerable, constants are read-only,
  and the interface objects themselves (`Event`, `Node`, ...) are no longer
  enumerable properties of `window`. This adds about 330 passing subtests
  across the `dom` and `html/dom` idlharness files.
* DOM: `XMLSerializer.serializeToString()` now follows the XML
  serialization algorithm of the DOM Parsing specification instead of
  returning `outerHTML`: empty elements outside the HTML namespace
  self-close (`<child/>`), namespace declarations are resolved per
  element with inherited prefixes reused and `ns1`, `ns2`, ... generated
  for undeclared ones, redundant and inconsistent `xmlns` attributes are
  dropped, HTML elements carry `xmlns="http://www.w3.org/1999/xhtml"`,
  CDATA sections, processing instructions and doctypes serialize, and
  attribute values escape tab, newline and carriage return. WPT
  `domparsing/XMLSerializer-serializeToString.html` goes from 3 to 31 of
  33 subtests and the parse/serialize round trip passes.
* HSTS (security): a `Strict-Transport-Security` header is now remembered
  only from a top-level navigation or a same-site subresource. A
  third-party resource could set it for its own hosts before, and a
  tracker that spreads such entries over a set of subdomains can read them
  back later as a cross-site identifier, the HSTS supercookie.
* Settings (security): changing the `gsk_renderer` key from the Settings
  page now asks for confirmation like the other security-relevant keys.
  It was on the list of keys a renderer may change silently, so a
  compromised renderer could pick which GPU code path the window process
  runs on its next start.
* TLS (security): connections now require TLS 1.2 or newer. libcurl's
  default floor is TLS 1.0, which Chrome, Firefox and Safari dropped in
  2020; no current site needs it and the older versions are vulnerable to
  downgrade attacks.
* Audio (security): the window process no longer lets a renderer showing a
  `file:` page hand the audio helper an arbitrary `file://` path. Every
  audio source is staged into the media cache directory first, so the
  exemption only widened what a compromised renderer could make the
  unsandboxed helper open.
* Mixed content (security): an `http:` image, video, audio, font or
  stylesheet referenced from an `https:` page is now requested over
  `https:` instead of being loaded in the clear, as Chrome and Firefox do;
  scripts, frames, `fetch()` and sockets stay blocked. The
  `upgrade-insecure-requests` CSP directive is now honoured: with it, every
  `http:` subresource, `fetch()`, `XMLHttpRequest`, worker, EventSource and
  WebSocket request of the document is rewritten to `https:`/`wss:` before
  it is made, and so is a navigation back to the document's own host.
* Network (security): a page served from the public internet can no longer
  make requests to private-network or loopback addresses, and a page on a
  private network can no longer reach loopback, following the Private
  Network Access draft. The check runs on the address each connection is
  actually made to, so a host that changes its DNS answer after the page
  loaded (DNS rebinding) is caught too. Top-level navigations, pages opened
  from local files and requests that go through a proxy are exempt;
  subresources, `fetch()`, `XMLHttpRequest`, WebSocket and EventSource
  connections are covered.
* Local files (security): a page opened from a `file:` URL may now load
  scripts, stylesheets, images, media, frames and workers only from its own
  directory and the directories below it. Any readable file on the
  computer could be embedded before, so a downloaded HTML file could show
  or execute files from elsewhere in the home directory. Following a link
  or typing a path still opens any local file.
* Service workers (security): `navigator.serviceWorker.register()` now
  resolves the script URL and scope against the calling document's own
  URL and rejects a script whose origin differs from that document, as the
  specification requires. It resolved and policy-checked against the
  renderer's current URL instead, which an embedded frame could not rely
  on being its own.
* Android: the app is now labelled Nordstjernen Browser on the home screen
  and in its title bar, matching its Google Play listing, instead of Sol
  Explorer.
* Packages: releases ship a `.deb` for the current Ubuntu (26.04) only; the
  Ubuntu 24.04 package is no longer built. Debian 13 and Fedora 45 packages
  and the portable Linux `.zip` are unchanged.
* WebGPU (security): a `GPUBuffer` or `GPUCommandEncoder` now holds its own
  reference to its device. Both kept the raw device handle without one, so
  after a page dropped its last reference to the `GPUDevice` and the device
  was collected, `mapAsync()` or `finish()` used a released handle.
* Sandbox (security): the window process's cache cleanup no longer follows
  symbolic links. A renderer, which may write to the cache directory, could
  replace `~/.cache/nordstjernen/frames` (or a subdirectory) with a link
  to another directory, and the next cleanup deleted the files there. On
  Linux, macOS and the BSDs the cleanup now opens every directory with
  `O_NOFOLLOW` relative to its parent and removes entries with `unlinkat`.
* Images (security): a page's `<base href>` no longer decides the request
  context of its images. The base URL resolved each `src` and was also
  passed as the top-level URL, so `<base href="https://bank.example/">`
  made a page's image requests look first-party to bank.example (its
  cookie partition, SameSite, `Sec-Fetch-Site`, Referer and CSP), and
  `<base href="file:///">` made local files loadable as images. The
  document's own URL is now the request context; `<base>` only resolves.
* Cookies (security): `fetch()` and `XMLHttpRequest` in a cross-site iframe
  are partitioned by the tab's top-level site. They were partitioned by the
  frame's own site, so a third-party frame's requests used its first-party
  cookie jar and HTTP cache, getting past the default third-party cookie
  block and SameSite. `Origin`, `Sec-Fetch-Site`, the Referer and CSP stay
  relative to the frame, as the Fetch standard asks.
* CSP (security): following a `javascript:` link now honours the page's
  Content Security Policy and iframe sandbox. The code ran even under
  `script-src 'self'` and in frames sandboxed without `allow-scripts`; it
  now needs `'unsafe-inline'` (with no nonce, hash or `'strict-dynamic'`),
  runs in the realm of the link's own frame, and the scheme is matched the
  way the URL parser does (any case, after leading spaces).
* Sandbox (security): forms in a sandboxed iframe can no longer navigate the
  tab without permission. Clicking a submit button skipped the
  `allow-forms` check that `form.submit()` made, and neither path checked
  `allow-top-navigation` (or `-by-user-activation`) and `allow-popups`, so
  a frame sandboxed with `allow-forms` could still replace the page with a
  `target=_top` or `target=_blank` form.
* Microphone and camera (security): live microphone samples and camera
  frames now reach only documents of the origin that was granted access.
  An analyser node returned microphone data whenever a page-writable
  property said it was fed by a microphone, so a cross-origin iframe in a
  tab where the top page had been granted the microphone could read it;
  any document could also close the devices, and nothing released them
  when the page went away. Releases now need the granting origin, and the
  devices are closed when the page's script context is torn down.
* WebGL (security): a draw after a failed `linkProgram` is range-checked
  again. A failed re-link made the vertex-attribute check see no active
  attributes, while the previously linked program kept rendering, so its
  draws read past the end of their vertex buffers unchecked.
* Painting (security): a `border-image` whose source is a gradient no longer
  allocates a surface the size of its whole outset area on every paint.
  `border-image-outset: 16000` on a 1px element made each painted tile
  allocate and fill about 4 GB (the headless renderer peaked at 3.9 GB and
  took 20 s; it now uses 70 MB and 1.6 s). The gradient is rasterised at
  most 2048 pixels on a side and scaled; areas beyond 4 million pixels are
  not painted.
* WebCrypto (security): `deriveBits` and `deriveKey` check the key's usages
  and algorithm like every other `crypto.subtle` operation. A
  non-extractable ECDH key limited to `deriveKey` handed its raw shared
  secret to `deriveBits`, and a PBKDF2 key imported with no usages could
  derive. ECDH and X25519 now require the `public` parameter to be a public
  key of the same algorithm and curve, and `generateKey` makes AES keys of
  128, 192 or 256 bits only.
* Layout: an empty `display: table` box stops margin collapsing, as in
  Chrome. The clearfix `::before { content: ''; display: table }` is not
  self-collapsing, so a child's top margin stays inside its parent instead
  of collapsing through the parent's top edge; the same holds for an empty
  block that contains such a box. An empty block whose margins collapse
  through sits at its parent's top edge when a later sibling's margin
  collapses through the parent, instead of that margin above it. ESPN's
  main pane sat 10 px too low and BBC's front page 16 px too high.
* CSS: the `lh` unit works in `transform` and `translate`. A translation
  in `lh` resolves against the element's line height when its style is
  computed, as `em` does against its font size; it was dropped, so
  `transform: translateY(-2lh)` did not move the box at all. openai.com's
  prompt placeholder sat 36 px below where Chrome draws it.
* Layout: an inline-block, inline-flex or inline-grid box counts with its
  max-content width when the max-content width of the line around it is
  measured. It was laid out at the containing block's width first and kept
  that width, so a `width: max-content` box whose containing block was
  narrow wrapped text that Chrome keeps on one line. GitHub's navigation
  menus came out 90 px narrower, with their links wrapped.
* Layout: the min-content width of a `box-sizing: border-box` box with a
  fixed width honours its `min-width` and `max-width` as border-box sizes
  too. Its padding and border were added on top of them, so a flex item
  holding a 280 px card with 64 px of padding could not shrink below
  344 px. DuckDuckGo's review carousel spread out 64 px per card.
* Layout: `text-indent` counts in the min-content and max-content width
  of a block's first line, as in Chrome. A shrink-to-fit box sized itself
  to its text alone, then indented the first line inside that width and
  wrapped the last word: eBay's footer country picker, which indents its
  label past a flag icon, broke "United States" over two lines and
  narrowed its column by 51 px.
* Performance: the renderer loads SDL only when a page first captures the
  microphone. It linked SDL at start-up for that one feature, and Homebrew
  and newer Linux distributions ship SDL2 as sdl2-compat, whose start-up
  code loads all of SDL3: every tab paid for 73 extra mapped images, about
  44 M instructions and 4 MB of memory. The audio helper still links SDL
  as before. When WebGL and WebGPU are both off on Linux, SDL is loaded
  before the sandbox forbids executable mappings.

1.0.43:
======
* Windows: the sandboxed renderer no longer contains the code that drops
  Administrator rights by relaunching with the desktop shell's token. It
  moved from `src/security.c` to `src/security_root.c`, which only the
  window process links; the renderer never ran it, but carrying
  OpenProcessToken/DuplicateTokenEx/CreateProcessWithTokenW next to a
  hidden child spawn with redirected stdio got
  `nordstjernen-renderer.exe` in the 1.0.42 MSIX flagged as malware by
  the Microsoft Store scan.
* Pointer lock: `element.requestPointerLock()` now takes over the mouse
  pointer for real. It used to only record the element. The renderer
  grants the lock only with a user gesture (otherwise
  `pointerlockerror`), reports it to the window, and while it is held
  mouse events go to the locked element with `movementX`/`movementY`
  taken from the window's relative motion. The window hides the pointer
  and shows "This page has taken over the mouse pointer. Press Esc to get
  it back." for a few seconds; on Windows it also confines the pointer to
  the page and re-centres it, so movement never runs into the edge.
  Escape (which still reaches the page), leaving the page or the window
  losing focus releases the lock. Right-click while locked goes to the
  page instead of opening the context menu.
* Keyboard: Escape reaches the page. The window registered Escape as an
  application shortcut, which GTK fires before the focused widget sees
  the key, so a page never received it (the LibreQuake menu on
  qwasm.m-h.org.uk could not be opened). The address bar now handles its
  own Escape (restore the URL and focus the page), the find bar already
  closes itself, and every other Escape goes to the page.
* Network: TLS now sends key shares for both X25519MLKEM768 and X25519 in
  the first ClientHello, as Chrome and stock OpenSSL do. The group list
  offered only the post-quantum share, so a server without ML-KEM had to
  answer with a HelloRetryRequest, and some servers mishandle that retry
  (qwasm.m-h.org.uk answered "illegal parameter", shown as "Secure
  connection failed"). Servers that support ML-KEM still negotiate
  X25519MLKEM768.

1.0.42:
======
* Video on Windows: reading H.264 frames back from the GPU no longer
  stalls the renderer. Media Foundation decodes through DXVA, and each
  frame was locked for reading as soon as the decoder returned it, so the
  renderer's main thread waited for the GPU on every frame: about 8 ms a
  frame even at 360p, a quarter of every second of playback. Each frame is
  now copied into a staging texture of the decoder's own and read three
  frames later, when the GPU has long finished it; the decoder gets its
  surface back at once. On YouTube the readback fell from ~250 ms to ~3 ms
  per second of video and the whole decode from ~300 ms to ~20 ms.
* Video: a playing `<video>` no longer sends its queued frames to the
  window again after every relayout. The renderer re-sent up to 40 decoded
  frames (3.5 MB each at 720p) on each new tile generation, 2-8 times the
  frames it decoded, and the window turned each copy into a new texture; on
  YouTube that was 200-330 MB/s of copying on both main threads. The
  window now lists the frame serials it holds in its tile request, and the
  renderer sends pixels only for frames missing from that list.
* Permissions: the shell now honours a camera request only when the
  origin the renderer reports is the tab's own origin, and refuses others
  for that tab without prompting or storing anything, so a misbehaving
  renderer cannot get a lasting grant recorded for another site. A
  renderer also receives only the decisions for the site it is loading,
  instead of the whole permission list, so a cross-origin iframe no
  longer inherits a site's camera grant.
* Architecture: the GTK shell no longer links the browser engine. It links
  a small `libns-platform` library (settings, i18n, debug log, sandbox,
  history, bookmarks, the profile databases, address-bar helpers), and the
  linker now enforces the boundary: `nordstjernen.exe` shrinks from
  23.9 MB to 0.6 MB on Windows. The shell computes page origins and hosts
  itself, the page-security enum, print geometry and the address-bar
  helpers moved into shared headers, and "hard reload" now clears the HTTP
  cache through the renderer (it used to call into an engine cache the
  shell never opened, so it cleared nothing). Builds against GTK older
  than 4.22 still link the engine for the shell's SVG icon fallback.
* Build: CMake is no longer installed or required for the desktop
  builds. Nothing has used it since the llama.cpp integration was removed;
  it is dropped from the Linux, macOS, Windows and Java CI jobs, the nightly
  distro and Java-native containers, the Fedora SRPM's `BuildRequires` and
  the macOS and Linux build docs. Android still uses it for the JNI bridge.
* Build: the options file is renamed from `meson_options.txt` to
  `meson.options`, the name current Meson uses. The declared Meson floor
  rises from 1.0 to 1.3, which the project already needed for its `c_std`
  fallback list; `debian/control` and the RPM specs follow. Ubuntu 24.04,
  the oldest supported build host, ships Meson 1.3.2.
* Windows: the minimal LGPL FFmpeg built for the Windows packages
  (`scripts/build-ffmpeg-lgpl.sh`) moves from 8.1.3 to 9.0.2
  (libavcodec 63). VP9 video and Opus and Vorbis audio play through it
  unchanged.
* Architecture: `--single-process` no longer runs the engine inside the
  browser shell. The mode was already limited to one tab; that tab now
  gets an ordinary sandboxed renderer process, so the renderer sandbox,
  crash containment and the normal 60 s hang timeout apply in this mode
  too, and the GTK shell never runs page content. Printing in this mode
  now rasterises sheets like the default mode does.
* Android: the Android Gradle Plugin moves from 9.4.1 to 9.5.0.
* Images: the vendored Wuffs moves from 0.4.0-alpha.10 to alpha.12, which
  fixes an out-of-bounds read in its number parsing, parses PNG cICP
  chunks and corrects some pixel-format conversions. The local change
  accepting 16-bit JPEG quantization tables, which upstream still rejects,
  is carried over.
* Architecture: the headless modes (`--headless`, `--dump`, `--eval`,
  `--inspect`, `--wpt`, `--act`) now run inside `nordstjernen-renderer`.
  The browser shell hands the unchanged command line to the renderer
  executable and returns its exit code, so the GTK shell no longer runs
  the engine for them. This is the first step towards a shell that does
  not link the engine at all.
* QuickJS: the fork reports quickjs-ng 0.18.0 and takes three upstream
  memory-safety fixes (`Array.prototype.find` value ownership, RegExp
  bytecode lifetime on recompile, BJSON RegExp references). The original
  engine behind `-Dquickjs=quickjs` moves to master `712e8c0`, which carries
  the comparator fix the local sort patch added, so that patch and two
  adapter shims are gone. CI's NetBSD VM action moves to v1.5.3.
* Sessions: tabs are now persistent data instead of window state. Every
  tab's back/forward list (with each entry's title and scroll position)
  and its `sessionStorage` is written to `session.db` in the config
  directory as it changes, so a plain launch reopens the tabs left by the
  last browser that exited (cleanly or not), and a crash restart restores
  exactly the crashed window's tabs. Back and forward now return to the
  position you had scrolled to, reload keeps the scroll position, and a
  restarted renderer comes back with the page's scroll position and its
  `sessionStorage`. Launching with a URL opens only that URL; private
  windows store nothing. This replaces the URL-only recovery file the
  watchdog used to keep.
* JavaScript: a bytecode cache hit hands out a reference to the cached
  entry instead of duplicating it, so loading YouTube's application script
  from the cache no longer allocates and copies a transient 32 MB buffer.
* Permissions: camera/microphone and WebGL decisions are now kept by the
  browser shell in one permission ledger shared by every tab
  (`permissions.ini` in the config directory) instead of in each
  renderer's memory, so they apply to all tabs and survive renderer and
  browser restarts. Clicking the lock icon in the address bar opens
  **Site permissions**, where each can be set to Ask, Allow or Block;
  changes take effect immediately in every open tab: blocking the camera
  ends live camera tracks, and blocking or unblocking WebGL reloads the
  site's pages. "Not now" on the camera prompt denies for that tab only.
  The sandboxed renderer no longer edits the global settings file when a
  site is granted the camera or WebGL. Renderers receive decisions over
  one generic `/permission` request.
* Restyle performance: a `:has()` rule whose subject has no class, id or
  type to key on (YouTube has one) made every relevant DOM mutation
  restyle the whole document. Since such a rule's argument uses only
  descendant and child combinators, only the mutated node and its
  ancestors can change their match, so just those are restyled now. On a
  YouTube watch page this removes about a hundred full restyles of ~6,000
  elements (20-75 ms each) per navigation.
* JavaScript: the in-memory bytecode cache budget is sized from physical
  RAM (1/64, clamped to 32-512 MB; 256 MB on a 16 GB machine) instead of a
  fixed 16 MB, and one script may use up to half of it instead of 4 MB.
  QuickJS bytecode is about 3.3x its source, so YouTube's 2.7 MB player
  script (9.6 MB of bytecode) and 9.7 MB application script (31.8 MB) were
  both refused; they are now cached per renderer, cutting their evaluation
  on a repeat load from 227 ms to 40 ms and from 949 ms to 440 ms.
* Media: when the operating system's AAC decoder is available (Media
  Foundation on Windows, AudioToolbox, MediaCodec, GStreamer),
  `MediaSource.isTypeSupported()` no longer claims Opus or Vorbis, so
  sites that offer several audio encodings (YouTube) choose AAC and its
  audio is decoded by the OS instead of in software by FFmpeg. With the
  earlier H.264 change, YouTube on Windows now plays video and audio
  through Media Foundation. `canPlayType()` and progressive Ogg/Opus/WebM
  files are unchanged; `NS_MEDIA_SOFTWARE_CODECS=1` restores the old
  answer.
* Hit testing: the descendants of a positioned `z-index: auto` box now
  compete in the enclosing stacking context, as they are painted, instead
  of being resolved inside that box. A `z-index: 1` flex item (Google's
  sign-in email field) sitting under a later `position: absolute` outline
  overlay now receives the click, so the field takes focus and typing
  works.
* Security: an iframe sandboxed without `allow-same-origin` could list
  the cookies of its URL's origin through `cookieStore.get()`/`getAll()`
  (the internal `__nsCookieList()` hook had no sandbox check; only the
  `document.cookie` getter was denied). The hook now answers `[]` for
  such a frame, and `document.cookie` throws `SecurityError` on read
  and write there, as the HTML standard requires, instead of returning
  an empty string and dropping the write.
* Security: WebSocket and EventSource connections now take their cookie
  partition, the first-party policy decision and the SameSite context
  from the top-level page, as fetches do. They used the opening
  document's own origin, so a cross-site iframe that the first-party
  policy kept cookieless over HTTP could open a socket to its own site
  and send its first-party cookies, `SameSite=Strict` ones included,
  and under the `always` policy could link the partitioned and the
  unpartitioned jars.
* Security: the cookie store's secure-context test matched any hostname
  beginning with `127.`, so `http://127.bank.example/` received the
  `Secure` cookies of `bank.example` in cleartext and could set
  `Secure` and `__Secure-` cookies over plain HTTP. Only a parsed
  loopback address (`127.0.0.0/8`, `::1`), `localhost` and
  `*.localhost` count as secure contexts now.
* Security: SameSite is now enforced on a navigation that reaches a
  cross-site target through a redirect. The redirect loop used to clear
  the top-level URL for later hops while a same-origin navigation carried
  no initiator, so the hop after a redirect was treated like a typed URL
  and sent `SameSite=Strict` cookies to any site an attacker's own open
  redirect pointed at. The loop now carries the navigation's initiator
  origin into every hop, marks the chain cross-site once any hop leaves
  the initiator's site (RFC 6265bis redirect-chain rule, as Chromium
  does), and a navigation's cookie partition is its own destination
  rather than the referrer's. `Sec-Fetch-Site` reports `cross-site` on
  such hops too.
* CSS Grid: a line number or span written with `calc()`
  (`grid-column: 2 / span calc(5)`) is now evaluated to its integer;
  layout read it as `span 1`, collapsing such grids into one narrow track
  per item. A grid item with a percentage height in an auto-sized row
  now resolves it against the grid area once the row is sized, and
  `align-content: normal` stretches auto rows to a definite `min-height`
  of the grid container, as the Grid spec's "stretch auto tracks" step
  requires.
* CSS Shadow Parts: `::part()` is implemented. Outer-tree rules such as
  `x-nav::part(navigation)` now style the matching `part` elements in the
  host's shadow tree, where before they were parsed and dropped. Slotted
  light-DOM children inherit from their assigned `<slot>` (the flat tree)
  instead of from the shadow host, so a shadow `ul { list-style: none }`
  reaches the `<li>` elements slotted into it.
* Block-level images, video and SVG honour `margin-left`/`margin-right:
  auto` in block flow, so `img { display: block; margin: 0 auto }` centres.
* SVG: `mask-type: alpha` masks use the mask's alpha instead of its
  luminance, and the transparent `feFlood` + normal `feBlend` prefix that
  design tools emit before an `feGaussianBlur` no longer disables the
  blur. These make workspace.google.com's product-logo strip render the
  Drive and Gemini marks.
* Cookies: a nameless cookie (`Set-Cookie: =value`) is rejected when its
  value starts with `__Secure-` or `__Host-` or contains `=`, since the
  `Cookie` header carries a nameless cookie as its bare value and script on
  a sibling host could otherwise forge a prefixed cookie (RFC 6265bis
  5.6). The internal `__nsCookieList()` hook behind `cookieStore` now
  answers only for URLs same-origin with the document, as the Cookie Store
  API requires, and is removed from the global object once the polyfill
  has captured it, so a page could no longer list another origin's
  cookies in its site or partition.
* Cookies: the per-site Netscape cookie jar files, their `.js.txt`
  siblings and the SameSite sidecars are replaced by one SQLite database
  per profile, `cookies/cookies.db`, owned by browser code
  (`src/cookies.c`). The in-memory cookie set is the source of truth and
  the database is a write-behind backing store: a `Set-Cookie` is one hash
  table update on the transfer thread instead of two fsynced file rewrites
  under a global lock, and the rows reach the disk in one transaction half
  a second later on a worker thread. libcurl no longer reads or writes any
  cookie file; the browser builds every `Cookie` header and parses every
  `Set-Cookie` itself per RFC 6265bis (public-suffix and domain checks,
  default path, the `__Secure-`/`__Host-` prefixes, `SameSite=None`
  requiring `Secure`, HttpOnly protection against script, "leave secure
  cookies alone", 4096-byte pairs, 180 cookies per domain and 3000 per
  site), so the browser behaves the same on a distribution libcurl as on
  any other and the forked libcurl's `CURLOPT_COOKIE_SITE` is no longer
  probed for. Every renderer process shares the database over WAL and
  reloads a site's cookies when `PRAGMA data_version` shows another
  process wrote, so a login in one tab is seen by the next tab at once.
  `about:settings` gained a Cookies section listing sites with their
  cookie counts and removing one site's cookies or all of them.
  `cookieStore.getAll()` now reports each cookie's real domain, path,
  expiry, `Secure` and `SameSite`, `set()`/`delete()` use the Cookie Store
  API defaults (path `/`, `SameSite=Strict`, `Secure` in a secure context)
  and fire `change` events, and nameless cookies (`Set-Cookie: =value`)
  are stored. The jar files of earlier versions are deleted on the first
  start and not migrated, so sites ask for a fresh login once. Values are
  stored in the clear, like Firefox; `docs/cookies.md` explains why no
  keychain encryption was added. The site helper no longer runs IP hosts
  through the public-suffix list, which had made `127.0.0.1` and
  `10.0.0.1` the same site `0.1` for cookie partitioning.
* Video: a `<video>` that paints above a fixed or sticky element, like
  the feed and post players on reddit.com, now plays through the
  compositor as videos lower in the page already did. Such a video used to
  be repainted into the page tiles on every frame. While the page was busy
  re-laying itself out, which reddit's player triggers many times a second
  as it moves its progress bar, playback fell to about ten frames a second.
  The renderer now punches the video's hole in the upper layer it belongs
  to, and the shell draws the frame between that layer and the one below.
  Queued frames keep playing on time while the page works: reddit videos
  show 30 frames a second on screen. Frame serials are now unique across
  decoders, so after a seek rebuilds the decoder the compositor no longer
  mistakes new frames for old ones and shows a stale picture. Frames the
  compositor showed are no longer counted as dropped in
  `getVideoPlaybackQuality()`.
* Video and styles: changing a text node no longer restyles the whole
  page when a stylesheet carries a `:has()` rule whose subject has no
  class, id or type, such as `:root:has([data-x])`. A text change cannot
  alter which elements such an argument matches, but the incremental
  restyle treated it as relevant to every `:has()` and recomputed all
  styles. On x.com the video player's time label changes once a second,
  and each change cost a 100 ms restyle that froze the playing video for
  three or four frames. That restyle now recomputes five styles in 2 ms,
  and playback keeps its frame rate. `:has()` arguments that use `:empty`
  or another structural pseudo-class still restyle on text changes.
* Video: `requestVideoFrameCallback` runs once per presented video
  frame, with that frame's own `mediaTime` and a real `presentedFrames`
  count, rather than on every animation frame with a time that moved in
  0.2 s steps. Players on x.com and reddit.com that draw or sync on video
  frames now run their callbacks at the frame rate, about half as often
  as before. `currentTime` advances on every renderer tick instead of
  five times a second, and `getVideoPlaybackQuality()` counts the frames
  actually presented and dropped, where it used to report
  `currentTime × 30` and no drops. Adaptive players read the drop count
  when they choose a quality.
* Media Source Extensions: a video fed by a MediaSource now reports its
  real duration on reddit.com and other players that keep the `<video>`
  in a shadow root or name the object URL on a `<source>` child. The
  polyfill looked media elements up with `document.querySelectorAll`,
  which does not reach into shadow roots and only matched `src`
  attributes, so the duration from the appended segments never reached
  the element and the player showed 0:00 or a duration far too short.
  A native lookup now walks the whole tree, including `<source>`
  children, and the duration is pushed to the element after every
  append. The metadata events (`durationchange`, `loadedmetadata`,
  `loadeddata`, `canplay`, `canplaythrough`) fire once each instead of
  again for every decoder restart, so players no longer reset their UI
  when a segment boundary or seek re-opened the decoder.
* Remote control: the MCP `javascript` tool works on pages whose
  Content-Security-Policy forbids `eval`, such as x.com and reddit.com.
  The page helper compiles the agent's code with an indirect `eval`, and
  CSP refused it, so every call failed with "code generation from strings
  is disallowed". While the browser runs such an evaluation, string
  compilation is allowed when every script on the stack is the
  evaluation's own; page scripts, including page functions the agent's
  code calls, stay bound by the policy.
* Layout: an `auto` grid track holding an item with a definite `width`
  is never narrower than that item, even when the tracks do not fit
  the container. `auto` tracks that overflow were all scaled down to
  fit, so three 732 px slides in a 732 px row each got 244 px and drew
  over one another. reddit.com's image galleries lay their pictures out
  this way and slide the row along; they showed all pictures at once,
  overlapping, instead of one.
* Shadow DOM: `::slotted()` matches the elements a slot receives after
  flattening, including those passed on through a slot of an enclosing
  component. A rule matched only the host's own children, so an
  element slotted into a component whose shadow tree slots it on into a
  second one missed the second component's `::slotted()` rules.
  reddit.com's image galleries hand their list of pictures through two
  carousels this way, and the inner one's `::slotted(:not([slot]))`
  lays it out as a row; the pictures stacked instead, offset, with
  their neighbours showing.
* Style: collecting the page's stylesheets before a layout no longer
  re-hashes the text of every `<style>` element. A text node now keeps
  the hash of its text until the text changes or the node is freed.
  reddit.com carries the same 251 KB stylesheet in about 60 shadow
  roots, and each layout hashed all of it again: 11% of the renderer's
  time while scrolling and hovering the front page, now under 0.1%.
* Paint: a `backdrop-filter` whose backdrop has not changed since an
  earlier paint reuses the filtered result instead of filtering again.
  The last few backdrops are kept with the pixels they were made from
  (8 MB in all); a filter that references SVG with `url()` is always
  recomputed. Hovering x.com, whose sticky headers blur the page under
  them, repainted the same blur on every frame: the renderer spends 6.5%
  of its time on backdrops instead of 17.8%.
* Style: moving the pointer onto another element restyles only the
  elements whose `:hover` state changed and the elements their `:hover`
  can reach: descendants that a `:hover` ancestor selector names (such
  as Tailwind's `group-hover:`), and the following siblings when a
  `:hover` compound precedes `+` or `~`. Every change of the hovered
  element used to recompute the style of the whole page. A `:hover`
  inside `:has()` or `@scope` still restyles everything. Scrolling and
  hovering an x.com profile spends 14% of the renderer's time computing
  styles instead of 23%.
* Layout: grid tracks sized `minmax(<length>, <length>)` that do not all
  fit share the free space equally from their minimums, each stopping
  at its maximum, as the grid track sizing algorithm specifies. They
  were shrunk in proportion to how far each could shrink, so a wide
  track kept too much and a narrow one fell below its content. On
  reddit.com, whose page grid is `minmax(0,756px) minmax(0,316px)`, the
  feed took 630 px instead of 577 and pushed the 316 px right sidebar
  past the edge of the window.
* Style: a large `<style>` inside a shadow root is parsed once instead
  of twice. Its parsed sheet was cached under the host's scope id as it
  stood before the text was fetched, and fetching the text is what gives
  the host its id, so the next style pass found no match and parsed the
  same text again. reddit.com puts the same 251 KB stylesheet in each of
  about 60 components and parsed it 126 times per load; it now parses it
  69 times, and a load takes about a quarter less CPU (7.6-8.6 s to
  5.8-6.2 s).
* Layout: an absolutely positioned `::before` or `::after` with no
  insets takes its static position in a flex container from
  `justify-content` and `align-items`, as an absolutely positioned
  child element already did. It sat at the container's top-left
  corner. reddit.com's feed loader draws its pulsing circle that way
  behind the Reddit logo; the circle stood alone at the left edge of
  the feed.
* Layout: an element with `display: contents` is never the containing
  block of an absolutely or fixed positioned descendant, whatever its
  `position`, `transform` or `filter` says, since it has no box. The
  descendant was placed against the whole page instead of the nearest
  ancestor that has a box. On reddit.com an ad's link, inside a
  `display: contents; position: absolute` element, stretched over the
  entire front page, so a click anywhere opened the advertiser's site.
* Paint: blurs (`filter: blur()`, `backdrop-filter`, blurred
  `box-shadow` and `text-shadow`) run about twice as fast with the same
  pixels. The box blur behind them walked each colour channel of a row
  separately, clamped every sample index and divided once per byte; it
  now sums the four channels together over a pre-clamped row and
  divides by an exact multiply. Moving the pointer over x.com, whose
  sticky headers blur what scrolls beneath them, spent 18% of the
  renderer's time in the blur and now spends 10%.
* Layout: an absolutely positioned column flex container sized by its
  `top` and `bottom` (or `inset: 0`) gives its items the whole height
  inside its padding and border under `box-sizing: border-box`. The
  height the insets produce already excludes them, and they were
  subtracted a second time, so a growing item came up short by the
  vertical padding and border and a `max-height` capped it too low.
  x.com's sign-in dialog left an 8 px gap under its form, and its
  scroll area reported overflow and drew a scrollbar.
* Network: `<link rel=preconnect>` and `dns-prefetch` connect through
  the shared transfer handle instead of a handle of their own, so they
  reuse its parsed certificate store. Each hint made OpenSSL read and
  parse the whole CA bundle again (about 25 ms of CPU for 120
  certificates) while the page was loading; x.com declares seven, and a
  load of it now takes about 7% less CPU.
* Headless: `--act` steps `type` and `key` go to the element page script
  last focused, as keystrokes in a window do. They went to the field
  the last `click` step hit, so typing into a field that a page opens
  and focuses itself — x.com's sign-in moves focus from its inline
  field into a dialog — left the focused field empty.
* JavaScript: `console.log()`, `warn()`, `error()` and the `%s`/`%o`
  substitutions no longer run page code to format what they print. They
  read an `Error`'s `name`, `message` and `stack` only from data
  properties (a genuine error's frames come from its internal slot),
  print a getter as `(...)`, a `Proxy` as `Proxy`, and a function, date
  or regular expression with its own `toString`/`toJSON` by type alone;
  objects are written as JSON without `toJSON`, with cycles marked and
  depth and size bounded. A browser with its developer tools closed runs
  no page code here, and pages use that to detect open developer tools:
  x.com's bot check logs an `Error` whose `stack` getter records that it
  was read, so every Nordstjernen session reported developer tools open.
* JavaScript: a `Map` or `Set` finds a string key whether it was built by
  concatenation or not. A long string made with `+` or a template literal
  is held as a rope, and it hashed differently from the same text held
  flat (by tag, and by mixing each piece's length in), so once a map had
  more than one bucket `get`, `has` and `delete` missed the equal key.
  x.com looked up the post data streamed with the page under a key built
  that way and drew "No posts yet" on every directly opened post.
* Layout: a row flex container that its own flex parent stretches lays
  its items out in the stretched height when it also has a `min-height`.
  The `min-height` stood in for the definite height, so the items were
  centred or stretched inside a box as tall as the `min-height` alone;
  x.com's sign-in page drew its logo cut off at the top of the window
  instead of centred.
* JavaScript: on Windows, `Date`'s local time uses the offset in force
  at that date, from the in-tree time zone database. It used today's
  daylight-saving state for every date, so in winter a summer date was
  an hour off (`new Date(2026, 6, 1)` printed `GMT+0100` in Oslo) and
  `toLocaleString()` disagreed with `Intl.DateTimeFormat` given the
  same zone explicitly.
* JavaScript: on Windows, the default time zone of `Intl` and
  `Temporal.Now` follows the user's Windows region when the Windows zone
  covers several countries, as CLDR's `windowsZones` maps it and Chrome
  reports it. "W. Europe Standard Time" in Norway is `Europe/Oslo`, no
  longer `Europe/Berlin` for everyone; x.com sends this zone with its
  sign-in requests.
* DOM: `screen`'s attributes (`width`, `availHeight`, `colorDepth`, …)
  are accessors on `Screen.prototype` and `screen.orientation` is a
  `ScreenOrientation`, as WebIDL defines them, instead of own data
  properties on plain objects; `screen.isExtended` exists.
* HTTP cache: a response served from the cache keeps its response
  headers, so `fetch()`'s `Response.headers` sees the same values as on
  the first load. Only a handful of policy headers survived before;
  x.com's sign-in widget reads `x-jf-presentation` from a response
  cached for 15 minutes and showed "Something went wrong" on every
  reload. Repeated `Vary` and `Cache-Control` header lines are combined
  instead of the last one winning, so a response that varies on both
  `Origin` and `Accept-Encoding` is no longer reused across origins.
* Network: an `Accept-Language` header set by the page (`fetch`, XHR)
  replaces the browser's default instead of being sent next to it.
  x.com's sign-in requests went out with two conflicting
  `Accept-Language` headers.
* Layout: a text `<input>` that a flex container stretches or grows
  taller than its line keeps its text vertically centred, as one with an
  explicit height already did. The text sat at the top of the box, so
  Gmail's "To" field was drawn 8 px above its label.
* Style: a `:has()` on the subject of a selector, with no class, id or
  type to key it by, no longer turns off incremental restyling for the
  whole page. When its argument stays inside the subject's subtree (no
  leading `+` or `~`), a DOM change can only alter the match of the
  changed node's ancestors, and those are restyled alone. One Gmail rule,
  `:has(>:only-child>.GwQ8Bf)`, made every keystroke in the compose
  window recompute the style of all 5,400 elements about 30 times;
  the style pass per relayout drops from ~90 ms to ~4 ms.
* Hit testing: a form control no longer takes a click meant for an
  unrelated element painted on top of it. Gmail's recipient suggestions
  overlay the Subject field, and clicking a contact focused Subject
  instead of choosing the contact.
* Calling `preventDefault()` on `mousedown` keeps the focus where it was,
  as the HTML focus model requires. A click on an autocomplete
  suggestion that cancels its `mousedown` still blurred the text field,
  so the field committed what had been typed and closed the list before
  the click arrived.
* DOM: SVG elements get their own interfaces. `SVGGraphicsElement`,
  `SVGGeometryElement`, `SVGPathElement`, `SVGRectElement`,
  `SVGCircleElement`, `SVGGElement`, `SVGUseElement`, `SVGTextElement`,
  the gradient, mask, clip-path and other SVG element interfaces exist,
  and an `<svg>` is an `SVGSVGElement` (it was a plain `SVGElement`, so
  `svg instanceof SVGSVGElement` was false). Facebook's React components
  threw "SVGGraphicsElement is not defined".
* `new SharedWorker(url, { type: "module" })` runs the script as a module
  worker, as dedicated workers already did. It threw "unsupported worker
  type", which stopped Facebook's Messenger backend from starting.
* Layout: `overflow` on the root element (and on `<body>` when the root's
  is `visible`) belongs to the viewport, so those boxes no longer become
  scroll containers of their own. `html { overflow-y: scroll }` made
  every `position: sticky` element measure against the root box instead
  of the viewport and scroll away; Facebook's left navigation and right
  column disappeared as soon as the feed scrolled.
* SVG: an `<image>` inside inline SVG loads its `href` over the network
  like an `<img>`. Only `data:` URLs were drawn before, so every
  Facebook profile picture (an `<image>` masked to a circle) was a blank
  white disc.

1.0.41:
======
* The browser is named "Nordstjernen Web Browser", with the short name
  "Sol Explorer"; it was "Nordstjernen Sol Explorer" during the 1.0.40
  series. The window title, About page and menu entry, `--version`,
  Windows launcher and installer, desktop entry, AppStream metadata,
  Java shell, MCP server info and package descriptions carry the full
  name. The short name is used where space is tight: the narrow title
  row, the Android and iOS home-screen labels and the macOS bundle name.
  The translated catalogues name it "North Star Web Browser" in each
  language.
* SVG: gradient, mask and clip-path references keep their case and may
  name the document by its full URL. A `fill` or `stroke` of
  `url(#varkUe-17)` was lowercased by the style cascade, so a
  mixed-case id found no element; and `url(https://host/page#id)`, which
  charting libraries write from `location.href`, was looked up as an id
  of that whole text. A reference is now resolved against the document's
  base URL and treated as local when it names the document itself. The
  price chart on Google Finance gets its fading green or red area fill.
* Build: the engine is compiled once instead of three times. The
  shared libnordstjernen, the static library the renderer links and the
  GTK shell each compiled every engine source separately; the library
  and the shell now link the static library's objects. A clean build
  does about half the compiler work, and a change to an engine header
  recompiles each file once.
* Layout: a paragraph found in the text-measure cache is no longer laid
  out again by Pango to find its last baseline or line heights; the
  cache entry now carries them. The cache keeps two generations bounded
  by memory instead of emptying itself at 32,768 entries, and a single
  right-to-left paragraph no longer invalidates every cached measurement
  on the page.
* Security: a page can no longer hang the renderer with nested CSS
  math functions. Every argument that failed to parse was retried
  wrapped in `calc()`, so about 100 bytes of nested `sqrt()` or
  `min()` caused billions of re-parses. A math expression now gets a
  fixed budget of parse attempts.
* Security: the audio helper's FFmpeg demuxing is limited to the
  formats it plays (Matroska/WebM, Ogg, MP4, FLAC, WAV, AAC, MP3) and
  may not open nested files or URLs. With a full system FFmpeg, as on
  macOS, a page could otherwise run any FFmpeg demuxer on bytes it
  supplied through Media Source.
* Structured data: emoji and other characters outside the Basic
  Multilingual Plane survive in JSON-LD / OpenGraph names and URLs, and
  `\b`, `\f` and `\r` decode correctly. One JSON string decoder now
  serves the engine, the shell and the renderer IPC.
* CSS: escapes in `<img sizes>` decode like everywhere else in CSS
  (a hex escape ends only on CSS whitespace and swallows a CRLF).
* Code cleanup: fifteen functions that nothing called were removed.
* Settings: DuckDuckGo can be chosen as the search engine again. A
  configured `https://duckduckgo.com/?q=%s` (or the DuckDuckGo Lite
  URL) was replaced by Google every time the configuration loaded, a
  leftover of the switch of the default engine, so searches from the
  address bar always went to Google (issue #743).
* Shadow DOM styling: elements inside a shadow root match only that
  shadow root's stylesheets (plus the browser's own), as CSS Scoping
  requires. Document rules such as Reddit's
  `form, ul, … { margin-bottom: 1rem }` used to apply inside every web
  component. Elements at the top of a shadow tree now also inherit
  from the host, including explicit `inherit` (`display: inherit`,
  `width: inherit`), and are blockified by a flex or grid host. On
  reddit.com the search bar was 58 px tall instead of 40, and its
  "r/browsers" filter chip stacked its icon, label and close button.
* Media (Windows): H.264 video is decoded on the GPU. The Media
  Foundation decoder gets a D3D11 device and decodes through DXVA; the
  frames are read back and shown as before. If the GPU cannot take a
  stream, or D3D11 is missing, it decodes on the CPU as before.
  `NS_MEDIA_NO_HW_DECODE=1` forces CPU decoding, and `NS_DBG_MEDIA=1`
  prints which one is used. On a 720p YouTube video the renderer went
  from ~93-98% to ~64-72% of a core.
* Media: when a `<video>` moves on to a new `MediaSource` (YouTube does
  this for each new video and on some quality changes), the old
  stream's appended bytes, decoder, decoded-frame queue and audio file
  are freed. They used to stay in the renderer until the tab closed:
  up to ~256 MB of appended video, a ~96 MB demux window and a 64 MB
  frame queue per replaced stream.
* Style: a page whose stylesheets contain a `:has()` with nothing to key
  on (no class, id or type on its own compound or the subject, such as
  `:has(> .x) [dialog]`) no longer turns off incremental restyling for
  the whole document. Mutations touching the keys inside that `:has()`
  restyle the whole document; all other mutations restyle only what
  they touch. On a YouTube watch page each relayout's cascade fell from
  ~65 ms to ~1.5 ms (5,400 elements, ~8 relayouts a second while a
  video plays).
* Media: Media Source audio plays when playback does not start at 0,
  for example a YouTube video resumed from watch history. The first
  appended segment's start time was lost (it stayed 0), so the audio
  helper got no timeline offset and waited for audio that never came.
  The audio helper also re-decoded from the wrong place when a growing
  stream file was reopened, and it now keeps only about a minute of
  decoded audio behind the play position instead of the whole video
  (~21 MB per minute), so audio no longer stops after about 38 minutes.
* Media: when the operating system can decode H.264 (Media Foundation
  on Windows, VideoToolbox on macOS, GStreamer on Linux),
  `MediaSource.isTypeSupported()` and `canPlayType()` report AV1, VP9
  and VP8 as unsupported, unless the OS also has a hardware decoder for
  that codec. Sites like YouTube then stream H.264 through the OS
  decoder instead of AV1/VP9 decoded in software, which kept a CPU core
  busy. `NS_MEDIA_SOFTWARE_CODECS=1` restores the old behaviour. A plain
  `<video src="….webm">` still plays through FFmpeg.
* `MessagePort`s can be transferred between a popup and its opener. A
  port in the transfer list of a cross-tab `postMessage()` arrives in
  `event.ports`, and messages posted on either end reach the other tab.
  Google sign-in sets up its channel this way: the popup sends
  `readyForConnect`, the opener answers with a port, and the credential
  comes back over the port. "Continue with Google" on Reddit used to
  stop on `accounts.google.com/gsi/transform`.
* A popup on the same origin as its opener can call functions on it:
  `window.opener.a.b.fn(args)` runs `a.b.fn` in the opener's window.
  The opener checks that the caller has its origin, and calls return
  `undefined`. Google sign-in ("Continue with Google" on Reddit) hands
  the credential back this way and used to stop on
  `accounts.google.com/gsi/transform`.
* `window.open()` opens a real popup: a new foreground tab that keeps a
  link to the page that opened it. It returns a window proxy with
  `postMessage()`, `close()` and `closed`, and the popup gets a
  `window.opener` with `postMessage()`. Messages pass between the two
  tabs with the sender's origin and `source`, and `targetOrigin` is
  checked. A popup's `window.close()` closes its tab, and the opener sees
  `closed` become true. `noopener`/`noreferrer` open a tab without the
  link and return `null`. `window.open()` used to navigate the current
  tab and `window.opener` was always `null`, so popup sign-in flows
  ("Sign in with Google" on Reddit) never returned. Headless runs and
  the Java and Android shells keep the old behaviour.
* Security: a worker whose script comes from an http(s) URL now runs
  under the Content-Security-Policy of that script's response, as the
  spec requires, instead of inheriting its creator's policy. Blob and
  data workers still inherit. The reCAPTCHA worker on Reddit's login
  page could not `importScripts()` its own code before.
* Events dispatched inside a shadow tree are now retargeted. A listener
  on a shadow host or further out sees `event.target` as the host, not
  as the node inside the shadow root. Web components that react to
  `input` events from their own inner `<input>` (Reddit's login fields)
  now update their state.
* `ElementInternals` is implemented for form-associated custom
  elements: `setValidity()` with a real `validity` state,
  `checkValidity()`/`reportValidity()` firing `invalid`,
  `validationMessage`, `willValidate`, `setFormValue()`, `form`,
  `labels` and `states`. `attachInternals()` used to return a stub, and
  there was no `ElementInternals` interface. Reddit's login button now
  enables once both fields are filled in.
* `document.write()` from a script in `<head>` now puts body content into
  the body, ahead of the body's own content, as the HTML parser does. It
  also copies over attributes from a written `<html>` or `<body>` tag. The
  written content used to land inside `<head>`, where it was invisible.
  Google ad creatives delivered through SafeFrame (such as the ads on
  yahoo.com) now show.
* `scrollHeight`, `clientWidth` and `clientHeight` of a framed document's
  root now measure that frame's viewport instead of the top page. Only the
  document's scrolling element (`<html>`, or `<body>` in quirks mode)
  gets viewport sizing; in standards mode `<body>` reports its own size.
  A frame that sizes itself from `document.body.scrollHeight` (yahoo.com's
  consent banner) no longer grows to the height of the whole page.

1.0.40:
======
* The browser is named "Nordstjernen Sol Explorer" for the 1.0.40 series:
  the window title, About page, menus, desktop entry, installers and
  packages carry the new name.
* `SharedWorker` is supported. Every `new SharedWorker()` with the same
  script URL and name from the same origin, in the page or one of its
  same-origin frames, connects to one shared worker. Each connection
  gets its own `MessagePort`, delivered to the worker as a `connect`
  event. Cross-origin script URLs throw `SecurityError`, and CSP
  `worker-src` applies.
* Inside a worker, `addEventListener(...)`, `removeEventListener(...)`
  and `dispatchEvent(...)` called without `self.` now act on the worker
  global. They used to be silently ignored.
* `<frame>` elements now load their document. A `<frame>` that a script
  creates or whose `src` changes used to fire no `load` event, and
  `contentDocument`/`contentWindow` were always null. X-Frame-Options
  applies to them like it does to iframes.
* An image served with `Cache-Control: no-store` is requested again when
  another document (such as a frame) uses it, instead of reusing the
  copy fetched for the first document.
* A frame whose script assigns `window.location`, `location.href` or calls
  `location.assign()`/`location.replace()` now loads the new document.
  It used to only change the URL its `location` object reported.
* Security: `@font-face` fonts requested by a framed document's style
  sheets now obey that frame's CSP `font-src`.
* Security: images in a framed document now obey that frame's own
  Content-Security-Policy, also when the frame runs no script and when
  layout fetches the image. They used to be checked against the top
  page's policy, so a frame's `img-src` was ignored.
* An iframe's `load` event (and its document's `load`) now waits for the
  frame's images, as browsers do, instead of firing before they were
  requested.
* Security: a credentialed cross-origin `XMLHttpRequest` or `fetch()` now
  reads the response only when the server answers with
  `Access-Control-Allow-Credentials: true` and names the origin, not `*`.
* Security: a `Content-Security-Policy: sandbox` directive on a framed
  document now sandboxes that frame and the frames inside it, just as the
  `sandbox` attribute does, so it blocks forms, scripts and same-origin
  access unless its tokens allow them.
* Security: a POST form submitted inside a frame now loads the response
  in that frame, instead of navigating the whole tab.
* Security: a cookie written from script with the `HttpOnly` attribute
  (through `document.cookie` or a frame's document) is now ignored, as
  RFC 6265 requires. It used to be stored without the flag, so script
  could plant a cookie the server would take for an HTTP-only one.
* Security: cross-origin `XMLHttpRequest` without `withCredentials`, and
  cross-origin `fetch()` without `credentials: 'include'`, no longer send
  or store cookies. `credentials: 'omit'` is honoured for every request,
  and `Request.credentials` reports the mode it was given.
* Security: a form submitted inside a frame now navigates that frame, not
  the whole tab, and is checked against the frame's own CSP `form-action`
  and resolved against the frame's URL. A framed page could previously
  navigate the top window by submitting a form.
* Security: a document returned by `DOMParser.parseFromString()` and the
  document loaded into an `<iframe>` now own their strings and release the
  lexbor parse tree straight away. Nodes moved from a parsed document into
  the page used to keep pointing into that tree, which was freed with the
  parsed document, so the page could read freed memory afterwards.
* Security: replacing a frame's document no longer frees nodes that are
  still attached to another tree. Only detached orphan roots are freed, so a
  node left both in a tree and on the orphan list is not freed twice.
* Security: a request body given as an object with a huge `length` no
  longer makes the renderer allocate (and abort on) gigabytes; such bodies
  are capped at the same 32 MiB as other request bodies.
* Java browser: no WebGL trust prompt. Like the GTK browser, it leaves
  WebGL to the Settings switch instead of asking per site.
* Build: GStreamer is now required on Linux (as FFmpeg already is), so
  every Linux build decodes H.264/AAC through the system and can use VA-API
  hardware decoding for VP9, AV1 and HEVC. `-Dgstreamer=disabled` still
  drops it; it stays optional on the BSDs.
* Security: a GStreamer decoding pipeline that fails to start no longer
  releases its source and sink twice. Opening such a video (for example
  when a VA-API decoder cannot start) crashed the renderer.
* Build: meson warns when SDL2 is missing and the browser is being built
  without audio, instead of silently producing a build in which every page
  and video is mute. The openSUSE instructions name `sdl2-compat-devel`,
  which provides SDL2 on Tumbleweed.
* Security: an optional memory-safe Rust port of the renderer IPC parser
  (`-Dipc_rust=enabled`, off by default). The browser shell parses every
  message from the sandboxed renderer with it instead of C; the two
  parsers produce identical results except that a lone UTF-16 surrogate in
  a JSON string becomes U+FFFD instead of invalid UTF-8.
  about:nordstjernen shows which parser is active.
* Media: on Linux, VP9, AV1 and HEVC video decode in hardware through
  GStreamer when it has a VA-API (or other hardware) decoder for them, so
  YouTube's VP9/AV1 streams no longer fall to the CPU on machines whose GPU
  decodes them. HEVC plays where a hardware decoder exists. Without one,
  these codecs stay on FFmpeg as before.
* Headless: `--headless` renders the first frame of `.mp4`, `.m4v` and
  `.ogv` videos like the windowed browser, instead of only MPEG-1 and WebM.
* Security: typing into a `contenteditable` element no longer frees the
  nodes it replaces while timers, animation frames or frame realms still
  point at them (an `<iframe>` inside the editable host was freed under its
  own running timer). The old children are now orphaned and swept like any
  other removed node.
* Security: a node whose script wrapper was garbage-collected keeps its
  cleanup hook, so event listeners, focus, MutationObserver and `Attr`
  references to it are cleared when it is freed instead of dangling. A page
  restored from the back/forward cache, and a page being torn down, now
  clean up against their own script state rather than another page's.
* JavaScript: setting `outerHTML` or `outerText` throws
  `NoModificationAllowedError` when the value's `toString()` detaches the
  element (the parsed nodes used to leak), and rethrows an exception from
  `toString()` instead of dropping it. `composedPath()` in a listener keeps
  its path after the listener dispatches another event, and
  MutationRecord `addedNodes`/`removedNodes` keep their order when a listed
  node is freed.
* JavaScript: a `ShadowRealm` whose realm keeps a callback from the outer
  page is freed again; it used to leak the whole realm.
* JavaScript: `structuredClone()` and `postMessage()` throw
  `DataCloneError` for a detached `ArrayBuffer` even when a page patches
  `ArrayBuffer.prototype.detached`; decoding a detached buffer no longer
  leaves a stray exception behind; `AbortSignal.throwIfAborted()` rethrows
  the error from a throwing `reason` getter; and two small reference leaks
  in MediaSource appends and `DataView` cloning are gone.
* HTML: a lone UTF-16 surrogate in JSON-LD media metadata no longer produces
  invalid UTF-8 in the extracted media URL.
* Packaging: the openSUSE package carries a `nordstjernen.changes`
  file again, which openSUSE:Factory submissions require.
* Packaging: the openSUSE package now builds only for 64-bit targets,
  since the JavaScript engine's Temporal support needs `__int128`, and
  declares its libjxl and GStreamer build dependencies.
* Packaging: the openSUSE package builds from the GitHub release tarball
  (`Source0`, `%autosetup`) instead of the OBS scm bridge, as
  openSUSE:Factory requires, and goes to Factory through the `network`
  devel project.
* Security: the browser no longer moves an old
  `nordstjernen/extensions` directory into the extension folder at
  startup. That directory is writable by the sandboxed renderer, so a
  compromised renderer could have planted an extension that ran on
  every page in later sessions. Move any extension still there by hand.
* Security: the browser's internal `postMessage` helpers are no longer
  reachable from page script. A page could call one directly to send a
  message whose `origin` and `source` named another site.
* Security: a frame nested inside another frame is now classified as
  same- or cross-origin against the document that embeds it, not the
  top-level page. A frame from the top page's origin nested inside a
  cross-origin frame could read and change that frame's document.
* JavaScript: QuickJS fork synced with quickjs-ng master `7b5f588`. Freeing
  a `WeakMap` whose symbol values are also its keys no longer uses freed
  memory, reading a truncated BigInt from stored data no longer leaks, and
  `Array.fromAsync` no longer depends on a patched `Function.prototype.call`.
* HTML: lexbor refreshed to upstream master `145872a`. A `<textarea>` no
  longer picks up a formatting element left open before it
  (`<div><a></div><textarea>ab</textarea>` put an `<a>` inside the
  textarea), deeply nested elements parse in linear time instead of
  quadratic, and the tokenizer's temporary buffer grows geometrically and
  survives a failed reallocation.
* Windows and macOS packages: the bundled LGPL FFmpeg is 8.1.3, up from
  8.1.1, for CVE-2026-8461 and CVE-2026-30999 (fixed in 8.1.2).
* SVG: `getComputedTextLength()` and `getSubStringLength()` measure SVG
  text. Charts that size their axes from label widths threw on the
  missing methods and drew no data; Google Finance showed an empty price
  chart and no watchlist sparklines.

1.0.39:
======
* Layout: an image with an aspect ratio but no natural width or height
  (an SVG with only a `viewBox`) fills the available width when its
  `width` and `height` are auto, and contributes nothing to min- and
  max-content sizes, as in Chrome (CSS 2.1 10.3.2). It was laid out at a
  made-up 150 px height. Inside a float or inline-block it is 0x0, in a
  flex or grid item or a block it fills the container.
* Rendering: SVG images (`<img>` and CSS backgrounds) are drawn from the
  vector source at the size they appear on screen. They were rasterized
  once at their natural size and scaled, so a 24 px icon shown at 96 px,
  and every SVG on a 2x display, came out blurry. An SVG drawn into a box
  of another shape is now fitted by its own `preserveAspectRatio` (a
  square logo in a 200x100 box stays square) instead of being stretched,
  as in Chrome. Only images the SVG decoder produced take this path (a
  PNG or JPEG with `<svg` in its metadata stays a raster); the parsed SVG
  is kept per image, sizes are rounded up to quarter-octave steps so a
  scale animation re-renders a few times instead of every frame, and all
  SVG rasters share a 96 MB budget (2048x2048 per raster at most).
* Layout: an `inline-block` (and a `<button>`) sits on the line by the
  baseline of its last line box, as CSS 2.1 defines it, instead of its
  first. Text beside a three-line inline-block lined up with its first
  line, 27 px too high. Inline flex, grid and table boxes and other form
  controls keep their first baseline. An inline-block's top margin was
  also counted twice when placing it on the line.
* DOM: an inline element that contains blocks reports the union of its
  line fragments and its in-flow children from `getBoundingClientRect()`
  and `offsetTop`/`offsetLeft`/`offsetWidth`/`offsetHeight`, and zero
  for `clientWidth`/`clientHeight`/`scrollWidth`/`scrollHeight`, as an
  inline box does in other browsers. It reported the border box of the
  block that wraps it, so a card element whose first line holds a tall
  image started at the image top instead of the text line below it.
* Layout: a line holding an inline-block or image with `vertical-align:
  top` or `bottom` sizes and places its text the way other browsers do.
  The baseline content is measured first, then the top and bottom boxes
  are fitted tallest first and set on the line's top or bottom edge.
  Such a line used to centre its text, so text beside a top-aligned
  image sat 2 px above the line, and a taller bottom-aligned box pushed
  a top-aligned one down. `text-top` and `text-bottom` use the font's
  real ascent and descent.
* CSS: the `lh` unit resolves against the element's computed
  line-height, in plain lengths and inside `calc()`. Inside `calc()` it
  was read as px, so `calc(-0.5lh + 0.48em)`, the "line height trim"
  that Webflow sites put on every heading's `::before` and `::after`,
  added space instead of trimming it (a 71 px hero heading came out
  154 px tall, 72 px in Chrome).
* DOM: when an image finishes loading, layout is marked stale before its
  `load` event (and the window `load` event that may follow) runs, so a
  handler that measures the image or the page sees the image's real size.
  `getBoundingClientRect()` on a just-loaded image returned 0x0 until the
  next frame, which broke galleries and masonry grids that lay
  themselves out on load.
* Grid: a track like `minmax(520px, auto)` starts from its fixed minimum
  when the free space is shared out, as the grid spec says. Its base
  size was taken from the content's min-content size and the minimum was
  only applied at the end, so the other auto tracks were handed space
  that the minimum then took back, and the grid overflowed its
  container. Fox News's lead story was 1064 px wide in an 899 px column,
  with its headline cut off.
* Layout: a percentage height resolves against the nearest block
  container, as CSS 2.1 defines the containing block, and skips inline
  ancestors such as `<picture>` or `<span>`. An `<img style="height:
  100%">` inside a `<picture>` resolved against the inline picture,
  found no height and fell back to its natural ratio, so image cards
  with `aspect-ratio` boxes (AP News, Amazon, Canva) showed the wrong
  crop and size.
* CSS: a custom property whose value is `var(--x, initial)` (or another
  CSS-wide keyword in a fallback) is resolved against the final cascaded
  values of the element's other custom properties. It was expanded in
  cascade order, so it saw a class rule's `--x: initial` before the
  inline `--x` that wins over it, and became invalid. Netflix's design
  system sets its breakpoint values this way, so its card rows lost their
  `flex` and stacked full width.
* CSS: container queries match for containers inside an inline-block.
  The pass that records each container's size after layout walked only
  the block children of the box tree and skipped atomic inline boxes,
  so every `@container` rule below an inline-block ancestor stayed
  unmatched. CNN wraps its whole page in an inline-block, and its cards
  lost all their container-query styles (headline overlays, image
  ratios).
* Layout: form controls (`button`, `input`, `select`, `textarea`) with
  `display: block` and `width: auto` keep their fit-content width, as in
  Chrome, instead of stretching across the line. A block-level button,
  input or select filled its whole container. `margin: 0 auto` still
  centers them, and a stretching flex column still stretches them.
* CSSOM: `getComputedStyle(el).getPropertyValue('--x')` returns the
  computed value of a custom property, with its `var()` references
  substituted, as browsers do; it returned the specified text (for
  example `var(--x-lg, initial)`). The `flex` and `flex-flow` shorthands
  are serialized from their longhands instead of returning "".
* Forms: a `<select>` with `appearance: none` is as wide as its widest
  option plus its own padding and border, as in Chrome. A no-break space
  was drawn on each side of the label, which made every custom-styled
  select about 8 px wider and moved its text right.
* Rendering: text in an SVG image (`<img src=*.svg>`, CSS backgrounds)
  without a `font-family` uses the default serif font, as in Chrome and as
  HTML text does. It was drawn in sans-serif.
* Performance: author stylesheets parse each rule's declarations only
  when one of its selectors first matches an element, as Chrome does.
  Sites ship CSS for their whole app (YouTube 3.7 MB, GitHub 6 MB), and
  most of those rules never match the page, yet every declaration was
  parsed, copied and URL-resolved up front. Frozen YouTube loads in 172
  ms of main-thread CPU instead of 285 and GitHub in 260 instead of 312;
  box positions and every computed style stay identical. The CSS
  scanner also stops calling strchr() for every character.
* Performance: the engine's own JavaScript (`polyfills.js` and
  `streaming.js`, 670 KB) is compiled to QuickJS bytecode at build time
  instead of in every new process. Each page load, renderer and the first
  worker of a page used to parse it before any page script ran; now they
  read 370 KB of bytecode, which takes about 11 ms less main-thread CPU
  per page (a blank page goes from 29 to 18 ms) and starts a worker in
  3 ms instead of 16. The bytecode is byte-identical to the one the
  engine compiled at run time, and the binary is 270 KB smaller. Cross
  builds and `-Dquickjs=quickjs` keep compiling the source at run time.
* Build: WebAssembly SIMD builds on macOS again. The WAMR glue for
  native calls includes `invokeNative_aarch64_simd.s` (or the x86-64
  one) when SIMD is on, and those files were missing from the tree, so
  `meson compile` stopped with "file not found" on Apple clang 21. They
  are now vendored from WAMR 2.4.5, and Linux, the BSDs and Windows
  pick the SIMD variant too: with SIMD on, WAMR lays out float
  arguments in 16-byte slots, and the 8-byte assembly read every
  argument from the wrong offset.
* WOFF2 web fonts are decoded by FreeType wherever it can: the in-tree
  decoder (`src/woff2.c`) is compiled only when the FreeType the build
  finds predates 2.10.2 or was built without Brotli, as Homebrew's is,
  which `meson setup` reads from FreeType's installed `ftoption.h`.
  Everywhere else the engine already asked FreeType first and kept the
  in-tree decoder only as an unused fallback; now it no longer carries
  that second parser for untrusted font data. libbrotlidec stays a
  dependency for the `br` Content-Encoding.
* `-Dquickjs=quickjs` builds Fabrice Bellard's QuickJS at master
  `19d6bd8` (2026-10-26) instead of `84e723f`. The 21 commits in between
  fix a use-after-free in `build_backtrace()` when an exception runs out
  of memory, an infinite loop in `unicode_script()` when building a
  `\p{Script=...}` set fails, a Proxy `ownKeys` trap whose primitive
  result was accepted instead of throwing `TypeError`, template literal
  substitution, `Array.prototype.sort` not writing back every element and
  `for await` not awaiting the iterator's `return()`, and add `using`
  declarations and `Atomics.waitAsync()`. The sort patch still applies
  and is still needed: upstream still skips the comparator for identical
  values. The in-tree quickjs-ng fork, the default engine, already holds
  the exception in `build_backtrace()` and returns from
  `unicode_script()`'s failure path.
* Networking: the DNS-over-HTTPS setting (`doh_url`, `NS_DOH_URL`) is
  applied. Every libcurl option the engine guarded with `#ifdef` is an
  enum constant rather than a macro, so the preprocessor never saw it and
  the guarded code was never compiled: names were always resolved by the
  system resolver whatever `doh_url` said, the TLS 1.3 cipher order was
  never set, and EventSource and the audio helper never restricted the
  protocols they fetch or follow redirects to. All of these options
  predate the libcurl 8.5 floor, so they are now set unconditionally.
  The audio helper's protocol list also dropped `data`, which is not a
  libcurl scheme and made libcurl reject the whole list. The share-object
  lines for the connection, PSL and HSTS caches, equally never compiled,
  are removed rather than enabled: libcurl does not support sharing
  connections or HSTS between concurrent threads, and the preconnect
  thread uses the same share object as the network thread.
* Text layout: the stand-in glyph ids that kept icon-font ligatures
  working are built only against HarfBuzz 11.4 to 14.5. Those releases
  store coverage-cache entries without checking the glyph id, so the
  made-up id for a missing space overwrote the entry for the letter "s";
  HarfBuzz 14.6 checks the id again, and releases before 11.4 never
  skipped the check. Builds against HarfBuzz 8.3 (Ubuntu 24.04), 10.2
  (Debian 13) or 14.6 and later shape exactly as upstream Pango does.
* The shell's own SVG icons are drawn by the in-engine SVG renderer
  (`src/gtk/icons.c`) only when built against GTK older than 4.22. GTK
  4.22 draws SVG icons itself, symbolic ones included, without
  gdk-pixbuf's librsvg loader, so there the toolbar, tab and address-bar
  icons and the window icon go straight through GTK's icon theme.
  Ubuntu 24.04 (GTK 4.14) and Debian 13 (GTK 4.18) builds keep the
  in-engine path; Windows, which already requires GTK 4.22.1, no longer
  compiles it.
* Web Storage: `sessionStorage` lives for the tab, per origin, as the
  standard requires. Every navigation used to start with an empty
  store, so a login that saves its OIDC state on one origin, visits
  another and comes back (BankID's app.bankid.no callback) found its
  state gone and rejected the sign-in.
* Networking: response bodies are decoded by the browser instead of
  libcurl (gzip and multi-member gzip, zlib-wrapped and raw deflate,
  Brotli, zstd and stacked codings). A `Content-Encoding` value the
  browser does not know now passes the body through unchanged, as other
  browsers do; libcurl failed the whole request with "Unrecognized
  content encoding type", which broke BankID's callback server that
  sends `Content-Encoding: ISO-8859-1`. Decoded output is held to the
  response budget, `Accept-Encoding` advertises only what can be
  decoded, and libzstd is a new optional dependency.
* Content-Security-Policy: stylesheets and `@import`s inside an iframe are
  checked against the frame document's policy instead of the top page's,
  so a cross-origin frame's own stylesheet is no longer dropped when the
  embedding page restricts `style-src` (BankID's password step rendered
  unstyled and hid its input below the frame).
* Content-Security-Policy: an iframe now runs under its own policy. Its
  `fetch`, XHR, WebSocket and EventSource requests, redirects, `eval`,
  inserted scripts, preloads, inline handlers, workers and nested frames
  are checked against the CSP its document was served with (about:blank
  and srcdoc frames inherit their parent's). Until now every frame was
  judged by the top page's policy with `'self'` resolved to the frame's
  own origin, so a cross-origin frame was refused requests its own policy
  allowed, and the restrictions its policy did set were never enforced.
  The BankID client frame on login.bankid.no failed with a
  "kommunikasjonsfeil" because of this.
* HTTP cache: `stale-while-revalidate` (RFC 5861) is honoured. A cached
  response whose `max-age` has lapsed but that is still inside the window
  the server granted is served from disk at once, and a conditional
  request refreshes the entry in the background, so a page's CDN assets
  no longer block on a round trip every time their lifetime runs out.
  `must-revalidate` disables the window, and a reload bypasses it. The
  cache schema gains a column, so the on-disk cache is rebuilt once.
* Networking: `103 Early Hints` are honoured on HTTP/2 and HTTP/3
  navigations. `Link: <…>; rel=preload` entries start the stylesheet,
  script, font or image fetch the moment the interim response arrives,
  and `rel=preconnect` opens the connection, so a server that hints its
  critical assets while it is still rendering the page no longer waits
  for the HTML to parse before the browser asks for them. The hinted
  fetches land in the same preload map the document scan uses, so the
  scan does not request them a second time.
* HTTP cache: responses marked `Cache-Control: private` are now stored.
  The browser is a private cache, so the directive only excludes shared
  proxies; refusing it refetched every logged-in page's assets on every
  visit. The directive list is parsed as tokens instead of substring
  matches, and `no-store` on a `304` evicts the stale entry.
* HTTP cache: freshness follows RFC 9111. The `Age` header and the gap
  between the `Date` header and arrival are subtracted from the
  lifetime, `Expires` is measured from `Date` rather than from arrival,
  and a response with only a `Last-Modified` header gets the heuristic
  lifetime of a tenth of its age, capped at one day, instead of being
  revalidated on every use.
* Security: the `tls_allow_insecure_override` setting now lets only the
  page being navigated to proceed past a certificate error. Every other
  HTTPS request that failed verification — scripts, stylesheets, frames,
  `fetch()`, workers and media — was retried with verification off as
  well, so a user who turned the setting on for one broken intranet host
  handed an on-path attacker every script on every site. Those requests
  now keep failing; the retried navigation still sends and stores no
  cookies and is marked as not secure in the address bar.
* Security: the framebuffer the shell shares with each renderer is sealed
  against shrinking and growing before the renderer receives it. A
  compromised renderer could truncate the memory file it paints into and
  make the shell's next read of the mapping fault, taking down every tab.

1.0.38:
======
* CSS: `rem` inside nested math functions (`max(26.4rem, min(…))`,
  `round(down, …, .8rem)`) reached through `var()` now uses the root
  element's font size instead of 16px. chess.com's board, sized this way
  on a `font-size: 62.5%` root, came out at the minimum width instead of
  filling the window height.
* WebSocket: the opening handshake now carries the page's cookies, under
  the same cookie policy and SameSite rules as a subresource request.
  Servers that authenticate the socket by session cookie (chess.com's
  live updates) no longer reject every subscription with 401.
* Security: Nordstjernen no longer runs on a Linux kernel without the
  Landlock filesystem sandbox. It refuses to start, with exit code 78 and a
  message saying whether Landlock is missing from the kernel or only
  absent from its `lsm=` boot parameter, instead of continuing with the
  renderer unconfined. A renderer or media helper whose Landlock ruleset
  cannot be enforced exits the same way. `NS_NO_SANDBOX=1` remains the
  debugging override; Android is unaffected.
* `about:nordstjernen` has a Security section: the kernel's Landlock ABI,
  whether the Landlock filesystem sandbox, the seccomp syscall filter and
  `no_new_privs` are in force in the renderer process, root status and
  allocator hardening on Linux; the Seatbelt sandbox on macOS; the process
  mitigations on Windows; and the HTTPS-First, Global Privacy Control, Do
  Not Track and tracking-parameter settings. The seccomp row moved there
  from the feature list.
* The Fedora RPM is built for Fedora 45 and verified by the release
  workflow. Fedora 44 ships FFmpeg 8 (`libavcodec.so.62`) and Fedora 45
  ships FFmpeg 9 (`libavcodec.so.63`), so the 1.0.36 RPM built on Fedora 44
  would not install on Fedora 45 ("nothing provides libavcodec.so.62"). The
  RPM is now built in a Fedora 45 container against Fedora's `ffmpeg-free`
  libraries and installed there with `dnf` before it is published, the way
  the Ubuntu and Debian `.deb`s already were. The Fedora build compiles in
  GStreamer for H.264/AAC, which `ffmpeg-free` does not decode, and
  `nightly-distro-build.sh fedora` / `nightly.sh` build it locally too.
* Build: the alternate libnghttp2 HTTP client backend
  (`-Dhttp_backend=nghttp2`, `src/net_http2.c`) is removed, together with
  its HTTP/3-over-QUIC sub-feature (ngtcp2 + nghttp3 + gnutls). Page and
  subresource fetches always go through libcurl, which still negotiates
  HTTP/2, and HTTP/3 through the alt-svc cache when the linked libcurl was
  built with it. The `http_backend` meson option is gone, so a configure
  that still passes it fails, and the build no longer looks for libnghttp2,
  ngtcp2, nghttp3, gnutls or libssl.
* Security: `window.confirm()` now returns `false` and `window.prompt()`
  returns `null`, the cancel outcomes the HTML standard prescribes when
  no dialog can be shown, instead of silently approving the action;
  both log their message to the console like `alert()`.
* Security: the file name a page suggests for a download is sanitised
  before it is checked, shown or saved: control and bidi-override
  characters are dropped, Windows-reserved characters replaced,
  trailing dots and spaces trimmed and reserved device names prefixed,
  so `evil.exe ` can no longer skip the program-file confirmation.
* Security: a finished download is moved into Downloads only when the
  renderer's reported path is a regular file directly inside the
  download staging directory (`~/.cache/nordstjernen/downloads/`), and
  the move no longer follows symlinks. The origin recorded on the saved
  file is written only for clean http(s) URLs.
* Remote control: a new `console` command drains the tab's console log
  (page and worker `console.*` output, uncaught errors, unhandled
  rejections, resource errors) over the control channel, so a script or
  MCP client can see why a site's JavaScript or WebAssembly stopped
  without opening the developer console.
* WebAssembly SIMD: `v128` and the full SIMD opcode set now run in the
  WAMR fast interpreter through the header-only SIMDe library
  (`-Dwasm_simd`, auto: the system `simde` package or the pinned
  release fetched by `subprojects/simde.wrap`; the configure summary
  shows `WebAssembly SIMD (SIMDe)`). `WebAssembly.validate()` accepts
  SIMD modules, so sites that feature-detect load their SIMD build
  instead of a scalar fallback — chess.com's bot engine now loads its
  default build. A WAMR bug that made `local.set`/`local.tee` on a `v128`
  local in a function with many locals trap with "invalid local type"
  (which aborted that engine on first use) is fixed in the vendored
  interpreter. Debian, RPM and Arch packaging gain the simde build
  dependency.
* Windows: the browser and renderer processes now request a 1 ms system
  timer resolution (`timeBeginPeriod(1)`), like other browsers do, so a
  JavaScript `setTimeout` of a few milliseconds fires after a few
  milliseconds instead of at the next 15.6 ms tick. A worker that yields
  with `setTimeout(0)` between work slices — chess engines and other
  compute-heavy scripts do — ran about 3× slower than it needed to: 300
  chained zero-delay timers took 4.6 s and now take 1.4 s.
* Layout: a column flex container's content height is now the sum of its
  items' hypothetical main sizes (flex-basis clamped by min/max) instead
  of max(flex-basis, content height), so a `flex: 1 1 0; overflow: auto`
  child no longer forces its parent to its full scroll height and the
  parent can shrink as a flex item itself. A grid item with an explicit
  `min-height: 0` in a `0fr` row now collapses to 0 (the hide/show
  `grid-template-rows: 0fr` → `1fr` animation pattern). Both matched
  Chromium on the new `flex-column-hypothetical-size` render fixture; on
  chess.com the bot panel now fits the window, so its New Game / Play
  button is reachable and a game against a bot can be started and played.
* `scrollIntoView()` now clamps the viewport scroll to the document's
  scrollable range like `scrollTo()` does. A page whose content fit the
  window could end up with `window.scrollY` at a few hundred pixels while
  nothing had visibly moved, so every `getBoundingClientRect()` was offset
  by that amount; on chess.com this put click-to-move on the wrong square
  and left the consent banner's buttons unreachable by script.
* Security: the UI process's JSON parser for renderer and remote-control
  messages now rejects `\u0000`, which produced a string whose C length
  differed from its parsed length. `SECURITY.md` drops the stale
  "HttpOnly name collisions" known gap (the `document.cookie` setter has
  refused such writes since the 2026-10-23 audit fixes).
* Security: `document.cookie` on a `file:` page is now kept only in that
  document's memory. Every local HTML file used to share one persistent
  cookie jar, so a downloaded page opened from Downloads could read the
  cookies set by any other local page and leave cookies behind for them.
* Security: audio played through the `nordstjernen-audio` helper (`.mp3`,
  and `.ogg`/`.opus`/`.wav`/`.webm` with FFmpeg) is now fetched by the
  renderer through the normal network path — CSP `media-src`,
  mixed-content blocking, the cookie partition, proxy settings and HSTS
  all apply — and handed to the helper as a file under
  `~/.cache/nordstjernen/msaudio/`. Before, the helper fetched the URL
  itself with a bare libcurl handle, so an `https:` page could load
  `http:` audio and CSP never saw the request. The UI process now refuses
  to forward any helper `open` whose URL is not such a file.
* Security: downloads are now fetched by the tab's sandboxed renderer and
  streamed straight to disk (`~/.cache/nordstjernen/downloads/*.part`, no
  memory buffering, 16 GiB cap), with the UI process only polling progress
  and moving the finished file into Downloads. Before, the UI process
  fetched the whole body into memory itself — TLS, HTTP parsing and
  decompression of attacker-controlled bytes outside the sandbox, with a
  cap of half the machine's RAM. A download whose name ends in an
  executable or installer extension (`.exe`, `.msi`, `.sh`, `.desktop`,
  `.jar`, `.apk`, …) now asks for confirmation, naming the file and its
  host. A download is tied to its tab and stops if that tab is closed.
* Security: a settings change proposed by a renderer (the settings page is
  rendered in the sandboxed renderer) now needs the user's confirmation
  for every key except a short cosmetic allow-list (window size, layout
  viewport, GSK renderer, preload, async image decode, images, cache
  size). Before, only proxy/DNS/home-page-type keys prompted, so a
  compromised renderer could silently switch on WebGL and WebGPU (which
  widens the sandbox of every renderer started afterwards), the camera
  and microphone master switches, or disable JavaScript limits. The
  dialog also truncates and strips control and bidi characters from the
  values it shows.
* Security (Windows): a renderer process now inherits only its own
  framebuffer mapping, its two IPC pipe ends and stderr. The shell passes
  that explicit handle list to `CreateProcess`
  (`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`) and creates the mapping
  non-inheritable, duplicating it just for the spawn; before, every
  renderer inherited the live read/write mapping of every tab opened
  earlier and could read or overwrite their pixels. The renderer command
  line is also checked for truncation instead of being silently cut.
* Security: the remote-control port and token file (`remote-control.json`)
  moved from the user data directory to the XDG state directory
  (`~/.local/state/nordstjernen/`), which the sandboxed renderers can
  neither read nor write, so a compromised page can no longer read the
  token and drive other tabs, or plant a forged file that points an MCP
  client at itself. The `--mcp` client also refuses a control file that is
  not a regular file owned by the user with mode 0600, and the renderer
  seccomp filter no longer allows `listen`, `accept` or `accept4`.
* Packaging: the `nordstjernen-browser` npm package now builds Nordstjernen
  on Windows instead of opening the Microsoft Store page. Like the Northstar
  and Southstar packages, it finds MSYS2 (`C:\msys64` or `MSYS2_ROOT`),
  checks for the UCRT64 clang, meson, GTK 4, FFmpeg and the other build
  dependencies and names the `pacman` command for whatever is missing, builds
  the release source with that environment's programs, and starts the
  browser with the MSYS2 DLLs on `PATH`. The installer's `install.js`,
  `system.js` and `dependencies.js` are now the same files in all three
  packages, with the Nordstjernen specifics in `lib/product.js`.
* Packaging: on Linux, macOS and the BSDs the npm installer sets the
  executable bits on the installed programs, and restores them on an
  existing install when `nordstjernen` starts.

1.0.37:
======
* Packaging: Nordstjernen can be installed from npm as
  `nordstjernen-browser` (`npm/`). On Linux, the BSDs and Intel macOS it
  is built from the release source against the system's libraries, since
  a single prebuilt binary cannot match every distribution's GTK and
  FFmpeg. Apple silicon Macs get the notarised release build, checked
  against `SHA256SUMS`. On Windows the `nordstjernen` command opens the
  Microsoft Store page. Before a source build downloads anything, the
  installer checks every build tool and library and names whatever is
  missing, or too old because the distribution predates the one
  Nordstjernen needs. It shows the build's progress, keeps a log, and
  checks the source tarball against a checksum recorded in the package.
  Intel Macs get Homebrew instructions.
* Packaging: the Arch Linux package (`packaging/arch/`) builds release
  1.0.36. It was rebuilt in a clean Arch container and passes namcap.
* Performance: appending children to an element that is not in the
  document no longer slows down with every child. Each append ran the
  incremental style invalidation, which checks every existing child of
  the parent, so building a list of 20,000 items off-document took about
  8 seconds; it now takes about 30 ms. Elements outside the document have
  no styles to invalidate, and the subtree is restyled when it is
  inserted.

1.0.36:
======
* Build: `config_free_strings` casts the string slot through `void *`,
  so clang's `-Wcast-align` no longer fails the `--werror` Linux, macOS
  and Windows CI builds.
* Security (iframes): frames that are cross-origin to their embedder,
  sandboxed without `allow-same-origin`, or nested inside such a frame now
  get a JavaScript realm built natively, the same way as the page's main
  realm, instead of one cloned from the embedder. Their interface
  objects, prototypes, polyfill-implemented APIs, collections, events and
  location objects all belong to the frame's own context. The polyfill
  bundle is compiled to bytecode once per process and loaded per context.
  The engine helpers behind `URL`, `URLSearchParams`, `getComputedStyle`,
  `NodeList` and body consumers are kept per context, and events the
  engine builds for a node in another realm are adopted into that realm,
  which also fixes `click()` events inside same-origin frames.
* Interface member naming at realm setup runs in C instead of JavaScript,
  cutting about 20 ms from every page load and every new frame.
* Security (Linux sandbox): with WebGL and WebGPU both switched off, the
  renderer's seccomp filter refuses `mprotect`/`pkey_mprotect` with
  `PROT_EXEC` and anonymous executable `mmap`, and drops
  `remap_file_pages`. That enforces W^X for injected code, while
  file-backed executable mappings stay allowed for the dynamic loader.
  GStreamer's ORC is switched to its C fallback in that mode.
* Renderers defer configuration saves to the parent only when the GTK
  shell starts them (it sets `NS_CONFIG_VIA_PARENT`). Other embedders
  of `nordstjernen-renderer`, such as the Java front-end, which do not
  handle the new channel, keep writing the file themselves.
* Security: renderers can no longer change the configuration file. A
  settings save in a page, or a camera/WebGL decision, now goes to the UI
  process, which writes `nordstjernen.conf`. If the change touches the
  home page, search engine, proxies, DNS-over-HTTPS, cookie policy,
  HTTPS-first, allocator hardening, the TLS override, remote control
  or the AI model mirror, the UI process first shows a native dialog
  listing the changes and applies them only on "Apply". On Linux the
  renderer's Landlock grant on the config directory is read-only
  (except for the cookie jars). A renderer re-reads the file on every
  navigation.
* The browser's second command name is now `open-browser-nordstjernen`
  (it was `internet-browser`): the installed symlink, the `.deb`/`.rpm`
  alternative, the Alpine link, the Windows App Paths alias and the MSIX
  execution alias. Upgrading removes the old `internet-browser`
  registration, and the Arch package now ships the link.
* Docs: SECURITY.md now states that W^X is a property of the code
  rather than something seccomp enforces (GPU shader compilers need
  executable mappings). It also lists the developer environment knobs
  and notes the extension directory's location and the Landlock thread
  caveat on older kernels. Two new known gaps are documented: content
  scripts in the page's JS world, and a renderer that can write the
  config file.
* Security (sandbox): unpacked extensions load from
  `~/.local/share/nordstjernen-extensions` (an existing
  `nordstjernen/extensions` directory is moved there at startup), which
  the renderer cannot write, so a compromised renderer can no longer
  plant an extension that runs on every site. The renderer loses write
  access to the download directory, which only the UI process uses.
  Landlock asks the kernel to bind all threads and logs threads left
  unconfined on kernels that cannot. Profile directories created by
  older builds are tightened to `0700`. The renderer self-test is
  started with `--selftest URL` instead of an inherited environment
  variable, and the remaining `NS_NO_*`/`NS_PRIVATE`/`NS_DEELEVATED`
  switches treat `0`, `false`, `no` and `off` as unset.
* Security: SQLite profile databases (IndexedDB, history and the other
  stores opened through `ns_db_open`) are set to mode `0600` when
  opened. IndexedDB files were created with SQLite's default `0644`.
* Build: `scripts/build-ffmpeg-lgpl.sh` downloads FFmpeg only from
  ffmpeg.org and checks the tarball against a pinned SHA-256 (the
  mutable GitHub tag fallback is gone; other versions need
  `FFMPEG_SHA256`). `scripts/fetch-wgpu-native.sh` checks the release
  zip against the hash pinned in the matching `.wrap` (or
  `WGPU_NATIVE_SHA256`). Third-party GitHub Actions are pinned to
  commit SHAs.
* Security: `WebAssembly.Instance` reads every import before linking
  any global, so an import getter that instantiates the same module
  again can no longer swap the outer instance's global values. Camera
  permission decisions are guarded by a lock, and a decision for an
  opaque origin (`data:`, sandboxed or blank documents) is used once
  rather than stored for every such page. A huge `backdrop-filter:
  blur()` radius or `drop-shadow()` offset no longer overflows an
  integer conversion.
* Security (extensions): `chrome.storage.local/sync/managed` `get`,
  `set`, `remove` and `clear` run entirely in C and return the engine's
  own promises, defining result properties rather than assigning them.
  The shim no longer calls anything a page could have replaced
  (`Promise`, `Object.keys`, setters on `Object.prototype`). Files an
  extension loads are opened by their resolved path, and on Windows
  symlinks and junctions are resolved too, so a link inside an
  extension cannot point outside it.
* Security (CSP): an `EventSource` whose server redirects outside the
  page's `connect-src` is stopped before the redirected request is
  sent; it was only refused after libcurl had already followed it.
* Security (CSP): `img-src`, `font-src`, `style-src` (linked
  stylesheets and `@import`) and `connect-src` are enforced on every
  request, including each redirect hop before it is sent. Before, the
  engine loaded images, fonts and stylesheets without consulting the
  page's policy at all, and the speculative preloader fetched scripts
  and styles before any policy was known. The page's policy is now
  registered from its response header and `<meta>` tags before the
  first subresource request.
* Security: every in-page `blob:` lookup (scripts, module imports,
  workers, images, `fetch`) checks that the URL belongs to the
  document's origin, and the internal hook that refreshes a blob URL's
  contents only updates an existing URL of the page's own origin
  instead of accepting any `blob:` string.
* Security: a `<link>` stylesheet that redirects to another origin is
  held to that origin: it must be `text/css` even in quirks mode, and
  its text is not exposed to page script through `cssRules`. The checks
  used the URL the page asked for, so a same-origin redirect let a
  quirks-mode page read a cross-origin response.
* Security: an `<iframe>` appended as a DOM child of another `<iframe>`
  element belongs to the outer page, not to the outer frame's document,
  so its origin is compared with the page's and not with the outer
  frame's URL. Cross-origin and sandboxed frames get their own
  `document.location`, `document.defaultView` and
  `document.adoptedStyleSheets` instead of objects created by the
  embedding page.
* Security: three routes past the CORS preflight are closed. A
  307/308 redirect that keeps a non-simple method is preflighted again
  at its new origin. `navigator.sendBeacon()` with a non-safelisted
  content type such as `application/json` is preflighted. A fetch that a
  service worker hands back to the network now keeps the preflight.
* Security: cookies obey `SameSite`. On a navigation from another site,
  `Strict` cookies are withheld, and on a cross-site POST (or any other
  unsafe method) `Lax` ones too; a cookie without the attribute counts
  as `Lax`, as in other browsers. A form submitted by a user's click
  now also reports the page it came from: it went out with the target
  site's own `Origin` and `Sec-Fetch-Site: none`, which only
  script-driven navigations had been fixed for. Cross-site GET
  navigations no longer send `Origin`.
* Docs: SECURITY.md now matches the code. Service workers and
  extensions are implemented, and WebGL and WebGPU are on by default.
  The full codec set is listed. The Landlock list now includes the
  download directory, `/proc`, `/sys`, `/run`, the runtime directory,
  camera nodes and `/dev/snd`, and notes the thread caveat.
* Security (Linux sandbox): renderers get the XDG runtime directory
  (`/run/user/$UID`) read-only instead of read+write. The download
  directory is writable only when it is a real sub-directory of
  `$HOME`; when `XDG_DOWNLOAD_DIR` was `$HOME` itself (or merely
  started with the same characters), all of it became writable.
  The thread-dump helper thread starts after Landlock is applied
  instead of before it, so it no longer runs unconfined, and Landlock
  is applied to every thread where the kernel headers offer
  `LANDLOCK_RESTRICT_SELF_TSYNC`.
* Security: a `MessagePort` transferred into another frame through
  `postMessage` now belongs to the receiving realm: it takes that
  realm's `MessagePort.prototype`, and messages posted to it are
  delivered there. The port used to keep the sender's prototype and an
  internal `_realm` function, so a frame could reach the sender's
  `Function` through `port.postMessage.constructor`, and the port's
  messages were cloned into the sender's realm. The port's internal
  fields are hidden from page script.
* Security: the config file, session list, cookie jar, HSTS store,
  localStorage, extension storage and the font and media caches are
  written with mode `0600`, as SECURITY.md states. They were created
  with the default umask, usually world-readable `0644`.
* Packaging: `scripts/pack-appimage.sh` downloads pinned releases of
  linuxdeploy, linuxdeploy-plugin-gtk, appimagetool and the type2
  runtime and checks each against a SHA-256 before running it, also
  when the file is already cached. It used to fetch the moving
  `continuous`/`master` builds and run them unchecked.
* Security: each `new WebAssembly.Instance()` links its own values for
  imported globals and throws `LinkError` when one is missing or has
  the wrong type. A missing global used to keep whatever value an
  earlier instance of the same module had linked, and a NaN or huge
  number for an `i32` global went through an undefined float-to-int
  cast. A `filter: blur()` sigma is clamped (and NaN ignored) before it
  is turned into box widths. The Safe Browsing tables, read from
  network threads, are guarded by a mutex.
* Security: a cross-origin `fetch()` or XHR response shows script only
  the CORS-safelisted headers and those named in
  `Access-Control-Expose-Headers`. `Content-Disposition`,
  `Content-Security-Policy`, `X-Frame-Options` and
  `Access-Control-Allow-Origin` used to be readable on every
  CORS-allowed response.
* Security (XML): the XHTML well-formedness check and the XML parser
  find the end of a `<!DOCTYPE … [ … ]>` the same way, skipping quoted
  strings and comments in the internal subset. The check stopped at the
  first `>` and the parser at the first unbalanced `]>`, even inside
  an entity value like `"]>"`, so the two could disagree about where
  the document started.
* Security (CSP): keyword sources match case-insensitively (`'SELF'`,
  `'Strict-Dynamic'`, `'NONCE-…'`), as the spec says; an ignored
  `'strict-dynamic'` used to re-enable host allow-lists. A source
  with an empty host (`https://`) no longer matches everything without
  a host. Dedicated and shared workers inherit the page's policy, so
  their `fetch`, XHR and WebSocket obey `connect-src`, and
  `importScripts` obeys `script-src`. A classic `<script src>` and an
  `EventSource` are checked again after a redirect.
  `navigator.serviceWorker.register()` needs a secure context and a
  scope under the script's directory.
* Security (extensions): an Adblock cosmetic filter whose selector holds
  `}`, `/*` or a trailing backslash is ignored instead of being pasted
  into the generated stylesheet, where it could inject rules. Match
  patterns and `urlFilter` wildcards are matched without recursive
  backtracking, which was exponential in the number of `*`s. Files an
  extension loads must resolve, after symlinks, inside the extension
  directory. `chrome.storage` parses and serialises JSON in C and uses
  intrinsics captured when the shim starts, so a page replacing
  `JSON.parse` no longer sees or rewrites the extension's storage.
* Security: the sandbox and hardening switches (`NS_NO_SANDBOX`,
  `NS_NO_SECCOMP`, `NS_NO_WIN32_MITIGATIONS`, `NS_ALLOW_ROOT`,
  `NS_REQUIRE_SANDBOX`) count as set only for a value other than empty,
  `0`, `false`, `no` or `off`. `NS_NO_SANDBOX=0` used to turn the
  sandbox off. The undocumented `NS_EARLY_JS_FILE` (run a local file as
  script in every page) and `NS_CAMERA_ALLOW` (grant every site the
  camera without asking) are gone.
* Security: `<input type="file">` no longer reads a file from disk
  because of an internal `data-nd-file-path` attribute. Nothing in the
  browser sets that attribute; the code was only reachable if a page
  managed to set an internal attribute, and then it would have read any
  path the renderer can open into `input.files`.
* Security: a `blob:` URL only resolves for documents of the origin
  that created it. The network-side resolver searched every page's
  blob table, so one site could read another site's object URLs if it
  learned the URL.
* Security: a function passed into a `ShadowRealm` through a wrapped
  function now reaches the realm as a wrapper created in that realm, as
  the proposal specifies. It used to arrive unwrapped, so code in the
  realm could reach the page's `Function` constructor through
  `f.constructor`. `ShadowRealm.prototype.evaluate` and `eval` inside
  the realm also obey a Content-Security-Policy without
  `'unsafe-eval'`.
* Security: classic scripts inside an `<iframe>` get the same checks as
  scripts in the top document. A frame loaded `<script src>` without
  blocking mixed content, without checking `integrity`, and without
  any Content-Security-Policy. The frame's own CSP now applies to its
  external and inline scripts, including the URL a script redirected
  to; `srcdoc` and `about:blank` frames inherit the embedder's policy.
* Security: a page can no longer reach the raw window of a cross-origin
  frame through the proxy that stands in for it. The proxy was built
  after page scripts had run, with the page's own `WeakMap`, `Proxy`,
  `Array.prototype.concat` and `__nsPostMessageFrom`, so overriding any
  of them handed the page the real frame window. It is now built from
  intrinsics captured when the realm is set up and kept under an
  engine-private name. Sandboxed and cross-origin frames also throw
  their own realm's `DOMException` for denied storage, and no longer
  get the parent's `document.timeline`, both of which led back to the
  parent's `Function`.
* Security: `fetch()` and `XMLHttpRequest` send a CORS preflight
  (`OPTIONS` with `Access-Control-Request-Method`/`-Headers`) before a
  cross-origin request with a non-simple method, header or content
  type, and fail the request unless the server allows its origin,
  method and headers. Before, a cross-origin `PUT`/`DELETE` or a
  request with custom headers reached the server unchecked. Successful
  preflights are cached in memory for `Access-Control-Max-Age` (5 s by
  default, 2 hours at most).
* Security: a navigation a page starts towards another origin now
  reports that page as its initiator. The renderer dropped the
  cross-origin referrer so the target would load in its own cookie
  partition, which also made the request look browser-initiated: a
  cross-site form POST went out with `Sec-Fetch-Site: none`, counted
  as user-activated, and carried `Origin:` of the target itself. The
  initiator now sets `Origin` and `Sec-Fetch-Site`, while cookies are
  still those of the destination site.
* Security: `CSSStyleSheet.cssRules` of a `<link>` stylesheet only reads
  back the sheet's text when it is same-origin with the document, and a
  cross-origin stylesheet must be served as `text/css` even in quirks
  mode. A quirks-mode page could link a cross-origin HTML or JSON
  response as a stylesheet and read the body verbatim.
* Security: the Safe Browsing "continue anyway" scheme only leads on to
  an `http:` or `https:` URL. A page could wrap a `file://` URL whose
  host matched its own and open a local file, since the stripped target
  was loaded with no referrer. The referrer and user activation now carry
  through to the target.
* Security: a web font whose SFNT table directory lists the same tag
  twice is refused instead of being rebuilt with the first table's bytes
  in the second table's slot.
* JavaScript: QuickJS fork synced with quickjs-ng master `270b8c9`; fixes an
  infinite loop in `unicode_script()` on allocation failure.
* CI: Gradle 9.8.2 in the Android and Java workflows and the Android wrapper;
  Android Gradle Plugin 9.4.1.
* Packaging: Arch Linux package `nordstjernen-browser` in `packaging/arch/` (PKGBUILD and
  .SRCINFO, ready for the AUR), documented in `docs/Arch.md`. It builds
  without warnings in a clean Arch chroot and passes namcap.
* Build: the sources that define `_GNU_SOURCE` now define it as `1`. SDL2
  over SDL3 (sdl2-compat, the `sdl2` package on Arch and other current
  distributions) adds `-D_GNU_SOURCE=1` to the compiler flags, and the
  different definition gave a redefinition warning in seven files, which
  fails a `--werror` build.
* Layout: a box with `aspect-ratio`, a definite `height` and an auto
  width now takes its width from the ratio, as CSS Sizing says. Only
  the other direction (height from width) was done, so such a box
  stretched to its container in normal flow and shrank to 0 px wide as
  a flex item, a float or an inline-block. Booking.com's hotel rating
  stars (12 px tall spans with `aspect-ratio: 1`) were all invisible,
  and the New York Times promo images were 0 px wide. A percentage
  height transfers when it resolves against a definite height, but not
  against a grid area.
* Text: a line no longer breaks after a `/` that is followed by an ASCII
  character, as in Chrome. The Unicode line breaking rules allow a break
  there, so `and/or`, `km/h`, paths and URLs wrapped after the slash,
  and the min-content width of such text came out too small.
  On Le Monde a photo credit `TROUILLARD/RCR ARQUITECTES` wrapped at the
  slash, which made the lifestyle section 11 px narrower than in Chrome.
* Layout: `grid-template-columns: subgrid` now places the subgrid's
  items on the parent's columns. The subgrid placed them as if it had a
  single column, so every item went into its own row, and the parent
  sized its columns without looking at those items. Items now resolve
  their lines against the columns the subgrid spans (nested subgrids
  too), and they contribute their sizes to the parent's column tracks.
  Mozilla's news list, a table of rows built from nested subgrids,
  showed each entry as a 200 px tall stack of lines instead of one row.
* Layout: text now flows beside a float whenever its first word fits in
  the space left, as CSS says. A line was moved below the float when
  that space was narrower than 260 px (or 40% of the container), so a
  headline next to a 496 px image in a 760 px card started under the
  image. Every Washington Post story card with its photo on the right
  showed the headline, blurb and byline below the photo.
* Paint: an image that fails to load, or has no source, no longer covers
  its box with an opaque white or light grey placeholder, so the
  element's own background and whatever lies behind it stay visible, as
  in Chrome (the ESPN story cards with a dark backdrop showed a light
  grey block). A sized image without alt text gets a thin silver frame
  and the broken-image icon when its request failed; one with alt text
  shows the icon followed by the alt text in the element's own font and
  colour. An image that is still loading paints nothing.
* Paint: `clip-path` basic shapes now clip like Chrome. `inset()` used
  only its first value, as a share of the smaller side, so
  `inset(0 100% 0 0)` hid nothing and `inset(135% 0 -100%)` clipped the
  wrong band; it now takes all four sides, percentages of the box's
  width and height, `calc()` and `round` corners. `circle()`,
  `ellipse()` and `polygon()` now measure from the border box, with
  `at` positions and circle percentages as the spec defines them, and a
  reference box keyword alone (`clip-path: padding-box`) clips to that
  box. A box with both `filter` and `clip-path` is clipped after it is
  filtered, so a blurred glow no longer spills outside its clip (the
  purple glow GitHub draws under its carousel showed through the video
  above it).
* Paint: an absolutely positioned element also takes the opacity,
  `clip-path`, mask and blend mode of a static ancestor when an
  `overflow` box sits between the two. That box does not clip the
  element, since it is not in the element's containing block chain, so
  the painter left the element outside the ancestor's group: text inside
  an `overflow: hidden` card escaped an `opacity` set on an inner
  wrapper. The part of the element inside the clipping boxes is now
  drawn in the ancestor's group, grouped with its other content as
  Chrome does, and the part outside them is drawn at the element's own
  place through the same effects; a scrolled box's offset is undone for
  both.
* Paint: the `drop-shadow()`, `hue-rotate()` and `opacity()` filter
  functions now work on elements, `filter` works on inline `<svg>`
  elements, and every function of a `filter` runs in its place in the
  list, blurs and shadows included. The element filter knew only
  grayscale, sepia, invert, brightness, contrast, saturate and blur, and
  skipped `<svg>` boxes altogether, so a `filter: drop-shadow(...)` card
  drew no shadow and a grayscale or hue-rotated SVG icon kept its
  colours; images knew `drop-shadow()` but blurred it about half as much
  as Chrome. The third length of `drop-shadow()` is now the standard
  deviation of the blur, as in Chrome, and the filtered area grows by
  the shadow's offset and blur.
* Paint: `backdrop-filter` is now drawn. The property was parsed but
  never painted, so frosted glass bars, blurred overlays and dimmed
  caption strips showed the page behind them unchanged (the Guardian
  card captions, Discord, YouTube and Apple headers). The painter now
  copies what is already drawn under the element's border box, runs the
  filter list over it and draws the result inside the element's
  rounded border box, under its background, clipped and masked with
  the element. As in Chrome, the blur reads only the area under the
  element and mirrors it at the edges. Filter functions in `filter` and
  `backdrop-filter` now also run in the order written, so
  `blur(20px) saturate(180%)` blurs before it saturates.
* Paint: `double`, `inset`, `outset`, `groove` and `ridge` borders are
  drawn in their own style. They were all painted as one solid line in
  the border colour. Double borders now show two lines with a gap, as
  wide as Chrome draws them, and the 3D styles shade each side darker
  or lighter with Chrome's colour rules, including the grey pair Chrome
  uses when the border colour is `currentcolor`. Buttons and fields that
  keep their native appearance still get a flat border, as Chrome draws
  them natively.
* Paint: a horizontal rule (`<hr>`) is drawn once. Its default style was
  a 1px grey background with 12px margins, and the painter added a
  second rule 4px below it whenever the rule had no border, so every
  plain `<hr>` showed two lines, and so did styled ones such as the BBC
  section dividers (`border-width: 0; height: 2px; background: …`). The
  rule now uses the HTML default style (a 1px inset border in grey, 0.5em
  margins) and paints only what its CSS asks for. The `color`,
  `noshade` and `size` attributes map to the same properties as in
  Chrome.
* Performance: a web font that finishes loading no longer rebuilds the
  whole font map. Each arrival threw away every font, face and coverage
  table the text library had built and listed all installed fonts again,
  which was 12% of the renderer's busy time on The New York Times, where
  57 fonts arrive. The new font's faces are now added to the map that is
  already there, and only the cached font matches are dropped, so text
  still switches to the font as soon as it arrives. On frozen copies of
  CNN, The Guardian and The New York Times the main-thread CPU of a
  settled load drops by 16%, 15% and 13%. Builds that link the system
  Pango keep the full rebuild.
* Crash fix: a page parked in the back-forward cache could still run an
  async script, and the script's synchronous fetch runs a nested main
  loop. If the tab was closed or navigated during that fetch, the parked
  page was freed under the running script, and the browser crashed when
  the fetch returned (espn.com, which redirects to a regional edition,
  crashed on 3 of 5 headless loads). A tab's renderer session now counts
  as busy while any of its pages, parked ones included, is inside such a
  fetch, so closing or navigating the tab waits until the fetch ends.
* JavaScript: `TimeRanges.start()`, `TimeRanges.end()` and
  `XPathResult.snapshotItem()` now convert their index the way WebIDL
  converts an `unsigned long`: `undefined` and `NaN` are 0 and a
  fraction is truncated. They used `Number()`, so `start(undefined)`
  threw `IndexSizeError`. TikTok's player logs its buffered ranges with
  `Array.from(Array(n)).map(e => r.start(e))`, which passes `undefined`;
  the throw aborted `endOfStream()` and the player fell back to its
  slower path (3 errors on a load). Calling `start()` or `end()` with no
  argument is now a `TypeError`, as in Chrome.
* JavaScript: the `RangeError` thrown by `toFixed()`, `toExponential()`
  and `toPrecision()` for an out-of-range digit count now carries
  Chrome's message (`toFixed() digits argument must be between 0 and
  100`) instead of "invalid number of digits". The detectIncognito
  library, used by CNN, tells engines apart by the length of the
  `(-1).toFixed(-1)` message: 51 is Chrome, 44 Safari, 25 Firefox. With
  24 it recognised none and every CNN load ended in an unhandled
  rejection, "detectIncognito cannot determine the browser".
* Service workers: a service worker's global scope now has
  `self.serviceWorker`, the `ServiceWorker` object for the worker itself
  with its `scriptURL` and `state`. Its `registration` now moves the
  worker through `installing`, `waiting` and `active`, and the worker
  gets `statechange` events, as the page side already did. AliExpress's
  service worker reads `new URL(self.serviceWorker.scriptURL).hostname`
  at start-up and logged a `TypeError` on every load.
* Web storage: the `storage` event now reaches the windows the HTML
  standard names and no others. The main window received the events
  for its own `localStorage` and `sessionStorage` writes; listeners that
  a frame added with `addEventListener('storage', …)` were never called;
  and every window saw the writer's `Storage` object as `storageArea`
  instead of its own. Temu watches `storage` events for oversized
  values and reported each of its own writes as "storage set too long!"
  (one error on every load). The static webstorage event tests of WPT go
  from 14 of 21 to 27 of 30 subtests, with two files that never finished
  now running to the end.
* Frames: an iframe's window now gets the browser's own built-in
  functions even when the parent page has replaced them. A new frame
  copied its platform globals from the parent window as they were at
  that moment, so a parent's `window.Image = function (w, h) {…}`
  became the frame's `Image`, and as an anonymous function it was
  copied as a function that cannot be called with `new`. ESPN's consent
  manager replaces `Image` in the page and builds tracking pixels with
  `new Image` inside a frame: two "not a constructor" errors on every
  load. The original functions are now recorded when the document's
  globals are installed, and frames copy those.
* Layout: line boxes now follow the CSS inline model the way Chrome
  builds them. Every line in a standards-mode block starts from the
  block's strut, so a line whose text all sits in a smaller span, a
  `<sup>` or a `vertical-align: 3px` span grows like it does in Chrome
  (a 12px span in a 16px/20px block: 21 px, was 20). Ascent and descent
  are rounded to whole pixels and the half-leading above the text is
  floored, so a 21.6px strut beside a 22px link gives a 22.59 px line,
  not 22. Bidi isolate characters around an inline `<h3>` or `<p>` no
  longer carry that element's line height with the parent's font, and a
  `line-clamp` ellipsis keeps its line height. On the AP News front page
  every promo title was 1 px short per line and the page drifted 54 px
  by the photo section; it now lines up with Chrome.
* Web storage: a cross-origin frame now has its own `localStorage` and
  `sessionStorage` instead of a `SecurityError` on access. Each frame
  gets empty storage areas that live as long as the frame, are never
  written to disk and never shared with the page or another frame, and
  their changes fire no `storage` events elsewhere. Chrome gives such a
  frame (partitioned) storage, and frames that assume it is there broke:
  the my.foxnews.com account frame on foxnews.com threw "The operation
  is insecure" from its load handler. Sandboxed frames without
  `allow-same-origin` still get the `SecurityError`, and `indexedDB`
  stays unavailable in cross-origin frames.
* Frames: `document.write()` from a script that a frame's parser runs
  now inserts the markup after that script, and a written `<script>`
  runs before the frame's next script, as in a top-level page. The
  frame document treated it as a write after loading: it emptied the
  document and kept the markup for a `document.close()` that never
  came. The my.foxnews.com account frame writes the script that defines
  `FNC.ISA`, so it ended up with an empty document and no
  `ISA.provider`.
* Web storage: every `localStorage` key and value now survives a
  restart. Keys were written to disk as raw key-file names, so a key
  with `=`, a leading or trailing space or an empty name was dropped
  with a GLib warning (14 of them on an espn.com load), and a key with a
  line break corrupted the file, so the next session lost the origin's
  whole storage. A value that was not valid UTF-8, such as a string
  with a lone surrogate, was dropped on load. Keys and values are now
  percent-escaped in a new `[items]` group; files in the old format
  still load and are rewritten in the new one.
* Layout: `fr` rows in a grid whose height is auto now share one flex
  fraction. Each `1fr` row took the height of its own content, so
  `grid-template-rows: 1fr 1fr` gave rows of 108 and 117 px where Chrome
  makes both 117, and `1fr 2fr` did not keep the 1:2 ratio. The rows now
  grow to the largest base size per `fr`, as CSS Grid's "find the size of
  an fr" step does for an indefinite height. The Guardian's newsletter
  cards, PayPal's image frames and Le Monde's teaser rows line up with
  Chrome.
* Performance: reading `document.fonts` no longer lays out the page.
  The getter flushed layout on every access so that `ready` and
  `status` would know which web fonts the page needs, and the engine's
  own setup code reads `document.fonts` for every document before any
  script runs, so each load laid out the page once during setup and
  again for its first paint. `ready` and `status` are now getters that
  flush layout when they are read, so they resolve and report exactly
  as before; getting `document.fonts` itself, `check()`, `add()` and
  the event handlers no longer flush. `loadingdone` still fires when
  the pending web fonts finish loading. On frozen copies of AP News,
  claude.ai, CNN, ESPN and IMDb the main-thread CPU to first paint
  drops by 14%, 16%, 12%, 11% and 11%.
* JavaScript modules: a bare specifier such as `import 'react'` that no
  import map maps is now a `TypeError` ("Failed to resolve module
  specifier"), as in Chrome. It was resolved as a path relative to the
  importing module and fetched: ESPN's Disney player bundle imports
  `react`, so each load requested `…/dist/react` from the CDN, got an
  XML 403 page and failed with a MIME type error instead.
* Frames: a cross-origin window and its `location` now follow the HTML
  rules for cross-origin access. `then` and the `Symbol.toStringTag`,
  `Symbol.hasInstance` and `Symbol.isConcatSpreadable` keys read as
  `undefined`, and every other member outside the allowed list throws
  a `SecurityError`, including `in` checks and property descriptors.
  Reading `then` used to throw, so resolving a promise with a
  cross-origin window (`resolve(iframe.contentWindow)`) rejected with
  "Blocked cross-origin frame access"; Le Monde's forecast SDK does
  that with its storage frame. A cross-origin `location.hostname` read
  `undefined` instead of throwing, and `location.assign` was callable.
* JavaScript: the engine passes test262 main as of 2026-10-13
  (`d53ebc8b`, 102,988 test runs, 0 failures). The tests added since
  July, such as the Intl.Locale info getters, iterator chunking and
  `using` at the top level of a module, pass unchanged.
  `docs/quickjs-ecma-specification-compliance.md` states the current
  baseline and lists the staging and Atomics work in its table.
* Layout: an `<img>` with no source and only one specified dimension is
  now empty in the other, as in Chrome. Without `src`, `srcset` or a
  `<picture>` source with a `srcset`, there is no image to give it a
  size, but the engine made it square, so a lazy-loading placeholder
  with `width: 100%` was as tall as it was wide. On ESPN the video cards
  of the news feed grew from 353 to 628 px and the feed ran 64 px long.
* CSS: the `background` and `mask` shorthands now accept a three- or
  four-value position with edge offsets, such as
  `background: url(logo.svg) no-repeat right .5rem top .5rem, #0079c8`.
  The offsets were handed to the position longhands as text they could
  not parse, so the whole declaration was dropped: no background colour,
  and the images repeated from the top left corner (the El País sponsor
  labels showed scraps of their logos on white instead of a blue bar).
* Layout: in a column flexbox, an item with `width: fit-content` (or
  `min-content`, `max-content`) is no longer stretched to the line, and
  an item with `margin-left` or `margin-right: auto` shrinks to fit and
  is pushed aside by that margin. The stretch relaid the item and reset
  its `margin-top: auto` to 0, so on the Guardian front page every card
  timestamp sat under its headline instead of at the bottom of the
  card; cross-axis auto margins only moved the item to the start.
* CSS: `em`, `rem`, `ex`, `ch` and viewport units now resolve in every
  layer of a layered value, such as the second image of
  `background-position: 8px 8px, calc(100% - .5rem) .4375rem`. Only the
  first layer was converted to pixels, and the painter read the others
  as if the font units were zero, so a second background image sat in
  the corner instead of half a rem inside it and a `background-size` of
  `10em` in a later layer was drawn 10 pixels wide. A `background-size`
  with one `auto` side (`2em auto`) is now resolved as well.
* Paint: `overflow-x: clip` with `overflow-y: visible` (and the other
  way round) now clips only the axis that asks for it. The painter
  clipped both axes whenever either one clipped, so content that sticks
  out above or below such a box was cut off. On Canva the hero gradient
  starts 80px above its `overflow-x: clip` wrapper, behind the
  transparent header, and the header area came out white with its white
  menu text invisible. A `hidden`, `scroll` or `auto` axis still clips
  both, since the other axis then computes to `auto`.
* Layout: `letter-spacing` set on an inline element now applies. Only
  the block's own letter spacing reached the text, so a span such as
  AP News's `text-transform: uppercase; letter-spacing: 1px` timestamps
  ("45 MINS AGO") and the New York Times section labels were set tight
  and 6 to 11 px too narrow. Each element whose letter spacing differs
  from its parent's now carries its own, atomic inlines inside it keep
  none, and the shrink-to-fit width leaves room for the largest spacing
  so the text does not wrap early.
* Paint: an absolutely positioned element now takes the opacity,
  `clip-path`, mask, blend mode and stacking order of a static ancestor
  that sits between it and its containing block. The layout tree hangs
  such an element under its containing block, so the painter drew it
  outside the ancestor's group: text inside an `opacity: .3` wrapper
  showed at full strength, and an absolutely positioned caption inside a
  flex item with `z-index: 1` was drawn under a `z-index: 1` gradient
  that comes earlier in the page (the IMDb trailer captions looked
  dimmed). The painter now draws such an element inside that ancestor,
  unless a box in between clips, scrolls or transforms its contents.
* Text: the shape cache no longer serves a short item as a word inside
  a longer one. An item that has no space to be cut at, such as "Hub "
  before an element in another font, is stored whole, and it was stored
  under the same key as a word shaped between two others. Its trailing
  space was shaped with nothing after it, so served inside "q&nbsp;Hub
  To" it missed the kerning against the "T" and came out 0.6 px too
  wide at 20 px in AliExpress's TT Norms Pro, and
  `NS_PANGO_SHAPE_CACHE=verify` reported the mismatch. Items stored
  whole are now keyed apart from pieces, as the pieces at an item's
  ends already were.
* Text: the shape cache no longer serves a piece that ended an item in
  the middle of another one. A trailing space shaped at the end of an
  item ("See " before a link) has nothing to kern against, but the same
  bytes inside a longer item are kerned against the next word, and the
  cached piece brought the unkerned width with it. Text came out up to
  0.6 px too wide, enough to wrap a label that fits in Chrome ("FROM
  THE ATHLETIC" on the New York Times front page), and
  `NS_PANGO_SHAPE_CACHE=verify` reported mismatches on the New York
  Times and PayPal. Pieces at an end of their item are now keyed apart
  from the rest.
* Performance: a font family that is not installed no longer makes
  fontconfig compare every installed font. For each such name (a CJK
  font on a Western system, a vendor font, an entry deep in a fallback
  list) the engine asked fontconfig for its best match to learn whether
  a metric-compatible alias, such as Liberation Sans for Arial, is
  installed, and each match took about a millisecond. The engine now
  keeps an index of the installed family names, rebuilt when a web font
  is added, and answers from it whenever the match is decided by the
  family name alone; a pattern that asks for color or another property
  that fontconfig ranks above the family still goes to fontconfig. The
  alias found is the same for all 730 family names on the 58 frozen
  sites. The frozen claude.ai page needs 14% less main-thread CPU to
  first paint, and CNN, ESPN and The New York Times retire 1% to 2%
  fewer instructions.
* Layout: a float that follows a block now starts below that block's
  bottom margin. It was placed against the block's border edge, as if
  the margin did not exist until the next in-flow block claimed it, so
  on AP News the play icon of every video card rode 10 px up into the
  headline. Chrome resolves the margins collapsed so far before it
  places the float, which is what the engine now does too.
* Text: `letter-spacing` is now added after every character, the last
  one included, as Chrome does. The text library split it around each
  character and trimmed it at the start and end of every line, so
  letter-spaced text was one spacing narrower than in Chrome and began
  half a spacing to the right inside a line; "abc" at 3 px came out
  26.4 px wide instead of 28.4. The shrink-to-fit widths that added the
  spacing back as slack no longer need to.
* Performance: an absolutely positioned element inside another one no
  longer costs two hash lookups per box of its containing block. Its
  static position comes from a walk over that block's boxes, and each
  step looked up the node's place in document order and tested the box
  against a hash of the element's ancestors. Each box now keeps its
  node's preorder rank and subtree end for the current layout, so the
  ancestor test is two comparisons, and the position keyword is checked
  once per style. The Speedometer complex-DOM pages lay out about 690
  such elements per layout, close to 500,000 walk steps: on Speedometer
  3.1, TodoMVC-React-Complex-DOM is 22% faster, Svelte 21%, Preact 19%,
  ES6 14%, Lit 11% and Angular 10%.
* Layout: an absolutely positioned element inside a table section is
  now laid out. Positioning blockifies a `<tr>`, and the row collector
  queued an absolute element only while it still counted as a row, so
  an absolutely positioned row, or any absolutely positioned child of a
  `<tbody>`, got no box at all: it never painted and script saw a 0 x 0
  rect. Wikipedia collapses navbox rows with `hidden=until-found` plus
  `position: absolute; width: 0`, and Chrome still lays their cells out
  at their min-content width, which is what scripts and the sitebench
  probe read. The visible page does not change.
* Layout: an `<svg>` with a `viewBox` but no width or height now takes
  the width of its containing block and the height its aspect ratio
  gives, as in Chrome. When the containing block also had a definite
  height the engine stretched the SVG to fill both, so a square icon in
  a 186 x 136 tile became 186 x 136 instead of 186 x 186 and its
  drawing shrank to the tile's height. Bing's carousel icons and the
  icons on Apple's product pages now size like Chrome's.
* Performance: a regular expression made of alternatives, such as
  `/<script|<style|<link/i`, now skips the positions where none of them
  can start. The search already jumped to the next possible first
  character of a pattern with a single start, but an alternation ran the
  matcher at every position of the string. jQuery tests that pattern
  against every string given to `.html()`, and on Speedometer 3.1
  TodoMVC-jQuery this search was about a quarter of the run: the suite
  is now 18% faster and runs 30% fewer instructions.
* Performance: finding the `Attr` object of an attribute no longer
  scans every `Attr` object the page holds. The engine keeps each one so
  the same object comes back for the same attribute, but kept them in
  one list, scanned to find one and scanned again to drop an element's
  objects when the element is freed. `document.importNode()` gives every
  imported attribute its new owner document, which creates its `Attr`
  object, so on TodoMVC-WebComponents the list grew with every item and
  each iteration was slower than the one before. The objects are now
  kept per owner element. On Speedometer 3.1, TodoMVC-WebComponents is
  29% faster over its 10 iterations and runs 20% fewer instructions.
* DOM: `getBoundingClientRect()` and `getClientRects()` on an inline
  element inside a transformed block now include that transform. The
  inline path walked the boxes adding up offsets and scroll positions
  but never applied an ancestor's `transform`, `translate`, `rotate` or
  `scale`, so a link in a `translateY(-50%)` header or a scaled card
  reported the place it would have without the transform. Each rect is
  now mapped through the transforms of the boxes above it, the same way
  block boxes are. Across the frozen sitebench snapshots 252 more
  elements match Chrome, 85 of them on WhatsApp.
* Text: a `white-space: nowrap` link, form field or button no longer
  wraps after an en dash, a soft hyphen, a `|` or a zero-width space.
  The engine marks such ranges with Pango's `allow_breaks=false`, which
  removes ordinary breaks but keeps those after dashes and word
  dividers, so "Pale Moon 3.6.29–3.6.32" split at the dash. CSS `nowrap`
  suppresses every soft wrap opportunity, so the text library now keeps
  only mandatory breaks in such a range. On Wikipedia's collapsed navbox
  rows the cells now take Chrome's widths: 162 more elements match on
  top of the table row group fix.
* Layout: `filter`, `backdrop-filter`, `contain: paint` (also `layout`,
  `strict` and `content`), `content-visibility`,
  `transform-style: preserve-3d`, `offset-path`, and `will-change` naming
  one of these or a transform property now make an element the
  containing block of its absolutely and fixed positioned descendants,
  as in Chrome. Only `transform` and `perspective` did, so a positioned
  child of a blurred wrapper was placed against an outer box and painted
  outside the blur, sharp. As in Chrome, `filter` does not do this on the
  root element, the transform and containment properties do not do it on
  a non-replaced inline box, and `will-change: position` does it for
  absolutely positioned boxes only.
* Performance: `String.prototype.split()` with a regular expression no
  longer calls `exec()` at every position of the string. The
  specification splits with a sticky copy of the pattern tried at each
  index, and each try read and wrote `lastIndex` and built a match
  array. When the copy is a plain `RegExp` with the built-in `exec()`,
  the engine now searches for the next match directly, with the same
  first-character skipping as other searches. The pieces, captures and
  legacy `RegExp.$1` values do not change. CodeMirror splits its
  document of about a million characters into lines this way: on
  Speedometer 3.1, Editor-CodeMirror is 38% faster and runs 30% fewer
  instructions.
* Layout: a border whose style is `none` because nothing set one now
  takes no space. Layout zeroed a side only when `border-style` was
  written out as `none` or `hidden`; with no style value at all, which
  is what the initial value, `initial` and `unset` leave, the width
  still counted. `border: unset` (which also sets the width to
  `medium`) therefore added 3 px on every side, and a bare
  `border-width: 6px` added 6 px, although nothing was drawn. On El País
  a 12-column grid reset this way lost 6 px and every card moved;
  across the frozen sitebench snapshots 249 more elements match Chrome,
  117 of them on eBay and 105 on El País.
* Layout: an absolutely positioned child of a flex container resolves a
  percentage width against the container's padding box. Block layout
  took every child of a row flex container for a flex item and used the
  container's content width as the base, so a `width: 100%` overlay in
  a flex container with 8 px padding came out 16 px narrow. An absolute
  child is not a flex item, and its containing block is the padding
  box. Across the frozen sitebench snapshots 67 more elements match
  Chrome, 38 of them in IMDb's poster overlays.
* Performance: a regular expression that starts with a character class,
  such as `/[ \t\r\n\u000c]+/g` or the one Handlebars tests every
  value against before escaping it, no longer tests all 256 byte values
  against the class on every `exec()`. The search skips positions that
  cannot start a match, and building that table cost far more than the
  search itself on short strings. A class without the `i` flag now sets
  its ranges directly, and a case-insensitive first letter adds itself
  and its other case. On Speedometer 3.1, Editor-TipTap is 15% faster
  and TodoMVC-jQuery 26% faster.
* Performance: canvas colors written as hex or as `rgb()`/`rgba()` with
  plain numbers are parsed once instead of on every use. Each `fill()`
  and `stroke()` parsed `fillStyle`, `strokeStyle` and `shadowColor`
  again with the full CSS color parser, and each assignment to them
  parsed the value and printed it back with `printf`. A small
  per-thread table now remembers the last such colors; named colors,
  `light-dark()`, `currentcolor` and other forms that can depend on the
  color scheme or the element are still parsed every time. Chart.js
  sets these colors before every bar and line: on Speedometer 3.1,
  Charts-chartjs is 29% faster and runs 19% fewer instructions per
  iteration.
* Performance: `String.prototype.replace()` with a global regular
  expression and a replacement string no longer calls `exec()` once per
  match. Each call read and wrote `lastIndex` and built a match array,
  which the replace loop then read back. When the regular expression is
  a plain `RegExp` with the built-in `exec()` and the replacement has no
  `$` pattern, the engine now runs the matcher in one loop and appends
  the pieces directly; `lastIndex` and the legacy `RegExp.$1` values end
  as before. ProseMirror collapses the whitespace of every text node
  this way: on Speedometer 3.1, Editor-TipTap is 13% faster.
* Layout: an inline-block is never narrower than its min-content.
  Its shrink-to-fit width was the smaller of its max-content and the
  available width, without the min-content floor, so an inline-block
  holding a `nowrap` flex row or fixed-width items wider than the line
  was squeezed to the line width while its content overflowed. ESPN's
  scores strip is a row of such inline-blocks; each league was cut to
  1,120 px and every league after it moved left. Across the frozen
  sitebench snapshots 171 more elements match Chrome, 108 on ESPN.
* Paint: an element with both `opacity` below 1 and a `mask-image` is
  drawn with its opacity. The painter composited the masked group
  through the mask alone, so `opacity: .5` with a fading mask drew the
  element at full strength. The mask is now multiplied by the opacity.
* Layout: a link around an absolutely positioned image stays inline.
  An inline element that held block-level media became a block, and
  the test for media ran before the test for `position`, which
  blockifies an absolute `<img>` or `<video>`. The link then broke the
  line it sat in and its rect covered the whole containing block. An
  out-of-flow child no longer makes its parent block-level, and an
  inline left with nothing in flow reports the zero-height rect of its
  phantom line, as Chrome does. Across the frozen sitebench snapshots
  94 more elements match Chrome, 75 of them in eBay's video cards.
* Paint: an image, canvas or other box without children that has
  `transform-style: preserve-3d` or `perspective` is drawn again. The
  painter made such a box the root of a 3D scene, drew only the
  background of a block root and then the scene's children as 3D
  planes, so a childless root drew nothing at all: Discord's floating
  magnifier and other `preserve-3d` images were missing. A box without
  children now paints as an ordinary (possibly 3D-transformed) box,
  since neither property changes how it looks.
* Performance: finding an element's `id`, and checking whether a node
  is a shadow root, no longer scans the attributes of elements that
  have neither. Tree walks ask every element for its `id` and every
  child whether it is a shadow root, and each answer compared the names
  of all the element's attributes. A `window` property that is not a
  global, such as Lit's `litNonce`, falls through to a walk of the
  whole document for an element with that `id` whenever the tree
  changed since the last lookup. Each element now keeps two flag bits,
  set when an attribute named `id` or the internal shadow-root marker
  is added and recomputed when one is removed, and the walks test them
  first. On Speedometer 3.1, TodoMVC-Lit-Complex-DOM is 13% faster and
  TodoMVC-JavaScript-ES6-Webpack-Complex-DOM 5% faster.
* Performance: text measurements are now cached for pages that set
  `tab-size` and for runs that hold an inline-block or image. The cache
  of measured text left out every layout with tab stops, which a
  numeric `tab-size` gives to all text on a page that sets it on the
  root, as AP News does, and every layout holding the placeholder of an
  inline atomic box. The key now records the tab stops and the
  placeholder rectangles, which are all a measurement reads of them. On
  a frozen copy of AP News every text measurement was a miss; now 82% of
  them are hits and the main-thread CPU to first paint drops by 6%.
* Paint: a `background-image: url(...)` on an inline element such as a
  link or a `<span>` is drawn. Only gradients and the backgrounds of
  form controls reached the inline painter, so the icon Wikipedia puts
  after every external link, and any other inline icon set as a
  background, was missing. The inline element now records its first
  image layer like a form control does, and every such image of a line
  box is fetched, not only the first one.
* Paint: a positioned inline-block, inline-flex or other atomic inline,
  or one that starts a stacking context, is painted with the positioned
  boxes of its stacking context, in its `z-index` order, as CSS 2
  Appendix E orders them. It was painted with the line's text, before
  every positioned box of the stacking context, so a `z-index: 2`
  inline-flex holding Naver's AI search icon was covered by a white
  `transform`ed pill that comes before it in the page, and the
  headlines of CNN's video cards were hidden under the card image.
* Paint: an element with `transform-style: preserve-3d` that starts a
  3D scene now keeps its own 3D transform. The painter applied that
  transform only when it was a flat 2D one, so a card with
  `transform: rotateY(40deg)` and no perspective above it was drawn
  unrotated, at full width, with its faces. The element's background is
  now drawn as a plane of the scene through its transform, and its
  children are drawn through it as well.
* Layout: grid line names of 24 characters or more now work. Each name
  was kept in a 24-byte buffer and a longer one was dropped, so an item
  placed on it (`grid-area: content-toggleable / content`) fell back to
  the wrong row. On the Guardian front page the content of every section
  started below the section title instead of beside it, so each section
  was 20 to 100 px too tall and the page 1,190 px too long. Names are
  now interned strings with no length limit.
* Performance: reading a name that is not a global no longer searches
  the whole document. A property missing on `window` falls through to
  its named properties, the elements with that `id`, and each such miss
  walked every element of the page. The engine's own setup code reads
  about 500 of these names on every load. The document's id index now
  records when it was last rebuilt from the tree, and any insertion,
  removal or `id` change makes it stale; while it is current, a miss is
  answered from the index alone. `getElementById()` and
  `querySelector('#id')` misses take the same path. Which names resolve
  does not change. On frozen copies of IMDb, CNN, AP News and The New
  York Times the main-thread CPU to first paint drops by 21%, 19%, 10%
  and 9%.
* Frames: a `MessagePort` inside an iframe that is itself inside an
  iframe now receives proper `message` events. The engine records each
  frame's Event interfaces when the frame starts, but a nested frame
  copied that record from its parent frame instead of from the page the
  frame's globals were cloned from, so the copies did not match its own
  objects. Its port events then had no `MessageEvent` prototype: `data`,
  `type` and `target` read as `undefined`. reCAPTCHA, which talks to its
  anchor frame over a port, threw "SyntaxError: unexpected token:
  'undefined'" eight to ten times on PayPal, ESPN and AliExpress.
* Layout: a float that follows text ending in `<br>` now starts on the
  line after the break. It was placed beside the text's last line, so
  phpBB topic lists (the freeciv forum) drew each "by author » date"
  line on top of the topic title.
* Performance: a relayout no longer restyles the whole page because a
  container query container changed size. Only elements whose style read
  a container (a matching `@container` rule or a `cq*` unit) are
  recomputed, plus descendants whose inherited values change. An empty
  container map now counts as no map, so a page that has `@container`
  rules but no containers keeps its styles too. In the same way, when a
  web font finishes loading, elements whose style used `ex`, `ch`, `cap`
  or `ic` are recomputed; before, an incremental restyle kept the
  lengths measured with the fallback font. On frozen copies of
  nytimes.com, apnews.com and weather.com the main-thread CPU of a load
  drops by 42%, 48% and 53%.
* Performance: a rule whose subject is `:is()` or `:where()` is no longer
  tested against every element when some of its arguments can never
  match, such as `.btn:-moz-focusring`. The rule index skips those
  arguments and files the rule under the others' class, id, tag or
  attribute, and drops it when none is left. CSS nesting wraps parent
  lists in `:is()`, so one vendor-prefixed parent selector put the whole
  rule in the list checked for every element: 74 such rules on
  nytimes.com doubled the selectors tried per element.
* Performance: computed values of custom properties registered with
  `@property` are remembered during a style pass when they do not
  depend on the element. A value with no font-relative, viewport,
  container or `currentcolor` reference, such as an initial value of
  `0px`, was parsed again for every element, and each element first
  measured its font for the `lh` unit. Pages built with Tailwind 4
  register dozens of such properties: the style time of a weather.com
  load drops by about 14%.
* Layout: the min-content and max-content widths of a grid container now
  come from its column tracks, as CSS Grid sizes them. The min-content
  width ignored every track unless all of them had a fixed size and fell
  back to the widest item, so a `430px 1fr` grid could shrink to its
  text, while an item with `min-width: 0` and long `nowrap` text forced
  its `1fr` track to the full text length. The max-content width put
  items in columns by document order and ignored spans and `fr`.
  Percentage tracks now count as `auto`, an `fr` track takes its items'
  minimum contribution, a fixed track keeps its size and spanning items
  share their size across their tracks. On Le Monde the lifestyle
  section was 2005 px wide instead of 615 px and ran off the right side
  of the page.
* Network: a `HEAD` request from `fetch()` or XMLHttpRequest no longer
  fails when the server sends a `Content-Length`. The method was passed
  to curl as a plain custom verb, so curl waited for a body that a HEAD
  response never has and reported "end of response with N bytes
  missing" (or "transfer closed with N bytes remaining"), and fetch
  rejected with that `TypeError`. LinkedIn checks its static files with
  HEAD requests and retried each failure, which logged about a thousand
  unhandled rejections on one load. HEAD now asks curl for headers only,
  and the response resolves with its status and headers and an empty
  body, as in Chrome.
* Shadow DOM: setting `textContent`, `innerHTML`, `innerText` or
  `setHTMLUnsafe()` on a shadow host, or calling `replaceChildren()` on
  it, no longer throws its shadow root away. The engine keeps the shadow
  root next to the host's children, and these "replace all children"
  paths removed it with them, so the component's shadow content vanished
  and a MutationObserver saw the `ShadowRoot` in `removedNodes`. Reddit's
  observer called `matches()` on it and failed on every load. Only the
  light children are replaced now, as in Chrome.
* Layout: an absolutely positioned grid or flex container with a
  percentage `height` now gives its rows and items that height. The box
  itself got the right height from its containing block's padding box,
  but its own layout resolved the percentage again against the parent's
  `height`. Under the common aspect-ratio pattern (`height: 0` and a
  percentage `padding-top` on the parent) that came out as 0, so a
  `1fr` row, a `flex: 1` item and every `height: 100%` below them
  collapsed to nothing. On Canva the image of every promotion card
  collapsed this way. The percentage now resolves against the same
  containing block during the box's own layout, as in Chrome.
* Audio: pages now hear back from the audio player. The helper process
  that decodes `<audio>` reported duration, position and the end of
  playback, but the window threw those reports away, so a page never got
  `canplaythrough`, `timeupdate` or `ended`. `load()` also never started
  fetching, so a page that calls `play()` from its `canplaythrough`
  handler (the click sounds on kabesalod.de) stayed silent. `load()` now
  opens the file in the helper, and its reports reach the page as the
  usual media events, including for `new Audio()` elements that are not
  in the document. FLAC and WAV files play too, and the LGPL FFmpeg
  build used for Windows releases includes their decoders.
* SVG: `<use href="sprite.svg#icon">` now draws symbols from an external
  SVG file. Only references inside the same document worked, so icon
  sets served as one sprite file (the navigation icons on midzer.de, the
  arrow on kabesalod.de) were left blank. The sprite is fetched once per
  page, parsed and kept, and the page repaints when it arrives; as in
  other browsers, only same-origin http(s) sprites are followed.
* Intl: `Intl.NumberFormat` now picks the plural form of a unit or
  currency name from the whole number, not from the digits shown before
  the exponent. With scientific, engineering or compact notation,
  `1E4 bit`, `1K byte` and `1E4 euro` became `1E4 bits`, `1K bytes` and
  `1E4 euros`, as in Chrome. The formatjs polyfill checks exactly this
  (`"1E4 bits"`) to decide whether the browser's `NumberFormat` is
  complete; it replaced ours, and a mismatched polyfill then threw
  "TypeError: not a function" eight times on each IMDb load. The compact
  pattern itself still follows the shown digits (`1 million` in French).
* WebGPU: a page can no longer abort the browser with a bad descriptor.
  wgpu-native panics, and the whole process aborts, when it gets a
  texture format it does not know, a missing shader module, a
  bind-group-layout entry without a binding type, a zero view or binding
  size, an "internal" error scope and a few other values. The binding
  passed such values through unchecked, so TikTok, whose GPU probe tries
  the misspelled format `etc2-rgb8-unorm`, aborted on 7 of 10 loads.
  Texture formats, view dimensions, aspects, binding types and vertex
  formats are now checked like Chrome does, and an unknown value throws a
  `TypeError`. The other cases throw a `TypeError` or are handled before
  they reach wgpu-native.
* Layout: an image or video now contributes its `max-width`/`min-width`
  limited width to the intrinsic size of the box around it. A flex item
  holding a `<video width="2304">` with `max-width: 100vw` was sized to
  2304 pixels and, centred by its flex container, pushed the whole page
  half off-screen to the left (midzer.de). An image whose `max-width` is
  a percentage now also contributes nothing to its container's
  min-content width when it sits inline, as CSS Sizing requires, so
  `1fr` grid columns of thumbnails shrink to fit instead of staying at
  the images' natural width (the kabesalod.de gallery).
* CSS animations run at the display's frame rate again. The window
  capped page animations at 60 frames a second by dropping any frame
  that came less than exactly 1/60 s after the last one, but a 60 Hz
  display's frame times jitter around that value, so about every other
  frame was dropped and an animation alternated between 60 and 30 frames
  a second (around 40 on average). Sliding marquees and other moving
  animations stuttered visibly. The cap now allows a quarter frame of
  slack, so a 60 Hz display gets every frame.
* Text: a paragraph without a `dir` attribute or `direction: rtl` now
  runs left to right, as CSS says. The direction was guessed from the
  first strong letter, so a line that began with Arabic, Hebrew or
  Syriac text (even inside a `<bdi>`) was laid out right to left and
  pushed against the right edge. On the Wikipedia portal every
  right-to-left language name in the language lists sat at the right
  side of its column. Such lines now start at the left edge as in
  Chrome; `unicode-bidi: plaintext` still takes the direction from the
  text.
* Text: a fallback font no longer moves or stretches a line by the wrong
  amount. With a fixed `line-height`, the line height was centred on the
  fallback font's own ascent and descent, and every run after the first
  was moved onto the baseline of the first run's script (for example the
  ideographic baseline after Chinese text). A list item with a Syriac or
  Chinese name came out up to 2 px taller than its 23.8 px line height,
  so the language lists on the Wikipedia portal broke into columns at
  the wrong entries. The line height is now laid out around the
  element's first available font and all horizontal text sits on the
  alphabetic baseline. With `line-height: normal`, a taller fallback
  font (emoji, Myanmar or Syriac text) still grows the line to fit its
  glyphs, as in Chrome.
* Layout: a box with `contain: layout` (or `content` or `strict`) now
  has no baseline when it is aligned in a line or in a flex row, as the
  CSS containment spec says. An inline-flex or inline-block with
  `contain: content` was aligned on the baseline of its text, so its
  line was only as tall as the box. Chrome puts the bottom edge of the
  box on the baseline instead, which leaves room below it for the
  line's descent. GitHub's footer links, which are such boxes, were
  5 px closer together than in Chrome.
* Layout: a `<body>` with `overflow-x: hidden` (or any overflow other
  than visible) no longer keeps its first child's top margin inside it
  when the `<html>` element's overflow is visible. CSS moves the body's
  overflow to the viewport in that case, so the body itself is not a
  new formatting context and the margins collapse, as in Chrome. The
  page sat lower by the body's own top margin before, 4 px on the
  Wikipedia portal.
* Debian packaging: following the mentors.debian.net review, debhelper
  compat 14, an `execute_after_dh_auto_install` hook that fails the build
  when a file it removes is missing, no redundant `Rules-Requires-Root`,
  and a single `Initial release` changelog entry. `docs/Debian-inclusion.md`
  tracks the road into Debian. The Debian source and binary package is
  now called `nordstjernen-browser`; the commands it installs keep their
  names.
* Crash fix: a streamed XMLHttpRequest response could run the page's
  `progress` and `readystatechange` handlers on the network thread while
  the page's own script ran on the main thread. Both threads then used
  the same JavaScript heap, and the browser crashed in the garbage
  collector (Al Jazeera crashed on 9 of 10 cold loads). Each received
  chunk is now always queued to the page's thread and handled there.
* Layout: positive `letter-spacing` no longer spaces an inline-block, an
  image or another atomic inline as if it were a letter. The line
  breaker counted that extra spacing, so a shrink-to-fit heading with
  spaced text and a trailing icon (the BBC section titles with their
  chevron) was a pixel too narrow and pushed the icon onto a second
  line. Positive letter spacing now applies to the text only, as in
  Chrome.
* Layout: `line-height: 0` is now honoured. It was treated like an unset
  value, so a block holding only an image or an inline-block still got a
  line of about 1.2 times its font size, and the image card wrappers
  that use it (BBC, Washington Post) came out 4 to 5 pixels taller
  than the image. A line also always reached down to its
  baseline, so text with a line height much smaller than its font made a
  line a few pixels tall instead of the height the CSS asked for. Such
  lines now take exactly their line height, matching Chrome.
* Safe browsing: redirects and form submissions are now checked against the
  blocklist. Only a plain link or typed address was, so a link to a clean
  URL that redirected to a blocked site, or a form posting to one, loaded
  the blocked page without a warning. Each redirect hop of a top-level
  navigation is checked before it is fetched, and a POST navigation before
  its data is sent; a match shows the usual warning page.
* Security: a Content Security Policy without `'unsafe-eval'` now stops
  `eval()`, `new Function()` (and the async and generator variants) and
  `setTimeout`/`setInterval` with a string. The keyword was parsed but
  never enforced, so a page that relied on CSP to keep an injected string
  from becoming code got no protection. They now fail with an
  `EvalError`, or the string timer does not run, and the console logs
  "CSP blocked: eval". WebAssembly compiles only when the policy allows
  `'wasm-unsafe-eval'` or `'unsafe-eval'`. An `about:blank` frame follows
  its parent's policy; a frame that loaded its own document is unaffected.
* Security: `<link rel=stylesheet integrity=…>` is now verified. Only
  scripts were checked, so a stylesheet whose bytes did not match its
  Subresource Integrity hash (for example one altered on a compromised
  CDN) was applied anyway, although SECURITY.md promised the check. A
  mismatched stylesheet is now ignored and logged. An empty resource
  whose hash does match is accepted, where before any empty body failed.
* Web Audio: a looping `AudioBufferSourceNode` with an enormous
  `playbackRate` could push its read position to infinity during
  real-time rendering. The position then became NaN and was used as an
  array index, which is undefined behaviour. Such a source now stops
  instead.
* WebVTT: a cue timestamp with a very long fractional part, such as
  `00:01.` followed by thousands of digits, overflowed a signed integer
  while it was parsed. Only the first three digits are read now, which is
  all the millisecond value ever used.
* HSTS: a host's HTTPS-only policy no longer outlives its `max-age`. The
  engine's own HSTS check ignored the expiry date in the HSTS file, so a
  site was forced onto HTTPS, and the certificate-warning override refused
  for it, forever once it had sent `Strict-Transport-Security`. A site
  that later dropped HTTPS stayed unreachable, and the entry kept the
  visit recorded long after the site asked for it to end. Expired entries
  are now ignored, both when the file is read and for entries noted while
  the browser runs.
* Security: a cross-site iframe read and wrote its own site's first-party
  cookies through `document.cookie`. A tracker embedded on many sites could
  therefore follow the user from site to site, even though third-party
  cookies are blocked by default. The frame's cookies were looked up by the
  frame's own site, never by the page it was embedded in. A cross-site
  frame now gets no cookies under the default first-party policy, and
  under `cookie_policy = always` it gets a jar partitioned by the top-level
  site, as its network requests already did.
* Security: with the nghttp2 HTTP backend (`-Dhttp_backend=nghttp2`) and
  `cookie_policy = always`, third-party requests read and stored cookies
  in the request site's own first-party jar instead of the top-level
  site's partition. A cookie set on a third-party image was then sent with
  first-party visits to that site. The backend now uses the partition jar
  the request was given, as the curl backend does.
* Security: compiled JavaScript was cached by its source text alone. A
  page could therefore serve an exact copy of a script another site uses,
  from its own URL. When the other site later loaded its copy, the browser
  reused the cached bytecode, which still named the first URL, and the
  script's dynamic `import()` loaded modules from the attacker's site into
  the victim's page. The same reuse also put the first URL into
  `error.stack`. The cache key now covers the script's URL, position and
  compile flags as well as its source.
  The cache is also no longer written to disk. Every sandboxed renderer can
  write the cache directory, and QuickJS runs bytecode without verifying
  it, so a compromised renderer could plant code for renderers showing
  other sites to run. Each renderer now keeps its cache in memory.
* README brought in line with the source after a full review. It names
  1.0.35 as the current release and counts about 254,000 lines of engine C.
  It now lists the CSS, JavaScript, networking, privacy, UI and extension
  features the engine has, including Service Workers, Streams, Temporal,
  HTTPS-First, Developer Tools, the Task Manager and filter-list content
  blocking. Claims that were wrong are corrected:
  - the headless screenshot option is `--dump=png:FILE`, not `--screenshot=`;
  - Wuffs also decodes simple lossy WebP;
  - `<audio>` does not play AAC files;
  - WebGL is desktop-only, and WebGL 1 only on macOS;
  - WebAssembly covers the MVP plus reference types and bulk memory, not the
    full JS API;
  - 13 of the 40 UI catalogues cover more than the browser's name;
  - "session restore" is crash recovery;
  - the FreeBSD and NetBSD builds have no renderer sandbox;
  - Windows needs 10 version 1809 on x64.
  The README now also lists iOS as an experimental port, and FriBidi, zlib
  and libwebpdemux as required libraries.

1.0.35:
======
* nordstjernen --version prints the version and --help lists the main
  options; both exit without starting the browser. Before, either one
  opened a browser window.
* Linux: the Landlock sandbox lets GTK write its renderer cache in
  ~/.cache/gtk-4.0, so the Vulkan pipeline cache is saved between runs
  instead of failing with "Permission denied" and being rebuilt on every
  start.
* Debian package: built with -D_FORTIFY_SOURCE=3 as meson.build asks.
  dpkg's hardening flags appended -D_FORTIFY_SOURCE=2, which overrode it
  and printed a "_FORTIFY_SOURCE redefined" warning for every file.
  debian/changelog now carries 1.0.35~dev-1 to match the source version.
* The Debian / Ubuntu build instructions use apt build-dep, which installs
  the complete debian/control list. The hand-written package list missed
  the AVIF, JPEG XL, GStreamer, spell-check and PDF libraries, so a build
  that followed it silently left those features out.
* about:nordstjernen no longer shows the animated cartoon splash. The
  1.7 MB embedded GIF (src/about_splash_gif.h), its source images in
  data/ and the scripts/gen-splash.* generator are gone, which shrinks
  the binary and the repository.
* Text layout: the ns-pango Pango fork is now vendored in-tree as
  web-text-lib (src/web-text-lib/) and built with subdir() like lexbor and
  QuickJS, instead of being cloned from git at setup time. Offline and
  distribution builds now shape text through it too. The meson option is
  renamed -Dweb-text-lib (was -Dns-pango). Its sources sit directly in
  src/web-text-lib/ and are included as <web-text-lib/...>. The library
  is trimmed to what the browser calls: about 450 unreachable functions,
  13 files and the generated enum types are gone (some 12,800 lines), and
  the build no longer needs glib-mkenums.
* The repository is renamed to nordstjernen-web/nordstjernen-sol-browser.
  Every link to it follows: the README badges and release links, the
  AppStream metainfo, the Debian, RPM, OBS and Alpine packaging, the Java
  POM and Gradle metadata, and the build documentation. The Alpine recipe
  unpacks from the new archive root, with a checksum to match.
* The application is now called Nordstjernen Sol: the window and task
  manager titles, the title-bar name, about:nordstjernen, the Windows
  message boxes and installer display name, the Linux desktop entry and
  AppStream name, the Android label, the macOS and iOS display names and
  the Java shell, and the about:start heading, which now reads
  "Nordstjernen Sol Browser". Every UI catalogue carries the translated name with
  "Sol" appended. Package identifiers, install paths, the profile
  directory and the user agent are unchanged.
* Security: a review of the engine, its QuickJS fork and its lexbor fork
  for crashes and double frees fixed twenty-five bugs that a page, or an
  ordinary action in the shell, could trigger. Each commit carries a
  `Security-Fix:` trailer.
* HTML parsing: a named character reference whose value is longer than
  its name (`&nGt;`, `&nLt;`) ending exactly at the end of lexbor's
  16 KiB tokenizer buffer was written past the buffer. The bug is also
  in upstream lexbor.
* DOM: reading `element.attributes` followed a freed attribute when page
  script run during the walk removed it; the custom element upgrade walk
  read a registry slot that `customElements.define()` from a class
  getter had freed; `navigation.entries()` read a freed history entry
  when an `Object.prototype` setter called `history.pushState()`;
  image-load handling ran an `Object.prototype` getter that could free
  the load record still in use; `select.add(option)` left the option
  registered as an orphan node while the select owned it.
* DOM: `getAttributeNames()` and `querySelectorAll()` (on its class, tag
  and key index paths) stored results into the returned array while
  still walking the attribute list or index bucket, so a setter the page
  defined on `Array.prototype` could remove the attribute or call
  `document.open()` and free what the walk was reading; reading an SVG
  length such as `rect.width` let an `Object.prototype` setter free the
  attribute value it was still using.
* DOM: the `document.body` setter could append a node under its own
  descendant, linking a cycle into the tree that overflowed the stack on
  the next tree walk; a MessagePort whose forwarding target pointed back
  at itself recursed until the stack overflowed; SVG path data with a
  number after closepath (`M0 0Z1`) made `getTotalLength()` loop until
  memory ran out.
* JavaScript: `ShadowRealm.prototype.importValue` dereferenced a
  primitive as an object when the module's exported `then` resolved
  with one; Temporal date arithmetic past calendar year ±300000 hung the
  renderer instead of throwing `RangeError`; Temporal objects were
  declared 16-byte aligned on QuickJS's 8-byte allocator; Intl number
  formatting freed the same memory twice when an allocation failed.
* Rendering: painting SVG path data with a number after closepath grew
  the path until memory ran out; a page nested about 100k elements deep
  overflowed the stack when it later added a stylesheet or defined a
  custom element, and so did a slotted element under a shadow root
  nested about 170k levels deep.
* WebAssembly: calling an export with an `externref` argument followed
  by a numeric one whose `valueOf` made a nested call could free the
  externref's box before the outer call used it.
* Media: an MP4 box using the 64-bit size form in a buffer shorter than
  16 bytes was read past its end.
* Task Manager: "End task" used the view of a tab that had closed since
  the last refresh, and the window outlived the browser window that
  opened it.
* Keyboard: pages now receive `keydown` and `keypress` for letters,
  digits, punctuation and Space. The input method consumed those keys
  before the page saw them, so only `keyup` and the typed text arrived,
  and WebAssembly and canvas games that read the keyboard did not
  respond (#465). Text still reaches fields through the input method,
  a cancelled `keydown` or `keypress` now stops the character being
  inserted, and Space scrolls the page when no field has focus.
  `code` and `keyCode` now cover modifiers, function keys, the numeric
  keypad and punctuation.
* Idle CPU: a tab no longer polls its renderer on every display frame
  while it waits for something with a known time. The renderer reports
  when it next needs to run, from the next animated-image frame, the
  next JavaScript timer or a pending `<meta http-equiv=refresh>`, and
  the window sleeps until then; a page with a one-second
  `setInterval` now wakes about three times a second instead of sixty
  (#464). Pages that draw every frame still get every frame.
* Images: animated GIF, APNG, WebP and JPEG XL images play as many times
  as the file's loop count asks for and then rest on their last frame,
  as other browsers do; they looped forever before. The start page logo
  now plays its shooting star twice, so an idle new tab uses no CPU.
* Text fields: the caret stops blinking after ten seconds without
  moving and stays visible, as GTK's own fields do, instead of waking
  the browser twice a second for as long as a field has focus.
* Reload: pages appear sooner after a reload or any navigation. The
  first frame no longer waits out the whole 400 ms settle window for a
  JavaScript timer that cannot fire inside it, a `requestAnimationFrame`
  loop or a CSS animation; a 90 KB page with a five-second
  `setInterval` now opens in about 120 ms instead of 480 ms.
* Reload: the page is fetched again with `Cache-Control: max-age=0`
  and revalidated instead of being shown from a still-fresh cache
  entry, so it shows the server's current content as in other
  browsers. The replaced page is discarded rather than kept in the
  back-forward cache.
* Reload: a renderer stuck on one request for over a second (a page
  spinning in a script, or a load that never finishes) is restarted
  when you press Reload, so the page always comes back. Navigating
  drops queued work for the page being left, a load superseded before
  it starts is skipped, and Reload retries a page that is still loading
  or failed to load instead of the previous history entry.
* Mouse: the middle and right buttons now reach pages. Pages only got
  the left button's `mousedown`/`mouseup`/`click`; a right click sent
  just `contextmenu` and a middle click or `Ctrl`+click sent nothing, so
  games and drag tools that use other buttons did not respond. Every
  button now fires `pointerdown`/`mousedown`, `pointerup`/`mouseup` and
  `click` or `auxclick` with the right `button` and `buttons`, and
  `contextmenu` follows the right button's `mousedown`. `Ctrl`+click and
  middle click open a link in a new tab through the normal activation,
  so a page that cancels the click keeps the tab from opening.
* Mouse: `detail` carries the click count, a double click fires
  `dblclick`, and `mousemove` carries the modifier keys and every held
  button. A `mousemove` handler that changes the page is drawn at once;
  it used to wait for the next unrelated repaint.
* Pointer events: `setPointerCapture()` sends the pointer's later events
  to the capturing element, so a drag that leaves the element keeps
  moving it and its `pointerup` reaches it, followed by
  `lostpointercapture`. Pointer lock sends mouse events to the locked
  element.
* Text selection: a selection is no longer lost whenever the page
  changes its content, such as a ticking clock or a click handler that
  updates a counter.
* `internet-browser` is a second name for the browser. `meson install`
  links it to `nordstjernen` in the binary directory; the `.deb` and `.rpm`
  packages register it with `update-alternatives`, so Nordstjernen installs
  beside Northstar and Southstar and `update-alternatives --config
  internet-browser` picks which one the name starts; the Alpine package
  creates the link when the name is free; the Windows installer adds it
  as an App Paths alias and the MSIX package as an app execution alias.

1.0.34:
======
* Linux: WebGL and WebGPU render on the GPU again inside the sandboxed
  renderer. Its Landlock ruleset let it read `/dev/dri` but not open the
  render nodes read-write, so Mesa printed "Permission denied" for every
  `/dev/dri` node and fell back to software rendering. The renderer now
  opens `/dev/dri` and `/dev/nvidia*` read-write while WebGL or WebGPU is
  enabled; with both turned off in Settings it still gets no access.
* Linux: the browser starts again on NVIDIA's proprietary driver under
  X11. The UI shell's Landlock sandbox let it read `/dev/dri` but not open
  the render nodes read-write, and gave no access to `/dev/nvidia*` at all,
  so GTK's OpenGL and Vulkan drivers were refused the GPU ("Permission
  denied" on `/dev/dri/renderD128`) and the window died with an X
  `BadDrawable` error; the watchdog restarted it until it gave up. The
  shell now opens those device nodes; the renderer's sandbox is unchanged.
  (#463)

1.0.33:
======
* Alpine packaging: the APKBUILD, the musl CI job and the nightly Alpine
  build now install libjxl, GStreamer, enchant2, libvorbis, opusfile,
  brotli and freetype, so the Alpine package carries JPEG XL, H.264/AAC
  playback, spell-checking and WOFF2 like the other Linux builds. The
  nightly `.apk` derives its runtime `depends=` from the libraries the
  binaries actually load instead of a hand-kept list that had fallen
  behind.
* WebGL performance: a canvas that redraws every frame (a map being
  panned, a game, an animation) is read back asynchronously through
  pixel-buffer objects on desktop OpenGL, so painting no longer waits for
  the GPU to finish each frame; the page shows the previous completed
  frame, as compositors in other browsers do, and the last frame is
  always shown once drawing stops. Painting a full-window WebGL canvas
  that redraws each frame went from about 11.6ms to 3.2ms.
* WebGL: on desktop OpenGL (Windows, macOS) a frame is flipped and
  converted to the page painter's pixel format on the GPU and read
  straight into the canvas surface, instead of read as RGBA and
  flipped, swizzled and alpha-forced per pixel on the CPU. Translucent
  pixels of a `premultipliedAlpha` context (the default) are no longer
  premultiplied a second time, so a half-transparent WebGL background
  over a page now blends as in Chrome instead of coming out darker.
* Web Animations: `element.animate(keyframes, { pseudoElement:
  "::after" })` no longer animates the element itself. Animations of
  pseudo-elements are not rendered yet; such an animation now reports
  its `pseudoElement`, leaves the host untouched and fires `finish` when
  its duration ends. Google's Material buttons (Calendar, Gmail)
  animate their ripple on `::after`; the whole button layer was scaled
  up about twelve times and a large grey disc stayed on screen after
  every click.
* Scrolling: a row flex or grid container with `overflow: auto` or
  `scroll` scrolls when its items are taller than it, and an element
  with `overflow: hidden` accepts `scrollTop`/`scrollLeft` from script,
  as in Chrome (it still shows no scrollbar and ignores the wheel).
  Google Calendar's week view scrolls the hour grid in a row flex
  container and keeps the hour labels in step by setting `scrollTop` on
  an `overflow: hidden` column; the grid could not be scrolled past
  16:00 and the labels did not follow it.
* Remote control over MCP: `nordstjernen --mcp` is a built-in Model
  Context Protocol server (stdio, protocol 2025-06-18), so an agent such
  as Claude Code can drive the browser window you have open, much as
  Claude in Chrome drives Chrome (`claude mcp add nordstjernen --
  <path>/nordstjernen --mcp`). Its tools list, open, select and close
  tabs, navigate, read the page as an accessibility-style outline with
  element refs, find elements, click, double-click, hover, type, press
  keys, scroll, fill form fields, take viewport screenshots, run
  JavaScript and return page text. Input goes through the same path as
  the mouse and keyboard. The browser only accepts control when
  Settings → Privacy → "Allow remote control" is on or it was started
  with `--remote-control`: it then listens on 127.0.0.1 alone and every
  request must present a random per-session token kept in a user-only
  file. A "Controlled by …" toolbar badge shows while a client is
  connected; clicking it stops remote control. See
  `docs/remote-control.md`.
* Forms: an absolutely or fixed positioned `<input>` or `<textarea>`
  shows its value or placeholder and is one line tall, as in Chrome.
  The inline collector took the control for an out-of-flow child of
  itself, so the box held only a static-position placeholder and was
  0px tall. Gmail's search field is such an input and showed no "Search
  mail" placeholder.
* Paint performance: a subtree under `opacity: 0` is no longer painted
  into an offscreen group only to be composited fully transparent, and
  the group for a translucent box is clipped to the box's ink bounds
  instead of the whole visible area. Painting a Gmail screen took
  300-400ms and now takes about 100ms; Gmail has hundreds of icons at
  `opacity: 0.32`-`0.54` and many invisible hover layers, and each
  allocated and composited a viewport-sized surface.
* XMLHttpRequest no longer adds an `X-Requested-With: XMLHttpRequest`
  header to every request. Chrome never sends it (libraries such as
  jQuery add it themselves for same-origin requests), and servers that
  key on it answered our requests differently.
* CSS: a `position: fixed` box whose nearest positioned ancestor sits
  inside an `overflow: hidden` box is painted in the stacking context of
  the closest positioned ancestor that can hold it, instead of at the
  root under every `z-index`ed layer. Gmail's compose toolbar and Send
  button are such a fixed bar inside the `z-index: 3` compose layer and
  disappeared behind the message window.
* CSS: an element with `visibility: visible` inside a `visibility:
  hidden` ancestor is painted, as in Chrome. The painter dropped a hidden
  box's whole subtree; it now skips only the hidden box's own
  background, border and text. Gmail keeps its compose layer hidden and
  makes the open message window visible, so a new message showed no
  window, header, To or Subject field.
* CSS tables: a `table-layout: fixed` table with a percentage width has
  an unbounded max-content width, as in Chrome, so the float,
  inline-block, flex item, grid item or table cell holding it fills the
  space available instead of shrinking to its contents. Gmail's opened
  message is a flex item holding such a table; it was about half the
  width of the reading pane, with the time and reply buttons stranded
  in the middle.
* CSS tables: a table row's children that are not cells, such as a
  `<td>` restyled `display: flex` or loose text, are wrapped in an
  anonymous cell instead of being dropped. Gmail's message header puts
  the sender in a `display: flex` `<td>`, so an opened message showed no
  sender name, address or "to me" line.
* Web fonts: a face's optical size no longer takes part in choosing
  between the faces of an `@font-face` family, since CSS font matching
  never considers it. Google Sans's upright faces are a variable font
  whose optical-size axis spans 17-18pt, so fontconfig preferred the
  static italic face for any smaller text, and Gmail and other Google
  pages were drawn entirely in italics. An italic face that arrives
  before the family's upright faces also waits for them, so normal text
  uses the fallback font meanwhile, as in Chrome, instead of the italic.
* DOM: `table.rows`, a table section's `rows`, `table.tBodies` and
  `tr.cells` are live `HTMLCollection`s with `item()` and `namedItem()`,
  as in Chrome, instead of plain arrays copied when read, and
  `map.areas` exists. Gmail looks a clicked message up with
  `tbody.rows.item(i)`; the call threw "not a function", so clicking a
  message in the inbox did not open it.
* XMLHttpRequest: an asynchronous request now delivers its response as
  it arrives, as in Chrome: `readyState` 3, a growing `responseText` and
  `progress` events follow each chunk instead of all firing when the
  response ends. Streaming requests are no longer cut off after 30
  seconds, and `abort()` now cancels the network request. Gmail's chat
  and calling channel (`signaler-pa.clients6.google.com`) streams on a
  hanging GET; it saw no data, aborted after seven seconds and
  reconnected forever, and the inbox showed "A system problem might not
  let you make or get calls here".
* Floats: a line of `white-space: nowrap` or `pre` text stays beside a
  float and overflows, as in Chrome, instead of dropping below the
  float when less than about 120px is left beside it. Gmail's inbox
  floats the " - " before each message snippet, and a row whose
  subject left the snippet little room grew to two lines.
* CSS tables: a `<table>`, `<tr>`, `<td>` or `<th>` whose `display` is
  changed by CSS is laid out with that display, as in Chrome, instead of
  as a table part by its tag. A row group's children that are not rows
  (say a `<tr>` with `display: flex`) are wrapped in an anonymous row
  and cell rather than dropped. Gmail styles its inbox table
  `display: block` and each message row `display: flex` with 10px
  vertical padding; the rows were 20px tall and cramped, and are now
  Chrome's 40px.
* Build: `-Dquickjs=quickjs` builds Fabrice Bellard's QuickJS from its
  `master` branch (84e723f) instead of the 2026-06-04 release, so that
  engine gains `Array.fromAsync`, `Iterator.zip`, iterator `join`,
  `includes` and chunking, `Promise.allKeyed`, and the fixes since the
  release. Its experimental Temporal and Intl are left out.
* The in-tree HTML parser, lexbor, is refreshed to upstream master
  (f4cbbcd). The object arrays its tokenizer and tree builder keep were
  allocated eight times larger than needed on 64-bit systems, and removing
  entries moved eight times too many bytes; both now use the exact size.
* JavaScript: QuickJS is at quickjs-ng master 5271a40, the latest
  upstream commit. It changes only upstream's CI runners, so the engine
  itself is the same as at 9b06171.
* Build: the GCC build of `src/webgl.c` no longer warns about a null
  pointer dereference in `wgl_elem_shadow_load`, which read the
  context's WebGL version before checking that the element buffer had
  a size.
* CSS: a `calc()` with `anchor()` and three or more terms, where a
  later term cannot be read as part of the anchor expression, no longer
  aborts the browser. The anchor value parser freed the first term
  twice when it gave up, so a page like GitHub with
  `@position-try --f { bottom: calc(100vh - anchor(top) +
  var(--b, .25rem)) }` died as soon as a script read
  `document.styleSheets[0].cssRules`. The parser now drops the
  expression once, the rule shows up in `cssRules` as in Chrome, and
  an invalid value such as `calc(1px + anchor(top) + 2)` in a longhand
  such as `top` is simply rejected.
* Layout: an HTML comment, collapsible white space, a `display: none`
  element or a `<script>`/`<style>` between two `display: table-cell`
  siblings no longer splits the anonymous table that wraps them. Such a
  gap ended the table, or the anonymous row inside it, so the second
  cell started a new table or row below the first: a cookie banner with
  an icon cell, `<!-- -->` and a text cell grew from 80 to 133 pixels
  because its text dropped under the icon. These nodes generate no box,
  so the cells now stay side by side in one row, as they do in Chrome.
  White space that the parent keeps (`white-space: pre`, `pre-wrap`,
  `pre-line`, `break-spaces` or a `<pre>`) is real text: it now ends the
  anonymous table and takes its own line, as in Chrome, where it used to
  be swallowed into the table.
* Flexbox: a column flex item with a percentage or fixed height now
  shrinks to make room for its siblings when its content only fills it
  through percentage heights. The item's automatic minimum height was
  measured with its children's `height: 100%` resolved against the
  item's own height, so the minimum equalled that height and the item
  never shrank: on Trendyol a product image wrapper with `height: 100%`
  pushed the promotion strip below the image and the card's text block
  grew 300px taller than its content. An item that will shrink is now
  laid out first as if its height were auto, as Chrome does, and then
  once at its flexed height, which a flex or grid item now also uses for
  its own content (a `1fr` row or a stretched child ends with the item
  instead of 30px below it). The automatic minimum is capped by
  `max-height`, a percentage `max-height` or `min-height` limits the
  height children resolve percentages against, an `aspect-ratio` column
  container grows to fit its items, and a row flex container with a
  definite height lays out a stretched item once instead of twice, so an
  app shell of nested `height: 100%` rows and columns no longer takes
  seconds to lay out.
* Layout: percentage padding and margins on an item of a row flex
  container resolve against the container's width, as for any other
  box. The item's own width was used instead, so `padding-left: 5%` on
  an item in a 1000px flex row came out 7.58px instead of 50px, and
  locale switchers and cookie banners sat too tight. A table with a set
  width that is a flex item now takes the width the flex layout gives
  it: `width: 10%; flex: 1` in a 600px row grows to 500px instead of
  staying 50px.
* SVG: an SVG used as an image applies its own `<style>` sheets and
  draws `<pattern>` fills and `<image>` elements. A logo loaded through
  `<img>` or `background-image` whose colours come from class rules such
  as `.c{fill:#ff4500}` drew every shape black, and reddit's robot
  avatar (a rect filled with a pattern that shows an embedded PNG) was
  blank. The sheets cascade with specificity, `@layer`, `!important`
  and the `style` attribute; `@media`, `vw`, `em` and `rem` follow the
  image's own size and fonts, and nothing in them reaches the page. The
  image is drawn where its CSS animations settle, so a logo that fades
  in with `animation: show .3s forwards` shows; links and `:hover` never
  match inside it, and a pattern tile shrunk below a pixel is filled
  with its average colour. CSS also accepts the plain numbers SVG
  allows, in pages too: `fill-opacity: .5` and `stroke-width: 2` were
  dropped as invalid.
* CSS: `-webkit-text-stroke` outlines text. The shorthand and its
  `-webkit-text-stroke-width` and `-webkit-text-stroke-color` longhands
  were parsed but never painted, so outlined headings showed as plain
  filled text and `color: transparent` outline text vanished. Inline
  text now paints the stroke over its fill, centred on the glyph
  outlines, per element of the line, on relatively positioned inlines
  and on lines raised by inline blocks. `::before` and `::after` text
  takes its own stroke rather than its host's, and colour emoji are
  left unstroked as in Chrome. `thin`, `medium` and `thick` scale with
  the font size as in Chromium (1/48, 3/48 and 5/48 em) instead of
  being fixed at 1, 3 and 5px, `element.style` keeps them as keywords
  in lower case (as it now does for the keywords of
  `text-underline-offset`, `text-decoration-thickness` and
  `baseline-shift`), and the width animates in one step at the halfway
  point, as in Chrome. A `currentcolor` stroke (likewise
  `text-emphasis-color` and `-webkit-tap-highlight-color`) inherited by
  a child follows the child's own colour instead of its parent's, and
  transitions and animations to or from `currentcolor` blend through the
  element's colour instead of jumping to the end value.
  `getComputedStyle()` reads an unset `-webkit-text-fill-color` as the
  text colour instead of an empty string, and on `::before` and
  `::after` reports colours that are `currentcolor` (borders, outline,
  caret, fill and stroke) as the pseudo-element's own colour instead of
  an empty string. Netflix's "Top 10" numbers, grey digits with
  `-webkit-text-stroke: 0.25rem white` under a black copy, now show
  their white outline.
* Forms: a text field without a CSS width is as wide as in Chrome, and a
  drop-down `<select>` is as tall. Text inputs, selects and buttons now
  use Arial at 13.33px like Chrome's form-control font instead of the
  system UI font, and the default width follows the HTML rule for `size`
  (20 by default): size times the font's average character width plus
  the difference to its maximum character width, measured on the field's
  own font, instead of a fixed 0.75em per character. The same width is
  now the field's min-content and max-content size, so a field in a flex
  row, an `inline-flex` search bar, a grid `auto` column, a float or an
  absolutely positioned box no longer shrinks to its padding or grows
  with its value. A drop-down select's width from its widest option
  counts the same way, so in a flex row or a narrow box it keeps that
  width instead of shrinking under its own arrow (65px before, 190px
  now, Chrome 187). The options are measured once per layout with the
  select's own letter- and word-spacing, and the box is never narrower
  than the label it draws. As in Chrome, a select no longer inherits
  `letter-spacing`, `word-spacing` or `line-height` from the page. A
  drop-down select takes its height from its font, ascent plus descent
  plus 1px inside above and below, instead of from the line box of its
  label and arrow glyph, which came out 1px short with Arial; it ignores
  `line-height` like Chrome's drop-down, and with `appearance: none` it
  drops the inner 1px and follows `line-height`. Its text sits on
  Chrome's baseline. A bare `<input>` was 208px wide and is 153px now,
  and a default select is 19px tall instead of 18.7px, or 33.7px with
  `line-height: 30px`.
* Layout: an HTML comment, a `display: none` element, a float or an
  absolutely positioned element at the start of a block or table cell
  no longer pushes the text after it onto a new line. The comment ended
  the inline content opened by the element's `::before`, and a float
  left the `::before` text or an inside list marker on a line of its
  own, so `<div class="tag"><!-- x -->text</div>` with
  `.tag::before { content: "#" }` drew the `#` and the text on two
  lines, and `<summary><!----><span style="float: right"></span>Title
  </summary>` put the disclosure triangle above the title and made the
  box twice as tall. Such nodes now continue the line like they already
  did in the middle of a paragraph: the `#` and the text share one line
  as in Chrome, the triangle sits before the title beside the float,
  and the summary no longer loses its marker when a float comes first.
* Elements and documents carry the `onfullscreenchange` and
  `onfullscreenerror` handler attributes, so players that check for them
  before listening react to fullscreen; a YouTube video now fills the
  screen in fullscreen instead of staying at its page size.
* An inline-block or button with `margin: auto` no longer stretches the
  shrink-to-fit box around it to full width; cookie banners built with
  OneTrust show their close button in the right place again.
* A drop-down `<select>` is as wide as its widest option, as in other
  browsers, and its arrow sits at the right edge (and is not drawn with
  `appearance: none`).
* `getClientRects()` on an inline element that wraps returns one
  rectangle per line, as in other browsers, instead of a single bounding
  box.
* `text-wrap: balance` balances the lines of headings and paragraphs
  (up to six lines) instead of breaking them greedily.
* Images and inline-blocks in a line of text sit on the baseline with
  the font's descent below them, as in other browsers, so lines with
  images are no longer a few pixels shorter than in Chrome or Firefox.
* `em` and `rem` inside `min()`, `max()` and `clamp()` resolve against
  the element's real font size and the root's, as in other browsers,
  not against 16px. AP News sets the root to 62.5% and sizes its footer
  links `clamp(1rem, 1.4rem, 3.4rem)`; they came out 22.4px instead of
  14px and pushed the footer 250px down. The frozen sitebench pages gain
  142 matching elements (apnews.com). A `min()` or `clamp()` nested in a
  `calc()` still uses 16px for now.
* A flex row's max-content width counts its `gap` when the gap is a
  `calc()` or comes from a custom property, as it already did for a
  plain length. Booking.com's property cards size their price line,
  "2 nights €820 €684", to fit its content with a gap of
  `calc(var(--bui_stack_spaced_gap--s) * var(--bui_spacing_1x))`. The
  line came out 8px too narrow and wrapped until the current price fell
  out of the card. The frozen sitebench pages gain 382 matching
  elements (booking.com +287, facebook.com +55).
* `getBoundingClientRect()` and `getClientRects()` on a `<tbody>`,
  `<thead>` or `<tfoot>` return the area of its cells, as in other
  browsers, instead of an empty rectangle at 0,0. Row groups get no
  layout box of their own, so scripts that measure a table's body to
  stick its header or size a scroller saw nothing there. The frozen
  sitebench pages gain 212 matching elements (news.ycombinator.com
  +100, Wikipedia articles +91).
* A table row's background is painted only under its cells, as CSS
  says, and the row's box no longer covers the table's outer
  `border-spacing`. With the default 2px spacing, or any
  `cellspacing`, a striped or highlighted row filled the gaps between
  its cells and ran over the table's border, and `getBoundingClientRect()`
  on a `<tr>` was the spacing too wide.
* List bullets and numbers sit on the baseline of the first line of
  their item instead of floating above it when line-height is large.
* An absolutely positioned `::after` without offsets appears right after
  the text of its element, as in other browsers, instead of at the start
  of the line (the "/" separators in theverge.com's navigation).
* `@font-face` descriptors read back through CSSOM are validated and
  normalized like in other browsers (ranges, `calc()`, `oblique 0deg`).
* `<blink>` blinks: its contents are shown for half of each second and
  hidden for the other half, as in the browsers that introduced the
  element. It is a built-in CSS animation (`animation: -nd-blink 1s
  step-end infinite` toggling `visibility`), so a page can stop it with
  `blink { animation: none }`, and it stops under reduced motion like
  every other animation. The element stays an inline
  `HTMLUnknownElement`, as the HTML standard requires.
* Security: a web page can no longer read or overwrite the storage of
  installed extensions. Content scripts got their storage, manifest and
  install-path functions as properties of the page's global object, and
  the functions took the extension id as an argument. A page that
  trapped one of those names before a `document_idle` content script
  ran could read and rewrite every extension's `storage.local`, `sync`
  and `managed` data and learn each extension's install directory. The
  functions are now handed to the content-script wrapper as a call
  argument, never through the global object, and each one is bound to
  its own extension's id in C.
* Responsive images pick the same `srcset` candidate as other browsers
  for any `sizes` value: the attribute is now parsed with the HTML
  algorithm, so comments, escapes, `0`, unclosed `calc(`, negative
  `min()`/`clamp()` results and invalid media conditions are handled
  instead of falling back to the full window width.
* Security: `new FontFace(family, bytes, descriptors)` no longer reads
  freed memory. The constructor took a pointer to the font bytes and
  then converted the descriptors to strings, so a descriptor whose
  `toString()` detached the bytes' `ArrayBuffer` (with `transfer()`)
  freed them before the font was installed from them. The descriptors
  are now converted first.
* A page can script an iframe showing a `blob:` URL it created itself,
  as same-origin content, instead of getting `contentDocument === null`.
* `position: relative` offsets given in percent or `calc()` move the box
  even when its parent's height comes from its content or from `top` and
  `bottom`, as in other browsers. bing.com's homepage photo fills the
  window again instead of being covered by the news strip.
* Multi-column layout balances its columns like other browsers: it
  looks for the lowest column height at which the content fits in the
  column count, instead of cutting at the average height and leaving
  the rest to the last column. `column-gap: normal` is now 1em of the
  element's font size, not 16px. wikipedia.org's "Read Wikipedia in
  your language" list put most languages in its last column and was
  500px taller than in Chrome. The frozen sitebench pages gain 102
  matching elements (wikipedia.org +73).
* An inline-block (or other atomic inline) next to a float sizes a
  percentage width against its containing block, as CSS says, not
  against the line width the float leaves. When it then does not fit
  beside the float it moves below it, as in other browsers, instead of
  shrinking to fit. wikipedia.org's "other projects" grid, an
  `inline-block` of `width: 65%` beside a 35% float, came out 65% of
  65% wide and wrapped every tagline. The frozen sitebench pages gain
  100 matching elements (wikipedia.org +61).
* An iframe placed inside a shadow root keeps its own styles; MDN's
  "Try it" demos rendered as unstyled text.
* An inline `<svg>` in a flex row takes the width the flex algorithm
  gives it, and shrinks below its `width` attribute when the line is
  too narrow, as in other browsers. Its flex basis now follows its own
  sizing too: `height: 32px; width: auto` on a `270x40` viewBox gives
  216px, not the 270px of the attribute. BBC's content-type icons are
  `width="30"` SVGs in a 20px flex box and came out 30px wide. The
  frozen sitebench pages gain 175 matching elements (bbc.com +164).
* Security: a `fetch()` or `XMLHttpRequest` started in a web worker no
  longer completes on the page's main thread. When the response arrived
  while the main thread was waiting for a parser-blocking script, the
  delivery was postponed with a timer on the process-wide default main
  context, so the main thread then ran the worker's JavaScript runtime
  while the worker thread could be running it too. That is a data race
  on the worker's heap. It showed as a false "Maximum call stack size
  exceeded" rejection on open.spotify.com, because the main thread's
  stack lies outside the range the worker runtime checks. The retry now
  stays on the worker's own context, and a worker no longer waits for
  the page's blocking fetch at all.
* A service worker's `message` event has `waitUntil()`, as an
  `ExtendableMessageEvent` does. TikTok's service worker calls it for
  every config message from the page and threw three TypeErrors on each
  visit, so it never stored its A/B and consent settings.
* An iframe's document no longer runs the top page's
  `document.onreadystatechange` (or any other `document.on…` handler)
  when its own events fire. The handler was looked up on whatever
  `document` the running realm had, so every iframe load called the top
  page's handler twice more. washingtonpost.com's performance script
  adds an iframe from that handler when the page is complete, so each
  new iframe added another one: thousands of iframes, the memory grew,
  and the page never settled.
* Spelling mistakes are underlined only in text fields you have clicked
  into, like other browsers, instead of in every prefilled field (search
  result pages showed the query underlined in red).
* Inside an iframe, `document.currentScript` stays set while the
  promise callbacks a script queued run at the end of that script, as it
  already did in the top document and as other browsers do. It was
  `null` there, and Next.js chunks built with Turbopack, which read it
  during module evaluation after an `await`, threw "Expected
  document.currentScript to be a <script> element" (naver.com's
  shopping block).
* `querySelectorAll()`, `getElementsByName()` and the other calls that
  return a static `NodeList` now return a real `NodeList` object, like
  other browsers, instead of a decorated `Array`: `Array.isArray()` is
  false for it, it has no `map`/`filter`, its prototype is
  `NodeList.prototype` and `JSON.stringify` gives an object. OneTrust's
  cookie dialog treats an array argument differently from a `NodeList`,
  threw while it built its preference center, and its "Learn more" /
  "Cookie settings" button did nothing (netflix.com).
* Web and service workers run on a thread with a 16 MB stack, so their
  scripts can recurse about as deep as in other browsers. Workers started
  on the platform's default thread stack, 512 KB on macOS and 1 MB on
  Windows, and the engine stopped a worker's recursion at three quarters
  of it: about 380 nested calls on macOS, against about 7,700 in Chrome,
  so a recursive parser or tree walk in a worker threw "Maximum call
  stack size exceeded". A worker now reaches about 12,000 nested calls.
* Pressing Enter fires a `keypress` event like other browsers, and a page
  that cancels it suppresses the newline. Chat boxes that send on
  keypress, such as duck.ai's prompt, now send when Enter is pressed.
* A shrink-to-fit box holding a float next to text is wide enough for
  both, instead of only the wider one, so the float no longer covers the
  text (python.org's Donate button sat inside the search field).
* A `<button>` styled `display: inline` is laid out as an inline-block
  like in other browsers instead of disappearing with its label
  (python.org's search "GO" button).
* Transitions and animations between lengths in different units
  (`16px` to `50%`, `1em` to `32px`) now move smoothly through `calc()`
  instead of jumping at the halfway point, and lists such as several
  background positions interpolate layer by layer instead of collapsing
  to the first one.
* Underlines honour `text-underline-offset` and
  `text-decoration-thickness` (GitHub's links set an offset), and lines
  drawn by the engine itself take the link's colour instead of the
  paragraph's. Table cells with `empty-cells: hide` and no content no
  longer paint their background and borders.
* The motion-path properties `offset-path`, `offset-distance`,
  `offset-rotate`, `offset-position`, `offset-anchor` and the `offset`
  shorthand are parsed and computed, and animate: `ray()` angles,
  rotations, positions and distances interpolate, and shapes and paths
  interpolate as they do for `clip-path`. Elements are not yet moved
  along the path.
* About seventy standard CSS properties the engine did not know are now
  parsed, cascaded and reported by `getComputedStyle()`:
  `text-underline-offset`, `text-decoration-thickness`,
  `text-underline-position`, `text-emphasis-*`, `scroll-behavior`,
  `touch-action`, `color-scheme`, `overscroll-behavior`, the
  `font-variant-*` and `font-synthesis-*` families, `font-palette`,
  `font-optical-sizing`, `text-rendering`, `text-size-adjust`, `zoom`,
  `resize`, `empty-cells`, `line-break`, `hyphenate-character`,
  `print-color-adjust`, `forced-color-adjust`, `scrollbar-gutter`,
  `background-blend-mode`, `mask-mode`/`-origin`/`-type`,
  `box-decoration-break`, the SVG `flood-*`, `lighting-color`, `marker-*`,
  `baseline-shift` and `alignment-baseline` properties,
  `view-transition-name`/`-class`, `-webkit-font-smoothing` and more.
  Their declarations used to be dropped, so `CSS.supports()` and
  `@supports` said no, and feature-detecting pages took their fallback
  paths. Invalid values are rejected as the specifications say, and
  numeric values animate. `white-space` is now the shorthand of
  `white-space-collapse` and `text-wrap-mode`, so `white-space: pre;
  text-wrap: wrap` keeps preserving spaces instead of resetting them,
  and `font-variant` sets all of its longhands.
* `@font-face` rules keep `src`, `unicode-range`, `font-display` and the
  other descriptors in CSSOM (`rule.cssText`, `rule.style.src`). Pages
  using Modernizr's web-font test concluded fonts were unsupported and
  hid their icon fonts; python.org's icons are back.
* Floats whose percentage widths add up to their container's width (six
  tabs of `16.6667%`) stay on one line instead of the last one dropping
  to a new row over a rounding error. python.org's top bar is one row
  again.
* A `<video>` now takes its natural size from the decoded video once
  its metadata arrives, as the spec says, instead of staying at the
  300x150 default. A video sized only on one axis (`height: 100%;
  width: auto`, as apple.com's hero animation is) now gets the other
  side from the video's aspect ratio rather than coming out 300px wide.
* Security: a page title can no longer hide the address of the page it is
  on. The shell read the renderer's replies with a key lookup that also
  matched a quoted word inside a string value, and the reply carries the
  title before the address, so a title ending in `"url` made the shell
  read no address and keep showing the one it had asked for: after a
  redirect, the address bar showed the site the user came from while the
  page came from another. A title ending in `"security` turned "Not
  secure" into the neutral icon the same way. The lookup now skips string
  values and takes a name only when a `:` follows it.
* Security: the Landlock sandbox of the renderer and the shell no longer
  opens the whole home directory when `$XAUTHORITY` is `~/.Xauthority`,
  as LightDM sets it on X11 sessions (Linux Mint, Xubuntu). The sandbox
  granted read access to the directory holding that file, which was then
  `$HOME`, so `~/.ssh`, `~/.aws` and every other file there were readable
  from the renderer that runs page content. It now grants read access to
  the `$XAUTHORITY` file alone. SECURITY.md also says what the renderer
  can read under `~/.config`, `~/.local/share` and `~/.cache`. Same fix as
  Northstar's.
* Security: a local HTML file can no longer read other local files. Every
  `file:` document is now an opaque origin: `fetch()` and
  `XMLHttpRequest` from a `file:` page treated every other `file:` URL as
  same-origin, so a page opened from the downloads folder could read
  another program's tokens under `~/.config` and list directories, and a
  local image from another folder drawn into a canvas did not taint it. A
  local page still loads its own scripts, style sheets and images. The
  same fix lands in Southstar and Northstar.
* Cookies set by responses that arrive at the same time are all kept.
  Every libcurl transfer loaded the jar when it started and wrote its
  whole in-memory copy back when it ended, so concurrent responses
  overwrote each other: of eight cookies set by eight parallel `fetch()`
  calls, the next request carried one or two. libcurl now only reads the
  jar; each `Set-Cookie` header is stored by the engine into the
  request's partition jar under a process-wide mutex and an exclusive
  lock on `cookies/.lock`, which also covers the other renderer
  processes. `document.cookie` also follows the jar: it was a copy taken
  when the page loaded, so a cookie set or deleted by a `fetch()` or XHR
  response never appeared, which broke sites that copy a CSRF token from
  a cookie into a request header. A read now takes the jar again when its
  version (the process's write count and the jar files' size and
  modification time) has changed. Same fix as Southstar's.
* README: brought up to date with the source — per-platform renderer
  sandboxing (Seatbelt on macOS, mitigation policies on Windows),
  OS-decoded H.264/AAC, Web Audio and camera/microphone capture, WOFF2,
  the bytecode cache, watchdog, tiled renderer IPC, macOS `.dmg` and
  Debian/Ubuntu `.deb` downloads, the full optional-dependency list and
  the BSD/musl CI badges.
* Security: `new FontFace(family, arrayBuffer)` copies the font bytes
  before it runs any page script. A setter on `Object.prototype.status`
  could transfer the buffer while the constructor was still reading it,
  and the font loader then read freed memory.
* Security: `navigator.clipboard.writeText()` and
  `document.execCommand('copy'/'cut')` need a recent click, key press or
  touch, as in Firefox and Safari. A page or an ad frame could replace
  the clipboard on a timer, e.g. swap a copied command or wallet
  address.
* Security: the in-tree MP4 demuxer (builds without FFmpeg: macOS
  without libav, Android, iOS) no longer lets a sample whose offset plus
  size wraps past 2^64 pass its bounds check, and no longer reads 8
  bytes past a truncated version-1 `mvhd` box.
* Security: the browser window downloads only `http:`, `https:`,
  `ftp:`, `data:` and `blob:` URLs (and `file:` from a `file:` page) on a
  renderer's request, so a compromised renderer can no longer have it
  save `about:` or `view-source:` pages.
* Debian packaging: build dependencies follow the current build
  (version floors, GStreamer, JPEG XL, WOFF2, PDF), the GStreamer
  H.264/AAC plugins are recommended instead of mpv, the build date comes
  from the changelog for reproducible builds, the unversioned embedding
  library is no longer shipped, and `debian/copyright` lists every
  bundled license.

1.0.32:
======
* Google is now the default search engine for the address bar and the
  `about:start` search box. A config still holding the previous
  DuckDuckGo default moves to Google; DuckDuckGo stays selectable in
  Settings.
* `about:start` redesign: the heading reads "Nordstjernen Browser" with
  the version, the rotating tagline is gone, the page sits on a plain
  white background, and the four shortcuts are compact pill buttons. A
  hint under the search box says whether Enter will open the typed
  address or search for it, and with which engine.
* The status bar no longer shows "WebGL enabled" when a page creates a
  WebGL context.
* CSS: adding or removing a stylesheet no longer restyles the whole
  document. The cascade compares the sheet list with the previous pass
  and restyles only the elements the changed sheets' selectors can
  match (by id, class, attribute or tag of each selector's subject);
  sheets with `@layer`, `@property`, `@import`, `@container` or a
  selector without such a key still restyle everything. Sibling
  invalidation now follows selectors nested in `:is()`/`:not()` and
  `:nth-child(… of …)` instead of treating any of them as "every
  attribute change restyles the following siblings", and a class change
  counts only the classes that were added or removed. Inserting a child
  floods only the children whose position-dependent compound can match.
  Two invalidation gaps are closed: `customElements.define()` restyles
  the elements it defines (`:defined`), and a child-list change restyles
  the following siblings of an element used as `X:empty + Y`. On a
  YouTube watch page the full restyles during start-up drop from ~20 to
  ~5 and cascade time from ~1.7 s to ~0.6 s.
* Release: a version tag now builds the macOS `.dmg` too. `release.yml`
  calls `macos.yml` in release mode, which requires the Developer ID and
  notarisation secrets, fails on any signing or notarisation error
  instead of falling back to an ad-hoc bundle, and checks the stapled
  `.dmg` and the `.app` inside it with Gatekeeper (`spctl`) before the
  `.dmg` is attached to the draft release. Releases 1.0.29 to 1.0.31
  shipped no macOS package, and CI notarisation had been failing
  unnoticed behind `continue-on-error`. `pack-macos.sh` signs the
  `.dmg` itself with the Developer ID, and sets `LSMinimumSystemVersion`
  from the bundled binaries instead of claiming macOS 11.
* SVG `<use>`: the referenced content inherits the rest of its style
  from the `use` element too, not only `currentColor`. Shapes drawn
  through `<use>` kept the `fill`, `stroke`, stroke geometry,
  `visibility` and font they inherit where their definition sits in the
  document, so a stroke set on a sprite leaked into every icon and a
  sprite hidden with `visibility: hidden` drew nothing. An instance now
  keeps only what the referenced elements declare themselves, a
  `<symbol>`'s own properties reach its content, and `fill:
  currentColor` from a rule stays tied to the text colour on elements
  that share one computed style.
* JS: events the browser creates itself (`message` on ports, windows
  and workers, `error`, `unhandledrejection`, XMLHttpRequest progress
  events, a worker's error events and WebGL context events) take their
  prototype from the realm's own interfaces, recorded when the window,
  frame or worker realm is set up, instead of looking `MessageEvent`,
  `ErrorEvent` or `Event` up on the global object each time. A frame
  starts from its parent's original interfaces, so the events a frame
  receives keep the original prototypes. A
  worker that deletes its globals for sandboxing, or a page that
  replaces `window.MessageEvent`, no longer makes messages arrive
  without `type` or `data`, and a worker whose `ErrorEvent` is gone
  still runs `self.onerror`; ChatGPT's answer worker never replied and
  the page spun until its scripts were halted.
* Media: a renderer stall no longer seeks the audio. Audio keeps the
  clock and the video catches up to it, as other browsers do; before,
  any tick more than a second late clamped the video clock and seeked
  the audio back, which was heard as skips.
* Media: a playing video is composited by the window as its own layer
  instead of being painted into the page tiles. The page tile under the
  video is left transparent, so captions and player controls drawn on
  top still blend over it, and a new video frame no longer repaints the
  page. The renderer decodes ahead and hands the window a queue of
  frames with their display times on the shared monotonic clock; the
  window shows the due frame at every vsync, so a busy page (layout,
  scripts, tile repaints) no longer stalls the picture. How far it
  decodes ahead adapts to how long the renderer has recently stalled,
  within a memory budget, and playback starts once that queue is
  filled. YouTube went from about 3 to a steady 25 frames per second
  and keeps its 720p stream instead of dropping to 360p.
* Layout: a table cell lays out its content as a block formatting
  context, so a float inside a cell shrinks to fit and sits beside the
  text, and sibling margins collapse. A styled cell used to stack its
  children one under the other at full width: Wikipedia's navbox title
  row put its "show" button, its "v t e" links and its title on three
  lines (71px tall instead of 28px).
* Layout: an auto-width table in a container with no room (width 0)
  shrinks to its min-content width instead of growing to its max-content
  width, and a cell holding a percentage-width table counts that table's
  min-content. The min-content width of plain text is its widest word,
  not its word with the most letters ("alpha beta gamma" measured
  "alpha"). Wikipedia's collapsed navbox rows, which are zero-width
  absolutely positioned blocks, laid their cells out 400px wide or more
  where other browsers use about 230px.
* Layout: `white-space: nowrap` (and `pre`) on an inline element inside
  wrapping text keeps the element on one line, and spaces on either side
  of a bidi isolate (an inline `<li>`, `<bdi>` or `[dir]` element)
  collapse into one. A nowrap link such as Wikipedia's `.nowraplinks a` could
  break inside, and a list made inline (`.hlist`) kept a second space
  after each separator.
* DOM: an element laid out as more than one box (a table and the
  anonymous row around its cells, for example) reports the geometry of
  its first box from every lookup. The lookup cache, built after a few
  queries, kept the last box instead, so `getBoundingClientRect()` on a
  `display: table` element with bare cells switched from the table's
  rectangle to its inner row's halfway through a script.
* Layout: a table caption sits outside the table's border and padding,
  as wide as the table's border box, and the table's border and
  background frame only its rows. The longest word of a caption widens
  the table, and a table holding only a caption shrinks to it. The
  table's box, as `getBoundingClientRect()` reports it, includes its
  captions. Captions used to be laid out inside the border at the
  width of the cells, so a two-letter table squeezed its caption into
  one word per line.
* Paint: a `<video>` with no frame and no poster to show paints
  nothing, so its own background shows through, unless it has
  `controls`. Such a video used to cover its box with a dark grey
  rectangle, drawn 4px up and left of the box when the video had a
  margin. A video that had not loaded, or failed to, covered The
  Guardian's video cards and Apple's product tiles with a black panel.
* Layout: an empty inline element in a line that has no line box (only
  empty elements, collapsible spaces and absolutely positioned elements,
  such as the `<source>` elements before a block `<img>` in a
  `<picture>`) reports a 0x0 rectangle at the line's position, after the
  margins it collapses with, and follows `text-align`, `text-indent` and
  `direction`. It reported 0,0 at the page's top-left corner, or a
  rectangle as tall as its font. Such a line no longer stops the margins
  around it from collapsing, and an element holding only white space
  (`<span> </span>`) counts as empty.
* DOM: an empty inline element (`<span></span>`, an empty link)
  reports a zero-width rectangle at its place in the line from
  `getBoundingClientRect()` and `getClientRects()`, as tall as its
  font. It used to report an empty rectangle at the page's top-left
  corner, so scripts that measure such markers (Wikipedia's citation
  metadata spans, scroll anchors) saw them at 0,0.
* Layout: `<source>` and `<track>` elements generate boxes when their
  `display` is not `none`, as HTML's rendering rules have it: inside a
  `<picture>` they lay out like any other empty element, and inside
  `<video>` they stay invisible with the rest of the video's children.
  The engine dropped them from layout, so a page that positions a
  picture's children absolutely, as The Guardian does for every
  thumbnail, measured all of its 676 sources at 0,0.
* CSS: the `width` and `height` attributes of an outer `<svg>` element
  map to the CSS `width` and `height` properties, as SVG 2 has it, so a
  stylesheet that sets only one of them keeps the other from the
  attribute, and lengths in `em` or `%` resolve. An `<svg width="24">`
  styled `height: 1rem` was drawn 16px wide from its viewBox's ratio
  instead of 24px wide, which shifted IMDb's reaction counts 8px left.
* Layout: a line that holds nothing but absolutely positioned elements,
  empty inline elements and collapsible spaces takes no height, as CSS
  requires of such lines. An absolutely positioned element between two
  empty inline elements (`<span></span> <svg style="position:
  absolute"></svg> <span></span>`) gave its line a full line height,
  which pushed everything below it down; YouTube's `<body>` was 11px
  tall instead of 0px.
* Layout: a `line-height` given as `calc()` with a length
  (`calc(0.0625rem * 24)`, `calc(1.5em)`, `calc(150%)`) sets the
  line height. Such values fell back to `normal`, while
  `getComputedStyle` reported the right value. Booking.com sets its
  line heights this way, so its text lines were laid out at the font's
  normal height: a two-line hotel name was 38px tall instead of 48px.
* Layout: an inline element whose `line-height` equals its block's
  keeps that line height inside an outer inline element with a
  different one. `<a style="line-height: 18px"><span style="line-height:
  20.8px">` in a block with `line-height: 20.8px` laid its lines out
  18px tall, as if the span had no line height of its own; AP News
  headlines are built this way.
* JavaScript: in strict-mode code, `return f()` inside a `try` block
  with a `catch` is no longer turned into a tail call. The tail call
  reused the frame and dropped the live `catch`, so an exception thrown by
  `f` escaped the `try` and aborted the script: helpers such as
  `try { return fn() } catch (e) { return fallback }`, common in bundled
  code, stopped whole scripts (BBC's paywall script, among others). A
  `return` in a `catch` clause without `finally` is still a tail call.
* Service workers: `Client`, `WindowClient` and `Clients` exist in the
  worker scope, a message from the page arrives with a `WindowClient` as
  its `source` (with `id`, `url`, `type`, `postMessage()`, `focus()`), and
  `clients.matchAll()` and `clients.get(id)` return that client. A worker
  that checked `event.source instanceof WindowClient` threw a
  ReferenceError on every message: Amazon's service worker logged six
  errors per page load and never answered the page.
* JavaScript: an external classic script is decoded with the charset of
  its `Content-Type` (or the `<script charset>` attribute, or a UTF-16
  byte order mark) before it runs, and invalid UTF-8 becomes U+FFFD, as in
  other browsers. Scripts were handed over as raw bytes, so a script
  served as `charset=iso-8859-1` with an accented letter failed whole with
  "invalid UTF-8 sequence": ESPN's Spanish-language i18n script, and the
  scripts that depend on it, never ran. Module scripts stay UTF-8.
* DOM: `URLSearchParams.prototype.forEach` walks the live list, so an
  entry deleted or added inside the callback changes the rest of the loop,
  as the specification and other browsers do. It walked a copy, which
  failed core-js's feature test (delete during forEach must give "a1c3"):
  core-js then replaced `URLSearchParams` with its polyfill, and Roblox's
  page threw "Incorrect invocation" from it.
* JavaScript: an iframe's scripts get a microtask checkpoint after each
  script, as the top-level document's already did, so a promise callback
  queued by one script runs before the next script starts. Frame scripts
  ran back to back and their promise callbacks only ran after the last
  one: YouTube's embed defines `writeEmbed` in a promise callback and calls
  it from the next inline script, so every embedded YouTube player (on AP
  News and most news sites) stayed black with "writeEmbed is not defined".
* DOM: `<link rel="preload">` loads for every known `as` (style,
  script, font, image, track, fetch), not only `style`, in the
  background, and reuses what the engine's preloader already fetched; a
  preload that becomes a stylesheet takes its `load` from the preload's
  response and keeps one resource timing entry. A `media` that does not
  match or a `type` the `as` cannot use skips the preload without an
  event, CSP (with the element's nonce) and mixed-content blocking give
  `error`, and `fetch` and `track` preloads load on any HTTP response,
  the others on a 2xx status, each link by its own rule when two links
  share one fetch. A link also loads again when it is inserted again;
  switching `rel` back from `stylesheet` to `preload` fetches nothing,
  so a handler that toggles `rel` cannot loop. An `as=image` preload
  with only `imagesrcset` loads the chosen candidate, and a preload does
  not hold back the window `load` event.
* Cache: shutting the cache down now waits for a cache write that is
  still running on a network thread. The write could see the cache
  directory already freed, build a relative path from the cache key,
  and leave the response body as a file named by 62 hex characters in
  the directory the browser was started from. A body path is now never
  built without a cache directory.
* CSS: `mask-size`, `mask-position` and `mask-repeat` (and their
  `-webkit-` forms, the `mask-position` shorthand and the position, size
  and repeat parts of the `mask` shorthand) are supported, and an image
  mask applies to the whole element: its background, borders and
  content. Image masks used to fill only the background colour, scaled
  to fit and centred, whatever the mask's own size and position said. A
  mask on a transformed element is now built in the element's
  transformed space, so it stays aligned with what it masks. Google's
  chat assistant masks its background glow, a gradient, with half of an
  SVG, and covered the whole page in flat blue.
* Layout: percentages in grid column sizes (`50%`, `calc(100% - 380px)`,
  `minmax(30%, 1fr)`) resolve against the grid's content width, as CSS
  requires, not against the width left after the gaps. AP News's main
  column, `calc(100% - 40px - 340px)` beside a 40px gap, was 40px
  narrower than in other browsers, and every story in it wrapped
  differently.
* Paint: an element that starts a 3D rendering context
  (`transform-style: preserve-3d` or `perspective`) paints with its own
  2D transform. The transform was dropped while hit-testing kept it, so
  DuckDuckGo's off-canvas side menu, moved out of view with
  `translate3d`, covered the right of the page and could not be closed.
* Layout: the viewport takes its `overflow` from the root element, and
  from `<body>` only when the root's `overflow` is `visible`, as CSS
  Overflow specifies. Any `overflow: hidden` on `<html>` or `<body>`
  locked the page, so a page styling `html { overflow: auto }` and
  `body { overflow: hidden }` could not scroll (DuckDuckGo results).
* Layout: a grid container whose height comes from its parent, as a
  stretched grid item or a flex item with `flex: 1`, sizes its `fr` rows
  against that height. The rows were sized as if the height were
  unknown, so a `1fr` row took only its content and a footer row sat
  right under it instead of at the bottom (Gemini's sidebar "Sign in").
* Paint: CSS `filter` (`blur()`, `grayscale()`, `brightness()` and the
  other bitmap functions) applies to any block, table or cell, not only
  to images: the box and its descendants are painted into a layer with
  room for the blur, filtered, then composited. Large blurs are drawn at
  a lower resolution, as other browsers do, so a `blur(146px)` glow
  costs a few milliseconds. `blur()` is now a Gaussian (three box
  passes) instead of a single box pass. SVG `filter="url(#id)"` applies
  when the filter is made of `feGaussianBlur` primitives, so blurred SVG
  shapes and SVG mask images (Gemini's background glow) are soft.
* Layout: a `1fr` grid column (and `minmax(auto, 1fr)`) is never narrower
  than the min-content width of its items, as `1fr` means
  `minmax(auto, 1fr)`: when the columns do not fit, they keep that width
  and the grid overflows, instead of squeezing every column. Items that
  scroll or set `min-width` keep a zero floor. The Guardian's
  six-column highlights carousel squeezed its 300px cards to 140px.
* DOM: `<link rel="preload" as="style">` fires `load` (or `error`) once
  its fetch ends, and changing a `<link>`'s `rel`, `href` or `as` loads
  it again: a link that becomes `rel="stylesheet"` applies its sheet and
  fires `load`. The common async-CSS pattern,
  `<link rel="preload" as="style" onload="this.rel='stylesheet'">`,
  never applied its sheet, so chatgpt.com kept its narrow-screen styles
  and its cookie dialog covered the whole page in white.
* Layout: a table caption's `::before` and `::after` are built like a
  table cell's, so a floated or block pseudo-element inside a caption is
  a float or a block, and an absolutely positioned one is laid out.
  Captions turned every pseudo-element into inline text, so the floated
  magnifier slot in Wikipedia's thumbnail captions took no room and the
  caption text wrapped differently from other browsers.
* Performance: forced style updates after script writes to inline styles
  recompute far fewer elements. An element whose style an animation
  rewrites is recomputed alone, with its descendants kept unless the
  values they inherit change; a `style` attribute change no longer
  re-runs `:has()` invalidation when no selector tests that attribute;
  and custom-property maps are compared layer by layer instead of by
  flattening every inherited variable. On deno.com, whose GSAP code reads
  `getComputedStyle` after each inline write, a style pass went from
  about 300ms to about 21ms.
* Layout: an inline element with `position: relative` (or any other
  containing-block trigger) is the containing block of its absolutely
  positioned descendants, which were laid out against the page instead;
  an absolutely positioned `::before`/`::after` of an inline element is
  laid out as a box rather than having its text pasted into the line;
  and an absolutely positioned box whose position comes from where it
  sits in a line starts at that line's top rather than at the first
  line's. MDN's external-link icons, drawn by an absolute `::after` of
  each link, appear after the link text as in other browsers.
* Layout: text decorations propagate from a block to the text of its
  block descendants, as CSS requires: a `display: block` or `flex` link
  around a `<div>` or `<p>` underlines its text, and `text-decoration`
  on a flex or grid container reaches its items. Only the element whose
  inline content held the text was consulted. Propagation stops at
  floats, absolutely positioned boxes and inline-blocks, and an element
  with `display: contents` decorates nothing (MDN's banner link).
* Layout: `margin-left: auto` and `margin-right: auto` on an image, video
  or SVG flex item push it along the line as they do for other items.
  Laying out a replaced item recomputed its margins from the style and
  dropped the share of free space the auto margin had taken, so
  kotlinlang.org's menu arrows sat right after their labels instead of
  at the right edge of each card.
* CSS: the legacy `-webkit-linear-gradient()`, `-webkit-radial-gradient()`
  and their repeating forms are understood, with their old conventions
  (angles measured from east, counter-clockwise; a bare side naming where
  the gradient starts; `position, shape` for radials), as Chromium and
  Firefox still accept them. vuejs.org's tagline gradient and older
  sites' button and banner gradients were dropped.
* CSS: `background-clip: text` (and `-webkit-background-clip: text`)
  paints the background only inside the glyphs of the element's text,
  for blocks and for inline elements, and `-webkit-text-fill-color` sets
  the colour text is filled with. Gradient headlines (nodejs.org's "Run
  JavaScript Everywhere", Tailwind's `bg-clip-text text-transparent`)
  showed a solid gradient rectangle with the text cut out of view.
* Layout: the text of a block `::before`/`::after` collapses its white
  space like any other text, so the widespread clearfix
  `content: " "; display: block; clear: both` no longer adds an empty
  line under every container that uses it. NPR's front page came out
  700px taller than in Chromium, EFF's tagline sat 64px low, and apple.com
  and Smashing Magazine had gaps between sections.
* Layout: a line break from `<br>` drops the collapsible spaces around it,
  so the next line no longer starts with a space ("one <br> two" put
  " two" on the second line), and a `<br>` styled `display: block` or
  `flex` still breaks the line as in other browsers instead of joining
  the text on both sides: rust-lang.org's tagline read "everyoneto
  build" on one line.
* Layout: a block's negative horizontal margins reduce its parent's
  max-content width, as in other browsers. The shrink-to-fit measurement
  took the larger of the child's margin box and its content width, so
  negative margins never counted: Wikipedia's main-menu button
  (`margin: 0 -12px`)
  made its header slot 44px wide instead of 20px and pushed the logo
  24px to the right; inline-blocks, floats, table cells and flex items
  holding such a block came out too wide in the same way.
* SVG: icons drawn through `<use>` take `currentColor` from where they are
  used. A sprite's `<symbol>` lives in a hidden `<svg>`, and its paths
  resolved `fill="currentColor"` against that tree's colour, so every
  sprite icon (Bootstrap, svelte.dev and most icon sets) came out black
  instead of in the colour of the link or button around it.
* Layout: images and SVGs sized with `calc()` contribute that size to grid
  and table tracks. The min-content contribution of a replaced element read
  only its laid-out width and fell back to 200px, so Tailwind's `size-4`
  icons (`calc(var(--spacing) * 4)`) widened an `auto` grid column to 200px:
  tailwindcss.com's "Quick search" label wrapped onto two lines.
* Paint: an absolutely positioned `::before`/`::after` is painted in tree
  order with the other positioned boxes of its stacking context. Its box
  has no DOM node of its own, so the deferred-layer sort could not place it
  and it came last, above every later `position: relative` element: the
  hero heading, button and illustration on svelte.dev were hidden under the
  hero's `::before` gradient.
* JavaScript: the CSS Font Loading API loads fonts. `new FontFace(family,
  source)` kept neither its `url()` source nor its `ArrayBuffer`, `load()`
  only flipped `status`, and `document.fonts` ignored `add()`, so fonts a
  page loaded from script never rendered. `url()` sources now load through
  the `@font-face` loader (resolved against the document base), buffers are
  installed from memory, `status` and `loaded` settle to `loaded` or
  `error`, and `document.fonts` is a set: `add`, `delete`, `clear`, `has`,
  `size`, `forEach`, `values`/`keys`/`entries` and `for…of`. Faces added
  while unloaded start loading.
* Layout: `<em>`, `<i>`, `<cite>` and `<dfn>` follow their computed
  `font-style`. The inline builder made them italic by tag name even when a
  stylesheet set `font-style: normal`, so Stripe's hero heading (an `<em>`
  styled upright) rendered slanted. The user-agent stylesheet already makes
  them italic.
* HTML: `<base href>` applies to subresources. Scripts, stylesheets, images
  and the speculative preloader resolved relative URLs against the page URL,
  so a page with `<base href="/assets/">` (or an Angular app with
  `<base href="/">` opened on a nested route) loaded none of them. Link
  clicks, form actions, media and the favicon follow the base too. Only
  `a.href` and other script-visible URLs honoured it before. CSP `base-uri`
  still applies, and the referrer and CSP `'self'` stay the page URL.
* Paint: gradient backgrounds honour `background-size`,
  `background-position` and `background-repeat`. A gradient always filled
  its whole box, so a `linear-gradient(red, red) 0 100% / 100% 2px
  no-repeat` underline bar became a solid block and tiled dot or stripe
  patterns became one large shape. Inline elements (`<span>`, `<a>`) now
  paint their gradient backgrounds as well; only `url()` images were drawn.
* Windows: the build moves from MSYS2's MINGW64 environment to UCRT64.
  MSYS2 no longer ships GTK 4 for MINGW64, so `pacman` could not install
  the toolchain and the Windows CI failed before compiling. The packaging
  scripts look for the UCRT64 prefix first, and `docs/Windows.md` gives
  the UCRT64 package names.
* Layout: desktop builds ignore the width in `<meta name="viewport">`, as
  desktop browsers do. A page asking for `width=1120` (Wikipedia) was laid
  out 1120px wide in a narrower window, so its narrow-window media queries
  and `matchMedia()` never matched and the page scrolled sideways. Android
  and iOS keep honouring it.
* Headless runs look for `<video>` elements once per layout instead of on
  every settle tick, matching the interactive renderer.
* Style: elements whose style reads an attribute through `attr()` are
  restyled when one of their attributes changes instead of on every
  relayout, so forced layouts on image-heavy pages skip most of the tree.
* Layout: text with a CSS `line-height` no longer re-runs line breaking on
  every relayout just to read back its line heights; they are cached with
  the text measurement. Speedometer 3.1's NewsSite suites, which force
  ~150 layouts per run, are about 30% faster.
* Images created by script inside a frame resolve their relative `src`
  against the frame's document even before they are inserted, and image
  loads belonging to a removed frame's document are dropped instead of
  being refetched against the parent page (Speedometer's NewsSite suites
  no longer request hundreds of 404ing placeholders).
* JavaScript: `Atomics.waitAsync` is available, `Atomics` operations check
  detached and immutable buffers in the order the specification gives, and
  `Atomics.wait` no longer returns `"timed-out"` early on Windows. Exporting a
  binding under the string name `"*"` works. The engine now passes all of
  test262 (102,988 test runs) except two SpiderMonkey staging tests that
  contradict the specification.
* JavaScript: more fixes from the SpiderMonkey test suite: `Set` methods
  and typed-array `set`/`sort`/`with` follow the specified order of
  observable steps, class heritage and computed keys run in strict mode,
  `super[expr]` evaluates `expr` first, logical assignment to a `const`
  short-circuits, Annex B block functions in `if` clauses and duplicate
  declarations behave as in other browsers, several missing early
  SyntaxErrors are reported, and legacy `fn.arguments` works.
* JavaScript: fixes from the SpiderMonkey test suite: `new Function`
  rejects parameter lists that only parse together with the body, legacy
  `fn.caller` is `null` for strict, native and top-level callers, legacy
  date strings with `-07` offsets parse, `Array.from`/`Map`/`Set` close
  iterators only when the specification says so, `RegExp.prototype.source`
  escapes line terminators, and `Math.acosh`/`asinh` are accurate.
* JavaScript: decorators (`@dec` on classes, methods, getters, setters,
  fields and `accessor` elements, with `context.access`,
  `addInitializer` and `Symbol.metadata`) and auto-accessors
  (`accessor x = 1`) are supported.
* JavaScript: calls in tail position of strict-mode code reuse the
  caller's frame, so deep recursion written in tail form (including
  through `?:`, `&&`, `||`, `??` and catch clauses) no longer overflows the
  stack, and such calls are faster.
* JavaScript: `ShadowRealm` is available: `evaluate` runs code in a
  separate realm and `importValue` loads a module there, with only
  primitives and wrapped functions crossing the boundary.
  `Promise.allKeyed` and `Promise.allSettledKeyed` await the values of an
  object's own enumerable properties. The legacy `RegExp.$1`…`$9`,
  `lastMatch` and related statics are read-only (except `input`), throw for
  a receiver other than `RegExp`, and are cleared by a match of a `RegExp`
  subclass or another realm's regexp; a `String.prototype.replace` that
  deletes matches updates them too.
* JavaScript: Temporal is built into the engine and follows the current
  specification for the ISO 8601 calendar: `PlainDate`, `PlainTime`,
  `PlainDateTime`, `PlainYearMonth`, `PlainMonthDay`, `ZonedDateTime`,
  `Instant`, `Duration` and `Temporal.Now`, with `round()`, `total()`,
  `relativeTo`, every rounding mode, the RFC 9557 string formats and
  `Date.prototype.toTemporalInstant`. Arithmetic is exact to the
  nanosecond. test262's Temporal tests all pass.
* JavaScript: Temporal uses the system time zone database, so
  `ZonedDateTime` accepts IANA names such as `Europe/Oslo` and follows
  their daylight-saving rules, and `Temporal.Now.timeZoneId()` reports the
  system zone. On Windows the database is read from `TZDIR` or a
  `share/zoneinfo` folder next to the browser.
* JavaScript: Temporal supports the calendars of ECMA-402: `buddhist`,
  `chinese`, `coptic`, `dangi`, `ethioaa`, `ethiopic`, `gregory`,
  `hebrew`, `indian`, `islamic-civil`, `islamic-tbla`,
  `islamic-umalqura`, `japanese`, `persian` and `roc`, with `era`,
  `eraYear`, leap-month codes such as `M05L`, and date arithmetic in each
  calendar. On Windows, `Temporal.Now.timeZoneId()` maps the system zone
  to its IANA name, and the Windows package ships the time zone database.
  Zones in different countries, such as `Europe/Oslo` and `Europe/Berlin`,
  are never treated as the same zone.
* JavaScript: deferred module imports. `import defer * as ns from "m"`
  and `import.defer("m")` load and link a module but evaluate it only
  when a property of its namespace is first read. Its top-level-await
  dependencies are still evaluated ahead of time. Source phase imports
  (`import source x from "m"`, `import.source("m")`) parse, and
  `%AbstractModuleSource%` is available to hosts. JavaScript modules have
  no source form, so importing one in the source phase throws a
  `SyntaxError`. The test262 tests for both proposals pass.
* JavaScript: the browser's own `Intl` (`src/js_intl.c`) is gone; every
  page, worker and test262 run uses the engine's CLDR-generated `Intl`,
  whose default locale is now the page's `navigator.language`.
* JavaScript: `Intl.Segmenter` splits text into graphemes, words and
  sentences with the Unicode 17 UAX #29 rules (extended grapheme clusters,
  emoji ZWJ sequences, Indic conjuncts), runs of Thai, Lao, Khmer and
  Myanmar letters kept together as words, and `isWordLike`. It passes every
  case of the Unicode break test files.
* JavaScript: `Intl.ListFormat`, `Intl.RelativeTimeFormat`,
  `Intl.DisplayNames` and `Intl.DurationFormat` join the engine's `Intl`.
  Lists and relative times use CLDR patterns (with the Spanish `y`/`e`,
  `o`/`u` and Hebrew `ו` rules), display names cover languages with
  dialect names, regions, scripts, currencies, calendars and date-time
  fields, and `DurationFormat` handles every style including `digital` and
  fractional seconds. `Temporal.Duration.prototype.toLocaleString` formats
  through it.
* JavaScript: the engine's `Intl.DateTimeFormat` formats dates in the
  Gregorian, Buddhist, Japanese, ROC, Chinese, Dangi, Hebrew, Islamic,
  Persian, Indian, Coptic and Ethiopic calendars with CLDR patterns, the
  skeleton matcher, `dateStyle`/`timeStyle`, day periods, fractional
  seconds, every `timeZoneName` style (metazone names for 13 languages),
  `formatRange` with CLDR interval patterns, and Temporal values;
  `Date.prototype.toLocaleString` and the Temporal `toLocaleString`
  methods use it. Named time zones come from the system tz database, and
  on Windows from the registry when no tz database is installed.
* JavaScript: `Intl` moves into the QuickJS engine, generated from
  Unicode CLDR 48 without ICU. Language tags are canonicalized per UTS #35
  (aliases, likely subtags, extension values) and `Intl.Locale` has the
  full API including `maximize`, `minimize`, `getWeekInfo`,
  `getTextInfo` and the other info methods. `Intl.NumberFormat` supports
  every v3 option: exact decimal strings, nine rounding modes, rounding
  increments and priorities, compact, scientific and engineering notation,
  units, currencies with accounting signs, `formatRange` and
  `formatToParts`, in about 100 languages and their numbering systems.
  `Intl.PluralRules` covers every CLDR language, and `Intl.Collator`,
  `localeCompare` and Turkish/Lithuanian `toLocaleUpperCase`/
  `toLocaleLowerCase` are locale-aware.
* JavaScript: an assignment resolves its target before evaluating the
  right-hand side. A strict-mode assignment to an undeclared global throws
  even when the right-hand side creates it, and a `var` introduced by a
  direct `eval` in the right-hand side no longer captures the store.
* JavaScript: QuickJS is updated to quickjs-ng 9b06171. Template
  literals convert each substitution to a string as soon as it is
  evaluated, and engine-internal errors can no longer be caught by page
  scripts. Failures in WebGPU, WebAssembly, `getRandomValues` and the
  compression streams throw catchable `TypeError`/`RangeError` instead.
* JavaScript: a module's top-level `using` and `await using` bindings can
  be exported, and functions declared in the module see them.
  `Function.prototype.toString` of a built-in whose name is not an
  identifier, such as the `RegExp.$&` getter, prints the name as a
  computed key. test262 reports no failures on the enabled tests.
* DOM: the HTML insertion methods `appendHTML`, `prependHTML`,
  `beforeHTML`, `afterHTML` and `replaceWithHTML`, with their
  `…Unsafe` variants, are available on elements, shadow roots and
  character data. They parse with the right context element (the
  parent, the shadow host or the owning `<template>`) and support
  declarative shadow roots. The `Unsafe` variants run scripts when
  `runScripts: true` is given. The safe variants strip scripts,
  embedding elements, event-handler attributes and `javascript:` URLs,
  and do nothing on `<script>` elements. Both kinds honour a
  `sanitizer` option's `removeElements`/`elements` lists. They throw
  `HierarchyRequestError` where the specification requires it.
* DOM Ranges: exceptions thrown by `Range` methods are created in the
  range's own window. A range in an `<iframe>` document used to throw
  the top window's `DOMException`, so `e instanceof
  frame.contentWindow.DOMException` was false.
* README: the conformance table uses a full re-run with the corrected
  test runner. The earlier HTML figure missed about 88,000 subtests
  that the runner had wrongly recorded as crashes.
* CSSOM: `@position-try` rules appear in `cssRules` as
  `CSSPositionTryRule`, with `name`, `cssText` and a `style` of type
  `CSSPositionTryDescriptors`. The descriptors expose only the
  properties allowed in a position-try block (insets, margins, sizes,
  self-alignment, `position-anchor`, `position-area`) and drop any
  others. Editing them through `setProperty`, `cssText` or the
  property accessors updates the fallback positions on the page.
* CSS Masking: `mask-border` and its longhands (`mask-border-source`,
  `-slice`, `-width`, `-outset`, `-repeat`, `-mode`) parse, serialize,
  inherit, interpolate and composite the way the matching
  `border-image` properties do, with the mask-border initial values
  (`slice: 0`, `width: auto`, `mode: alpha`). Painting with a mask
  border is not implemented yet.
* HTML rendering: an `<iframe>` with no `width`/`height` attribute or
  CSS size now takes the 300×150 default size of a replaced element,
  as in other browsers. It used to stretch to its container's width
  and grow to its document's height.
* Forms: the `select` event of text controls now follows the HTML
  text-selection APIs. It is queued as a task instead of dispatched
  synchronously, fires only when the selection or direction actually
  changed, and several changes before it runs produce one event. This
  also applies to disconnected elements.
* HTML focus: a focused form control that becomes disabled, for
  example through a disabled ancestor `<fieldset>`, loses focus at the
  next rendering update, as the HTML focus-fixup rule requires.
  `document.activeElement` falls back to the body, and `blur` and
  `focusout` fire.
* Performance: a custom property whose `var()` expansion grows to the
  1 MB substitution limit no longer makes every restyle quadratic.
  The container-unit scan re-measured the remaining text at every
  digit, and the exponential-blowup test page took 19 s to style. It
  now takes 3.5 s, most of it the capped substitution itself.
* Security: `HTMLSelectElement.add()` did not check its argument.
  Adding an `<option>` that contains the select made the option its own
  ancestor, and the renderer then looped forever. `add()` now follows
  the HTML algorithm: it accepts only `option`/`optgroup`, throws
  `HierarchyRequestError` for an ancestor and `NotFoundError` for a
  `before` element outside the select, counts options inside
  optgroups for a numeric `before`, and inserts next to the reference
  even when it is in an optgroup.
* Security: deeply nested elements whose `min-width` or `max-width` is
  an intrinsic keyword (every `<fieldset>` has
  `min-inline-size: min-content` in the UA stylesheet) took exponential
  time to lay out. Each level measured its subtree twice, so 100
  nested fieldsets hung the renderer. The measurement is now reused,
  and that page lays out in under a second.
* Security: a module graph where a dependency failed to load and other
  modules imported the failed module through a cycle could crash the
  renderer. The failed module was freed while the cycle still pointed
  at it, and the next script that imported it ran into the freed
  memory. Modules whose resolution failed now stay registered and
  reject every later import with a fresh `TypeError`.
* Images: `img.width` and `img.height` report the rendered content box
  instead of the border box. An SVG image without a `width`, `height`
  or `viewBox` takes the 300×150 default object size, and a missing
  dimension falls back to that default, instead of a 512-pixel square.
  The window `load` event now also waits for images that scripts
  inserted before it fired.
* CSS Sizing / Containment: size containment now affects layout. The
  block size is contained by `contain: size`/`strict`,
  `container-type: size` or `content-visibility: hidden`, the inline
  size also by `contain: inline-size` and `container-type: inline-size`.
  A contained box is sized as if empty, or from the new
  `contain-intrinsic-width`/`-height` (logical
  `-block-size`/`-inline-size`, shorthand `contain-intrinsic-size`),
  which accept `none`, a length, or `auto` with either. Their lengths
  interpolate. Content that overflows a contained box still scrolls.
* CSS Text: `text-align-last` and `text-justify` are supported, both
  inherited. In justified text, `text-align-last: justify` stretches
  the last line too, `center`/`right`/`end` place it accordingly, and
  `text-justify: none` turns justification off. `distribute` is parsed
  as its alias `inter-character`.
* README: conformance numbers from the local web-platform-tests and
  test262 runs, and the new CSS Color, anchor positioning, Shapes and
  animation-composition coverage in the feature list.
* DOM: `offsetTop`, `offsetLeft` and `offsetParent` of elements inside
  an `<iframe>` are measured within the frame's own document. They
  used to include the frame's position in the embedding page, which
  sent scripts that pass those offsets to `elementFromPoint()` (image
  maps, drag handles, tooltips) far outside the frame.
* HTML rendering: the UA stylesheet now has the bidirectional-text
  rules from the HTML rendering section. Block containers, sectioning
  and heading elements, table parts, lists, `bdi` and `output` get
  `unicode-bidi: isolate`. So does any element with `dir=ltr`, `rtl`
  or `auto` (matched case-insensitively). `bdo` is `isolate-override`,
  and `dir=auto` search/tel/url/email inputs, textareas and `pre` use
  `plaintext`. Inline elements with a `dir` attribute are now isolated
  from the surrounding text, as in other browsers.
* Animations: `filter` and `backdrop-filter` interpolate the way
  Filter Effects specifies. Function lists interpolate per function,
  the shorter list is padded with identity functions, and `none` acts
  as the identity list. Results are clamped to each function's range.
  `drop-shadow()` colors interpolate premultiplied. Composition `add`
  appends the lists and `accumulate` sums matching functions. The
  computed value is now canonical: amounts as numbers clamped to
  their range, `hue-rotate()` in degrees, `blur()` in pixels,
  `drop-shadow()` as color + three lengths with `currentcolor`
  resolved, and quoted `url()`.
* CSS Fonts: `font-size-adjust` is a known, inherited property. It
  accepts `none`, an optional metric (`ex-height`, `cap-height`,
  `ch-width`, `ic-width`, `ic-height`) followed by a number, `calc()`
  or `from-font`, and leaves the default `ex-height` out when
  serializing. `from-font` computes to the primary font's aspect value.
  Values with the same metric interpolate and add as numbers without
  going negative. Glyph sizing does not use it yet.
* CSS Shapes: the `shape()` function (`from`, `move`/`line`/`hline`/
  `vline`/`curve`/`smooth`/`arc` commands with `to` or `by` endpoints,
  control-point anchors, arc sweep/size/rotation and `close`) parses
  for `shape-outside` and `clip-path`. Its computed value resolves
  positions and lengths, and it interpolates command by command,
  also against a `path()` that has the same command list. `clip-path`
  basic shapes now share the `shape-outside` parser, so invalid shapes
  are rejected, positions and radii serialize canonically,
  `border-box` drops out next to a shape, and `getComputedStyle`
  resolves lengths and percentages.
* CSS Shapes: `shape-outside` accepts `path()`, with an optional fill
  rule. Its path data keeps the commands as written in the specified
  value and becomes absolute in the computed value
  (`m 10 10 h 80` → `M 10 10 H 90`). Paths with the same command
  sequence interpolate segment by segment; any other pair animates
  discretely.
* Animations: basic shapes interpolate and add. `shape-outside` and
  `clip-path` transitions and keyframes between `circle()`,
  `ellipse()`, `inset()`/`rect()`/`xywh()` and `polygon()` values
  blend radii, positions, insets, corner radii and points component
  by component (mixed lengths and percentages become `calc()`), and
  `composition: add` sums them. Shapes of different kinds, different
  reference boxes or polygons with different point counts stay
  discrete. `polygon()` accepts the CSS Shapes 2 `round <length>`
  corner radius.
* CSS Shapes: `shape-outside`, `shape-margin` and
  `shape-image-threshold` are real properties now. Basic shapes
  (`circle()`, `ellipse()`, `inset()`, `rect()`, `xywh()`,
  `polygon()`) and shape boxes parse with the specification's
  validity rules and serialize in canonical form: positions reorder to
  horizontal-first, default radii and `margin-box` drop out, inset and
  corner-radius lists collapse like the `margin` shorthand, and
  `calc()` keeps relative units. Computed values resolve lengths
  against the element's font and the viewport, positions to
  percentages, and `rect()`/`xywh()` to `inset()`. Floats do not yet
  wrap around the shape.
* Animations: transform lists interpolate as CSS Transforms specifies.
  Lists of different lengths are padded with identity functions, so
  `translateX(0)` → `translateX(100px) rotate(90deg)` animates both
  functions instead of jumping. Functions that do not match, and
  `matrix()` values, interpolate through the 2D matrix decomposition
  (translate, scale, rotation, skew) instead of component by component.
  `perspective()` interpolates through 1/d. Singular 3D matrices stay
  discrete. Keyframes written as `initial`, `inherit`, `unset` or
  `revert` resolve to the matching computed value before interpolation.
  The individual `translate`, `scale` and `rotate` properties, and
  `transform-origin`/`perspective-origin`, compose by combining values
  rather than concatenating function lists. 2,376 more interpolation
  and composition subtests pass.
* CSS: the `columns`, `flex-flow`, `list-style`, `animation-range`,
  `scroll-margin-block`/`-inline`, `scroll-padding-block`/`-inline` and
  `position-try` shorthands accept CSS-wide keywords (`initial`,
  `inherit`, `unset`, `revert`, `revert-layer`) and expand them to their
  longhands. These declarations used to be dropped, so
  `CSS.supports('columns', 'initial')` was false and removing such a
  shorthand from an inline style left its longhands behind.
* JavaScript: module scripts fetched over HTTP must be served with a
  JavaScript MIME type, and `import ... with { type: "json" }` modules
  with a JSON MIME type (`application/json`, `text/json` or `*/*+json`).
  The Content-Type is parsed as the MIME Sniffing spec says, so a value
  with control characters, separators or non-ASCII characters in its
  type or subtype is rejected. Rejected and failed module fetches throw
  `TypeError`, as in other browsers, instead of `ReferenceError`.
* CSS: anchored boxes that overflow fall back through
  `position-try-fallbacks`. The flip tactics (`flip-block`,
  `flip-inline`, `flip-start`, `flip-x`, `flip-y`) mirror insets,
  margins, self-alignment, `anchor()` sides (percentages included) and
  `position-area`. `@position-try` rules supply replacement declarations,
  and `position-area` values can be options themselves. The first option
  whose box fits its inset-modified containing block wins; if none fits,
  the base position is used. `position-try-order` sorts the options by
  available width or height. 286 more css-anchor-position subtests pass.
* HTML: `<input type=color>` supports the `alpha` and `colorspace`
  attributes and their `alpha`/`colorSpace` IDL reflections. Its value
  now accepts any CSS color (named, `rgb()`, `oklch()`, `color()`, ...)
  through the CSS Color module. Without `alpha` it serializes as `#rrggbb`
  in `limited-srgb` and as `color(display-p3 ...)` in `display-p3`; with
  `alpha` the alpha channel is kept. Values that do not parse become
  opaque black. WPT `color.window.html` goes from 21 to 187 of 196.
* HTML: `<script>` decides whether to run from its `type` and `language`
  attributes as the HTML spec says. Every JavaScript MIME type essence
  now runs: `application/ecmascript`, `application/x-javascript`,
  `text/javascript1.0`–`1.5`, `text/jscript`, `text/livescript`,
  `text/x-ecmascript` and the rest, case-insensitively and with
  surrounding whitespace ignored. So does a `language` attribute naming
  a JavaScript type. Before, only `text/javascript` and
  `application/javascript` ran. `module` and `importmap` still have to
  match exactly. 618 more WPT subtests pass in scripting-1.
* CSS: anchor positioning. `anchor-name` and `position-anchor` tie an
  absolutely or fixed positioned box to an anchor element, the last one
  in tree order carrying the name. Its insets can use `anchor()`, its
  sizes, insets and margins can use `anchor-size()`, and both can appear
  inside calc(), min()/max()/clamp() and each other's fallbacks.
  `position-area` places the box in one cell or span of the 3x3 grid
  around the anchor. Auto insets resolve to 0 and normal alignment
  points toward the anchor. `justify-self`/`align-self: anchor-center`
  centers the box on the anchor. A function that cannot resolve falls
  back as the spec says, including in getComputedStyle. `anchor-scope`,
  `position-try-fallbacks`, `position-try-order`, `position-try` and
  `position-visibility` parse and serialize; fallback positions are not
  applied yet. css-anchor-position goes from 445 to 11,564 passing WPT
  subtests.
* CSS: gradient color stops keep their color space in computed values.
  `linear-gradient(in oklch, color(srgb 1 0 0), blue)` used to compute
  to `rgb(255, 0, 0)` for the first stop. It now serializes
  `color(srgb 1 0 0)`, and specified stops use the canonical CSS Color 4
  form. All 932 `gradient-interpolation-method-computed` subtests pass.
* Animations: keyframe composition is implemented. `composite: 'add'`
  and `'accumulate'` on Web Animations keyframes and effects, and
  `animation-composition` on CSS animations and their keyframes, combine
  the keyframe value with the underlying value before interpolating:
  lengths and calc() sums, numbers, colors, rects, shadow lists (added
  as concatenation, accumulated pairwise) and transform lists
  (concatenated, or accumulated function by function). Web Animations
  also extrapolate when the effect's easing pushes progress outside
  0..1, using the first or last keyframe interval as the specs require,
  instead of clamping. Animated integer properties (`order`, `z-index`,
  `column-count`, `orphans`, `widows`, ...) round and stay in range.
  2,328 more WPT interpolation and composition subtests pass.
* CSS: selectors follow the Selectors 4 rules for what may come after a
  pseudo-element. A class, attribute, type selector or combinator after
  one makes the selector invalid (`::before.a`, `::before div`), and so
  does a pseudo-element inside `:not()`, `:has()` or `:is()`. After a
  pseudo-element only user-action pseudo-classes are allowed, or
  `:only-child` on the view-transition tree. `::part()` and `::slotted()`
  may be followed only by the pseudo-elements they allow. The
  `::view-transition-*()` argument grammar is validated (`*`, a name, and
  `.class` tags), and `CSS.supports(selector(…))` reports known
  pseudo-elements that the engine never matches as supported. 1,136 more
  WPT subtests pass in css-view-transitions, css-pseudo and selectors.
* JavaScript: `Promise.try()` returns the callback's promise unchanged
  when it is already an instance of the receiver, as the current spec
  requires, instead of wrapping it in a new one. A unicode regular
  expression no longer finds a match that starts on the second half of
  a surrogate pair (`/\udf06/u.exec('\ud834\udf06')` is `null`), which
  the search prefilter allowed. `TypedArray.prototype.with()` reads
  elements past a buffer shrunk during argument coercion as
  `undefined`: `NaN` in float arrays and a `TypeError` in BigInt
  arrays. Nine more test262 tests pass.
* CSS: colors are parsed and serialized according to CSS Color 4 and 5
  by a new module, `src/css_color.c`. `lab()`, `lch()`, `oklab()` and
  `oklch()` used to be flattened to 8-bit sRGB. They keep their color
  space now, along with `color()` in every predefined space
  (`srgb-linear`, `display-p3`, `a98-rgb`, `prophoto-rgb`, `rec2020`,
  `xyz-d50`/`xyz-d65`) and `none` components. Relative color syntax
  (`rgb(from …)`, `oklch(from …)`, `color(from …)`) is supported, as are
  `color-mix()` with any number of colors in every interpolation space
  and hue method, missing-component carry-forward, powerless hues,
  `alpha()`, `contrast-color()` and `color-layers()`. Specified and
  computed values serialize the way the specs describe, for example
  `color-mix(in srgb, red, blue)` computes to
  `color(srgb 0.5 0 0.5)`. WPT `css/css-color/parsing` passes 11,914
  of 12,154 subtests, up from about 5,200.
* Media: a <video> removed from the document, or whose source is
  replaced or cleared, stops its sound. The player record kept playing
  - and the audio helper kept looping its track - whenever the page
  took the element away without calling pause() first, as single-page
  sites do when they swap content on an in-page navigation; the
  cleanup for abandoned players only ran when two or more were open.
* Media: a video's `videoWidth`/`videoHeight` follow the frames being
  shown and a `resize` event fires when they change. They used to be
  fixed by the first stream, so after an adaptive-quality switch to a
  stream of another shape (YouTube serving a 4:3 video after a 16:9
  start) the page kept sizing the player for the old aspect. libav
  frames are also no longer stretched to the size the decoder opened
  with when the stream's resolution changes, and anamorphic sample
  aspect ratios are applied.
* Media: libavcodec decodes video with frame and slice threads again
  (up to 8 per decoder), as the removed video helper did, and opening a
  WebM/MP4 decoder no longer runs avformat_find_stream_info when the
  container already describes the stream. A YouTube seek that rebuilds
  the decoder now resumes in under a second. The in-tree MP4 demuxer
  caps a fragment run without per-sample fields at 65536 samples and a
  track at two million, so a malformed file cannot make it allocate
  hundreds of megabytes.
* Media: builds without libav - Android, iOS, and macOS without
  FFmpeg - play MP4 and H.264 MSE video through a small in-tree MP4
  demuxer (sample tables, edit lists and fragmented MP4) feeding the
  platform decoder (MediaCodec, VideoToolbox). Their audio has no MP4
  path yet.
* Media: H.264 video and AAC audio are decoded by the operating
  system's own codecs: Media Foundation on Windows, VideoToolbox and
  AudioToolbox on macOS and iOS, MediaCodec on Android, and GStreamer
  (VA-API, V4L2 or an installed software decoder) on Linux and the
  BSDs. The browser ships no H.264 or AAC decoder, so it pays no codec
  licence; the LGPL FFmpeg bundled with the macOS and Windows packages
  gains only the MP4 demuxer and the H.264/AAC parsers. MP4 and HLS
  video and H.264 MSE players now play there, and `avc1`/`mp4a`
  report as supported. Media Foundation loads at runtime, so Windows N
  editions without the Media Feature Pack still start. Frames are
  converted to BGRA only when shown, so a seek no longer converts
  every frame between the keyframe and the target.
* Media: MSE video decodes in the renderer again, and the separate
  `nordstjernen-video` process is gone. The renderer keeps each
  appended segment with its time range and feeds the decoder only the
  contiguous run that holds the playhead, so a stream starts on its
  first media segment, a seek rebuilds the decoder at the segment
  holding the target instead of seeking through a byte stream whose
  offsets do not match the original file, and a seek past the buffer
  waits at the target until the page appends it. `SourceBuffer.buffered`
  now lists every disjoint range rather than one range from the first
  to the last byte, so YouTube fetches the segment a seek lands in
  instead of believing the gap is buffered. Evicting segments with
  `remove()` no longer restarts the decoder. Headless runs now drive
  `play()`, `pause()`, `currentTime`, `muted` and `volume` like the
  shell does.
* JS: Streams follow the WHATWG Streams standard. `ReadableStream`,
  `WritableStream` and `TransformStream` queue chunks by size, apply
  backpressure through `highWaterMark`, call `pull()` only when there
  is room, and `pipeTo()`/`pipeThrough()` honour `preventClose`,
  `preventAbort`, `preventCancel` and an abort `signal`. `tee()`,
  `ReadableStream.from()`, async iteration, BYOB readers over byte
  streams (buffers are transferred, not copied), the queuing strategies
  and the controller classes are there too. A stream that pulled
  lazily, as ChatGPT's answer stream does, never delivered a chunk
  before. Not there yet: `byobRequest` is always null and
  `autoAllocateChunkSize` is ignored, so a byte source has to
  `enqueue()` its chunks.
* Fetch: `Response.body` and `Blob.stream()` are byte streams, so
  `getReader({mode: 'byob'})` works on them. The body stream of a
  buffered response is made on first use and copies nothing until it
  is read. `clone()` tees a streamed body and gives the clone its own
  copy of each chunk, and `bytes()` returns its own copy, so
  transferring one buffer no longer empties the other. A body whose
  stream is locked or was already read makes `text()`, `json()`,
  `arrayBuffer()`, `bytes()`, `blob()` and `formData()` reject with a
  TypeError, and `clone()` throws for it; a locked body keeps
  `bodyUsed` false, and reading the body stream of a buffered response
  sets it. Of the streams, fetch body, encoding stream and compression
  web-platform tests, 1802 of 2289 subtests pass, up from 629 of 2039.
* CSS: scroll-driven animations. `scroll-timeline-name`,
  `scroll-timeline-axis` and the `scroll-timeline` shorthand are parsed,
  serialised and reported by `getComputedStyle`, and `animation-timeline`
  takes `none`, a named timeline or `scroll(nearest|root|self
  block|inline|x|y)`. Such an animation follows its scroller's scroll
  position instead of the clock, with iteration count, direction, fill and
  easing applied, and updates on the next frame after a script, wheel or
  scrollbar scroll, laying the page out again when it animates a layout
  property. The nearest scroller is looked up along the containing block
  chain, a `body` whose overflow belongs to the viewport counts as the
  root scroller, and an animation without a declared duration spans the
  whole scroll range. `none` and a name that no element declares hold the
  animation at time zero, with its delay, fill and an auto duration of
  zero applied as on the document clock. `view-timeline-name`,
  `timeline-scope` and the names in the `view-timeline` shorthand are
  parsed, and a name that only they declare runs on the document clock
  like `view()` does, since view timelines are not implemented yet.
  Changing `animation-timeline` between the clock and a scroll timeline
  restarts the animation. A sidebar whose grid columns are driven by a
  named horizontal scroll timeline now opens at its full width. Not yet
  supported: view timelines, `view-timeline-axis` and
  `view-timeline-inset`, scroll timelines shared through
  `timeline-scope`, `animation-delay` and `animation-range` on scroll
  timelines, and the scripting API of a scroll-driven animation.
* Layout: a grid item stretched to its row (`align-self: normal` or
  `stretch`, `height: auto`) has a definite height, so `height: 100%`
  on its children resolves against the stretched size, as in Chrome. A
  child with `height:100%` used to collapse to its content, so content
  meant to sit centred between `1fr` rows stuck to the top instead. A
  stretched item that is itself a flex container is laid out against the
  stretched height, so `justify-content`, `align-items` and `flex-grow`
  inside it use the row height. The stretch respects the item's
  `min-height` and `max-height`, percentages against the grid area, and
  skips items that behave as `start` (`align-self: normal` with an
  `aspect-ratio` or an intrinsic `height`).
* Layout: a column flex container whose height comes from its flex
  parent (a stretched row item or the main size of a column) no longer
  subtracts its padding and border a second time with
  `box-sizing: border-box`, so its children are no longer placed too
  high, and a `height: 100%` card in such a column keeps its size when
  the row is laid out twice.
* Paint: gradients interpolate in premultiplied alpha, as CSS requires.
  A stop that is `transparent` (transparent black) no longer pulls the
  colour of its neighbour towards black, so
  `linear-gradient(transparent, #fcfcfc)` fades without a grey band and
  `linear-gradient(red, transparent)` stays red as it fades. This covers
  linear, radial, repeating and conic gradients and mask gradients; a
  transition hint takes the premultiplied average of its neighbours at
  its position (its curve is still a straight segment through that
  colour). Colour stops placed before the previous stop, for example
  `red 50%, blue 20px`, are clamped to it instead of scrambling the
  colours.
* Layout: a `::before` or `::after` whose `content` is `none` or `normal`
  generates no box, also when it is absolutely positioned or an
  inline-block. Such pseudo-elements used to paint their background, so
  a decorative `content:none; position:absolute; inset:0` gradient
  covered the text around it. Such a pseudo-element also no longer
  changes counters with `counter-increment`, `counter-reset` or
  `counter-set`.
* Layout: percentage `max-width`, `min-width`, padding and margins on a
  floated box, a column flex item or a grid item that is not stretched
  (images, tables and absolutely positioned boxes included) now resolve
  against the containing block instead of the box's own fitted width.
  A chat bubble with `max-width: 70%` in a column flex container used to
  be squeezed to 70% of its own text width and wrapped mid-word; it now
  keeps the width of its text. A floated image with `padding: 0 5%` in a
  600px container is now 160px wide, not 126px. A grid item that is
  fitted by `justify-self` or `justify-items` other than stretch now
  includes its padding and border in the fitted width. A float with
  `max-width: 50%` inside a zero-width parent is 0px wide. Images with
  `box-sizing: border-box`, padding and `max-width: 100%` no longer
  overflow their container by the padding.
* Layout: an absolutely positioned box inside a scrolling element
  (`overflow: auto` or `scroll`) now counts toward how far that element
  can scroll when the element or a box between it and the positioned box
  is the containing block, including the box's own descendants and boxes
  inside inline-blocks. Before, `scrollWidth` reported the overflow but
  `scrollLeft` stayed at 0 and no scrollbar appeared, so a 410px-wide
  positioned bar in a 200px scroller could not be scrolled; it now
  scrolls up to 210px like Chrome, rounded to whole pixels. Transformed
  boxes and everything inside them, fixed boxes, zero-size boxes,
  `content-visibility` subtrees and subtrees clipped by an inner
  `overflow` are not counted, so a centered `translate(-50%, -50%)`
  modal adds no scrollbar. In right-to-left and reversed (`row-reverse`,
  `column-reverse`, `wrap-reverse`) scrollers the flipped axis gets no
  range and boxes lying past its start edge are ignored on the other
  axis; the page's own `html`/`body` scroller is untouched.
* Paint: elements with a negative `z-index` paint and receive clicks
  below the in-flow content of their stacking context (CSS 2.1
  Appendix E step 3), not inside their nearest positioned parent. A
  `z-index: -1` background inside a `position: relative` wrapper with
  no `z-index` used to sit on top of the text after the wrapper and
  swallow its clicks, which is how chatgpt.com backgrounds covered
  text. Positioned elements and flex or grid items qualify. A layer
  inside an overflow clip stays in the clip, the layers of the root
  context paint above the background propagated from `html` or `body`,
  and clicks on `body` outside its children still reach `body`.
  Layers with the same `z-index` keep document order, with `::before`
  ahead of the element's children and `::after` behind them. Not
  lifted yet: positioned inline elements and inline-blocks with a
  negative `z-index`, which still paint with the line that holds them.
* Paint: paint and hit testing share one stacking-context test: the
  root, `fixed` and `sticky`, positioned or flex/grid items with a
  `z-index`, opacity below 1, transforms, `perspective`,
  `preserve-3d`, `filter`, `backdrop-filter`, `clip-path`, masks,
  `mix-blend-mode`, `isolation: isolate`, `will-change` of those,
  `contain` with layout or paint, and `content-visibility` other than
  `visible`. Such an element keeps its positioned descendants inside
  it and, like a positioned element, paints and takes clicks above
  the in-flow content that follows it. A dropdown inside a wrapper
  with `opacity`, `transform` or `will-change` was drawn under the
  next block and clicks on it went to that block. Inline-blocks and
  images that form a stacking context still paint and take clicks in
  their line, as before.
* Input: hit testing skips the contents of `content-visibility:
  hidden` elements and elements hidden by `clip: rect(0 0 0 0)`, as
  painting does, and boxes outside the point are dropped before they
  are queued as layers. `elementFromPoint` on a list of 4000
  `position: relative` rows took 20 ms and now takes 0.3 ms.
* CSS: `isolation`, `will-change`, `contain` and `backdrop-filter` are
  parsed from style sheets (they were only read from inline styles by
  `getComputedStyle`). Invalid values are dropped, so a later invalid
  declaration no longer overrides a valid one, and `CSS.supports`
  answers for them; `backdrop-filter` is checked as a filter list.
  `will-change` keeps the case of the names it lists. Integer
  properties such as `z-index` clamp to the 32-bit range, so
  `z-index: 99999999999` stays on top (on x86-64 it turned negative).
* JS: microtasks, `requestAnimationFrame` callbacks, ResizeObserver and
  IntersectionObserver callbacks and the rendering tick no longer run in
  the middle of another script. The microtask checkpoint after a script
  inserted by other script (`appendChild()` of an inline script,
  `document.write()`) is left to the outer task, as the HTML standard
  says. While a script waits for a stylesheet that `getComputedStyle()`,
  `offsetWidth` or `getAnimations()` needs, or for a synchronous
  `XMLHttpRequest`, the rendering tick, animation frames, animation
  events and observer deliveries wait until it returns. Observer
  callbacks forced by a layout read run after the script, resize
  observations before intersection ones, each followed by a microtask
  checkpoint. ChatGPT spun in its render loop at startup until its
  scripts were halted, because its own queued flush ran inside the
  flush that was waiting for a stylesheet.
* SVG `foreignObject`: scripts can measure the HTML inside it.
  `getBoundingClientRect()` returned an empty rectangle and `offsetWidth`
  0 for every element in a foreignObject, so diagram labels that size
  themselves by measuring their `<div>` (Mermaid, draw.io, D3 charts)
  collapsed. The rectangle now follows the foreignObject's position, the
  `viewBox` scale and its transforms, and `elementFromPoint` reaches that
  HTML before the page is first painted.
* Security: a regular expression with a named backreference to more than
  255 groups of the same name (`(?<a>…)|(?<a>…)|…\k<a>`) is a syntax
  error again. Since 1.0.31 raised the capture limit, 256 such groups
  compiled with the group count cut to one byte, so the matcher ran the
  group indices as instructions: the expression matched wrongly and could
  read past the engine's opcode table or hang.
* Security: page script no longer runs while a restyle waits for a
  stylesheet. 1.0.31 held timers and other page tasks during blocking
  fetches, but `fetch()` and `XMLHttpRequest` completions still ran there,
  and restyling (from `getComputedStyle()` after adding a `<link>`) kept
  using the page's own URL string. A completion handler that called
  `history.replaceState()` freed that string while the restyle still read
  it. Restyle now works on its own copy, and fetch and XHR results wait
  for the stylesheet like the other page tasks.
* Security: a WebGL 2 page can no longer crash the renderer or read its
  memory through `texImage3D`/`texSubImage3D` from an image, canvas or
  video. Those uploads reset the row length and skip settings before
  handing GL the decoded pixels but kept `UNPACK_SKIP_IMAGES` and
  `UNPACK_IMAGE_HEIGHT`, so GL read past the pixels into the texture.
* Security: `WEBGL_multi_draw` rejects list offsets past the end of the
  page's array. The bounds check multiplied the offset before comparing,
  so an offset near 2^62 wrapped around and the draw read its first and
  count values from memory before the array.
* Web Audio: a sound started with `start()` or `start(0)` plays from its
  beginning. The start time was kept as given, so once the context had run
  longer than a clip, the real-time output treated the clip as already
  finished and stayed silent (most game sound effects, Howler.js), looped
  music began part-way through, and even `start(ctx.currentTime)` lost the
  first tenth of a second. A start or stop time in the past now means the
  next sample the context renders, and audio nodes carry their `context`.
* When a tab's renderer cannot start, the status bar keeps saying "Failed
  to load page". The message was replaced by "Done" at once, so the tab
  showed a blank page with no hint of what went wrong (#186). The reason is
  also printed to the terminal: the framebuffer could not be created, the
  renderer could not be executed, or it did not start.
* macOS: the app carries its own fontconfig configuration. The bundled
  fontconfig looked for Homebrew's `/opt/homebrew/etc/fonts`, so on a Mac
  without Homebrew it ran on a built-in fallback and, unable to save a
  cache under the renderer sandbox, every tab rescanned all system fonts.
  It now reads the system font folders and caches them in
  `~/.cache/nordstjernen/fontconfig`. CI now also loads pages through the
  packaged renderer process with Homebrew moved out of the way, the
  setup issue #186 was reported from.
* Build: `-Dquickjs=quickjs` compiles again. The WebGL `multi_draw` fix
  called a QuickJS function the original engine does not export; the
  adapter now provides it.
* Code cleanup: removed engine functions, macros and struct fields that
  nothing used (found by relinking every executable with
  `--print-gc-sections` and checking the Android, iOS, Java and macOS
  hosts), including fields that were written but never read, such as the
  pre-parsed `@keyframes` values and a shadow copy of WebGL vertex
  attribute state. Merged duplicated code: the inline-text setup, font
  attributes, text alignment and form-control sizing that layout and
  painting each carried a copy of; the OffscreenCanvas 2D method table;
  the Wuffs image decoder setup; the `lab()`/`oklab()` colour parsers;
  the inline `style` attribute scanners; the file:// and ftp:// folder
  listings; the hardened SQLite open used by history, the HTTP cache and
  IndexedDB (now `src/db.c`); and the helper and executable path
  lookups. Rendering is unchanged.

1.0.31:
======
* Android: the app no longer crashes when a page is opened while another
  is still loading or animating, as when going to google.com from the
  address bar. Each page's renderer runs as a thread in the app, and two
  of them could run scripts, layout and text shaping at the same time;
  the engine now serves one renderer at a time.
* Input: pages receive `wheel` events (and the legacy `mousewheel` when
  only that is listened for) from the mouse wheel and touchpad, one per
  notch with `deltaY` 100, at the pointer. Over an element with a
  non-passive wheel listener the browser waits for the page before
  scrolling, so `preventDefault()` keeps the page still; maps zoom and
  custom scrollers work. Elsewhere scrolling starts at once as before.
* Input: `pointerup`, `mouseup` and `click` carry the position where the
  button was released, not where it was pressed, and moves while a
  button is held report `buttons = 1`. Dragging a map pans it with the
  pointer instead of flinging it back.
* DOM: XPath 1.0 is implemented: `document.evaluate`,
  `document.createExpression`, `createNSResolver`, `XPathResult`,
  `XPathExpression` and `XPathEvaluator`, with all axes, the core
  function library and every result type. `XPathResult` was undefined
  before, so scripts that locate nodes by XPath threw.
* Canvas: `ctx.font` is parsed in CSS shorthand order. A numeric weight
  such as `'500 14px Roboto'` was taken as the font size (text drew at
  500px), and `bold`/`italic` were read by Pango as part of the family
  name. Map labels rendered through a 2D canvas now appear.
* Layout: percentages on an absolutely positioned, shrink-to-fit box
  (`max-width: calc(100% - 740px)`, padding, margins) resolve against
  its containing block instead of its own content width, and a box with
  only `left` or `right` set fits into the space beside that inset.
* Layout: an inline-block inside an inline run contributes its
  min-content width to the run's min-content width. Flex items holding
  inline-block buttons with multi-word labels no longer refuse to shrink
  and overlap their neighbours.
* Performance: runs of small `<style>` elements are merged into sheets
  of roughly 32-128 KB split at content-defined boundaries, instead of
  one sheet per run. A page that adds or edits one CSS-in-JS style
  element now re-parses only the group it belongs to, not every
  neighbouring style (368 KB of CSS per change on one page).
* Build: the clang builds on Linux, macOS and Windows compile again.
  The merged-stylesheet-run flush cast a `GArray`'s byte buffer straight
  to its element type, which clang's `-Wcast-align` rejects under
  `--werror`; it now takes the first element through `g_array_index`.
* Performance: the renderer remembers the page's scrollable size until
  the next relayout or viewport change. Every tick it reports to the
  browser window walked the whole box tree to find the page bottom,
  which was about a tenth of renderer time on a large, busy page.
* Performance: computing values of custom properties registered with
  `@property` no longer measures the element's and the root's fonts
  for `ex`, `ch`, `cap` and `ic` units unless a value might use one.
  Those eight font-metric lookups ran for every element that sets a
  registered property, and were half of that work on a page that
  registers many properties.
* Performance: collecting a page's stylesheets for a relayout no longer
  re-reads every small `<style>` element. Each element's final CSS text
  and its traits (whether it can join the merged run of neighbouring
  styles, whether it has viewport-dependent `@media` rules) are
  remembered against a fingerprint of its text, and the merged run is
  looked up by a digest of its parts, so its text is only assembled when
  it changed. A page with ~760 CSS-in-JS `<style>` elements (1.5 MB)
  that forces hundreds of layouts by reading element geometry no longer
  copies and hashes all of it several times per layout.
* DOM: setting an inline style property to the value it already has
  (`el.style.display = 'none'` when it is already `none`), or removing
  a property the element does not have, no longer rewrites the `style`
  attribute. Each rewrite queued a mutation record, so a page whose
  MutationObserver re-applies a style on every `style` change fed
  itself forever; the page's JavaScript never went idle and was halted
  by the runaway-script monitor a minute later, leaving its content
  (such as a grid of live rooms) unrendered.
* Layout: `position: fixed` and absolutely positioned elements inside
  an iframe are placed against the iframe's own viewport. The lookup
  for their containing block walked out of the frame's document into
  the host page, so an ad frame whose `<body>` is `position: fixed;
  left: 0; width: 100%` was laid out across the whole window, and the
  video inside it was drawn at the page's left edge instead of in its
  slot. Fixed boxes inside a frame also no longer follow the top-level
  scroll.
* Media: pages with more than four playing videos (a main video
  next to several video ads) no longer leave the main video black.
  The video helper held four players and silently dropped the oldest
  paused one, which was often the main video before its pre-roll
  finished. It now holds eight, and an evicted video is reopened at
  its position when it is played again. Videos are also no longer
  stopped as "not painted" while the page sits still, a regression
  from noting video positions only after a relayout or scroll, and
  looping `<video loop>` clips played by the helper restart from the
  beginning instead of freezing on their last frame.
* Media: in-process playback of a fragmented-MP4 Media Source stream
  (HLS players such as hls.js transmux into one) no longer stalls
  once the decoder catches up with the bytes it was opened over. The
  MP4 demuxer treats its first end of data as the end of the file, so
  the player fired `waiting` every second and repeated frames while
  minutes of video sat buffered. It is now reopened over the grown
  buffer and resumes after the last packet it decoded.
* Performance: the renderer no longer walks the whole box tree on every
  animation tick to find `<video>` boxes; it does so after a relayout
  or when the scroll position changes. Text-measurement cache keys are
  built from the Pango attributes' values directly, instead of
  printing the attribute list to a string for every measured run.
* Media: video no longer turns into a blank white rectangle when the
  browser window switches to tiled page rendering. In that mode the
  window drew only videos whose position the page reported in page
  coordinates, so one positioned relative to the viewport showed the
  page background through its hole. The video helper also makes every
  frame fully opaque, as the window now composites it.
* Performance: video frames from the helper process are handed to GTK
  as premultiplied BGRA, the layout they already have, instead of
  BGRX. GTK converted every BGRX frame on its worker threads before
  uploading it, which cost the browser window about a core and a
  half while a 720p video played next to a few video ads; the window
  now uses about 40% less CPU.
* Service workers: the `fetch` event a worker receives carries its
  `request`, `clientId`, `resultingClientId`, `preloadResponse` and
  `handled` as the event's own members, built as a `FetchEvent`.
  Workbox's router read `event.request.url` and threw for every
  request the page made.
* CSS: a `@keyframes` rule's `cssText` lists its keyframes as rules
  (`0% { … } to { … }`). It used to read like a declaration block with
  a stray `;` after the last keyframe. A page that copies stylesheet
  text through the CSSOM fed that back to the parser, which then lost
  the rule after every `@keyframes`. The parser now also recovers from
  a stray `;` among keyframes as the syntax specification says: the
  next keyframe rule is dropped and the block still closes there.
* Media: `buffered` on a `<video>` or `<audio>` playing a Media Source
  stream starts where its media does (the later of the audio and video
  starts, after any `remove()`), not at 0. Players read the range to
  decide what to fetch after a seek and when to evict old segments.
* Media: a Media Source stream whose audio is muxed into the video
  SourceBuffer keeps its sound past the first few seconds. The audio
  helper's copy was written once from the bytes present when playback
  began and never grew, so the sound ended after a segment and the
  picture, which follows the audio clock, froze with it. The copy now
  grows with the stream, as a separate audio SourceBuffer's already
  did.
* Media: the browser window composites every video the helper process
  decodes, not just the most recently opened one. Each tab had a
  single video slot, so a muted video ad that started after the main
  player took the slot and the player (and every other video) showed
  the blank page background. A finished or stalled video that was not
  in the slot also never told the page it had ended.
* Media: setting a `<video>` or `<audio>` element's `src` runs the
  media element load algorithm, as `load()` already did. The element
  pauses, rewinds to 0 and fires `abort`, `emptied` and `loadstart`.
  A player that reuses one element for a pre-roll ad and then the
  programme used to start the programme at the ad's end time, already
  "playing", so its `play()` raised no `play`/`playing` events. The
  player stayed in its buffering state and gave up after half a
  minute.
* DOM: reading `contentDocument` on a `<div>` threw "Illegal
  invocation", which broke jQuery's `.contents()` on every div. The
  polyfill copied the frame-only native getter onto
  `HTMLDivElement.prototype`; it now leaves the native accessor alone.
* `navigator.webkitTemporaryStorage` and `webkitPersistentStorage`
  (`queryUsageAndQuota`, `requestQuota`) exist, as in the Chrome the
  user agent names, and report what `navigator.storage.estimate()`
  does.
* Security: fixes from Northstar's audit and a use-after-free that
  AddressSanitizer found there on github.com, ported here.
  - Page script no longer runs in the middle of layout. Layout waits for
    stylesheets by running the main context, and the lifecycle tick
    (deferred and module scripts), the async-script timer,
    `AbortSignal.timeout()`, `FileReader` and the IntersectionObserver
    tick could fire there. A `history.replaceState()` from such a script
    freed the page URL the stylesheet walk was still passing to its
    requests. Those tasks now wait for the fetch to finish, and layout
    works on its own copy of the URL.
  - WebAssembly: an export returning an `externref` that no table or
    global held had its host box freed by the periodic reclaim before the
    result was converted, so every 64th such call read freed memory. The
    results are converted first.
  - Appending a node to a descendant more than 512 levels below it
    slipped past the cycle check and hung the next tree walk; the check
    now walks every ancestor.
  - A `conic-gradient()` with an enormous `from` angle looped forever
    while painting; the angle is normalised with `floor()`.
  - `Intl.DateTimeFormat` formats an infinite time as `Invalid Date`
    instead of converting it to `time_t`.
* WebAssembly: a JavaScript exception thrown into a wasm call that
  JavaScript made from inside another wasm call now reaches that
  JavaScript caller. It used to surface only at the outermost call, so
  the `try`/`catch` around the inner call never ran. Emscripten's
  `setjmp`/`longjmp` and C++ exceptions rely on catching it there.
* `new ImageData(data, width)` throws `IndexSizeError`, as the HTML
  standard requires, when the pixel count is not a multiple of the
  width (it threw `InvalidStateError`), and rejects empty data.
* The parsed-stylesheet caches evict only sheets no cascade has used
  for a long while, so a page with hundreds of stylesheets keeps them
  all parsed while sheets from pages navigated away from are freed.
* Pages with many stylesheets no longer re-parse all of them on every
  relayout. The parsed-stylesheet caches were emptied whenever they held
  more than 256 sheets; Discord links about 600, so each style change
  re-parsed every one and a relayout cost 100-200 ms (growing as more
  loaded) instead of about 16 ms, keeping the renderer at full CPU.
* `transform-style: preserve-3d` is treated as `flat` on elements whose
  opacity, overflow, filter, clip-path, mask or blend mode force
  flattening, as CSS Transforms specifies. Such elements used to go
  through the 3D path, which ignored their opacity and transform;
  Discord's user panel drew the hidden username on top of "Online".
* Content of a scrolled element is no longer culled from painting as if
  it were still at its unscrolled position. Anything more than a screen
  below the top of a scroll container's content disappeared once
  scrolled into view, while it could still be clicked.
* A scroll container that gets its height by being stretched (an
  absolutely positioned box with `top`/`bottom` set, or a row flex item
  stretched to its line) can scroll through all of its content. Its
  scroll range was computed before the stretch and stayed 0, so setting
  `scrollTop` did nothing; Discord's message list stayed on its loading
  placeholders instead of showing the newest messages.
* Clicks, hovers and `elementFromPoint` reach the HTML inside an SVG
  `<foreignObject>`, mapped through the SVG's viewBox and transforms.
  Discord's server icons, whose click handlers sit inside a
  `foreignObject`, now switch servers.
* A row flex item no longer keeps a stretched height from an earlier
  layout pass. When the container's height only became definite in a
  later pass, an item with `height: 100%` kept the content height it was
  stretched to before, and its own `height: 100%` children grew to it;
  Discord's chat column ran 800 px past the window, hiding the messages
  and the message box.
* Changing an element that is not in the document (setting its `style`
  or other attributes, appending children to it, editing its text) no
  longer marks the page for a full restyle. React-style code that builds
  detached nodes and then reads `getComputedStyle` paid a whole-document
  cascade (about 300 ms on Discord) for every such read.
* An absolutely positioned element sized by `top` and `bottom` (or
  `inset: 0`) with an auto height now gives its children a definite
  height when it is a flex container, so `flex: 1` columns and
  `height: 100%` children inside it fill it instead of growing to their
  content.
* Inline SVG `<foreignObject>` renders its HTML content: the subtree is
  laid out at the element's width and painted inside the SVG's
  transforms, clip and mask. Masks also resolve ids defined in another
  `<svg>` of the document and honour `maskContentUnits="objectBoundingBox"`.
  Discord's avatars and server icons, which are images inside masked
  `foreignObject`s, now show up with their round shape and status cut-out.
* Typed arrays and other ECMAScript built-ins no longer get an own
  `Symbol.toStringTag` data property. The interface-tagging pass meant for
  DOM interfaces also tagged `Uint8Array.prototype` and its siblings,
  hiding the `%TypedArray%.prototype` getter that libraries such as
  `which-typed-array` read; Discord's login page threw "a function is
  required" and never rendered.
* Regular expressions may have up to 65535 capture groups instead of 255.
  Discord's login bundle contains a pattern with more than 255 groups and
  failed to load with `SyntaxError: too many captures`.
* WebGL supports `WEBGL_multi_draw`: `multiDrawArraysWEBGL`,
  `multiDrawElementsWEBGL` and their instanced variants issue one draw
  per list entry with `gl_DrawID` set, after checking every range
  against the bound buffers. three.js's `BatchedMesh` (the mesh-batch
  and batch-LOD examples) needs it and drew nothing without it. The set
  of attributes a program reads is now cached per program instead of
  queried from the driver on every draw.
* WebGL 2's sized texture uploads accept every image source:
  `texImage2D`/`texSubImage2D` with explicit width and height, and
  `texImage3D`/`texSubImage3D`, now take an `<img>`, canvas, video,
  `ImageBitmap` or `ImageData` (and a byte offset into a bound
  `PIXEL_UNPACK_BUFFER`) as well as a typed array. They used to upload
  nothing for those, so three.js's WebGL fallback backend for
  `WebGPURenderer` drew every texture black.
* A playing `<video>` can be drawn into a 2D canvas and uploaded as a
  WebGL or WebGPU texture: `drawImage`, `texImage2D`/`texSubImage2D` and
  `copyExternalImageToTexture` take its current frame instead of only
  its poster, including when the video is `display:none` (the usual way
  three.js feeds a `VideoTexture`). The three.js video panoramas and
  video-material examples now show the video.
* `<video>`/`<audio>` pick the first `<source>` whose `type` the browser
  can play, as the HTML resource-selection algorithm says, instead of
  the first `<source>` of any kind; a page listing an Ogg Theora file
  before an MP4 used to get the Ogg and play nothing.
* Ogg Theora video (`.ogv`) plays inline wherever FFmpeg's Theora
  decoder is present, and the bundled LGPL FFmpeg build enables it.
* `videoWidth`/`videoHeight` are set before `loadedmetadata` fires,
  `loadeddata` fires, and `requestVideoFrameCallback` waits for the
  first frame instead of firing at once on a 0×0 video (three.js sized
  its GPU texture 1×1 from that and then failed every upload).
* A `crossorigin` video served with `Access-Control-Allow-Origin` no
  longer taints the canvas it is drawn into.
* The address bar shows the URL being loaded as soon as the load
  starts. It stayed empty (or kept the previous page's address) until
  the renderer finished the first layout, which on script-heavy pages
  such as the three.js WebGPU examples took many seconds.
* JPEGs with 16-bit quantization tables decode. The vendored Wuffs
  decoder refused them as "unsupported precision", although the samples
  are 8-bit and only the table entries are wide; Photoshop writes such
  files, and the three.js MilkyWay skybox is one, so pages using it
  rejected their textures and drew nothing behind the scene.
* `<input type=range>` is drawn as a slider (a track filled up to the
  value and a round thumb, in `accent-color`) instead of a boxed row of
  dashes with the number printed after it, and clicking or dragging it
  sets the value and fires `input` and then `change`. The settings
  panels of the three.js examples were showing "50" beside every
  slider and could not be adjusted. `<input type=color>` shows a colour
  swatch for its current value; it used to print the hex text of the
  `value` attribute, so a colour set from script read `#000000`.
* The Windows, Linux (clang) and Java builds compile again, and the
  macOS, Windows, Linux and AppImage packages and the Java native jar
  are produced again. The Windows link lost the no-op
  `ns_gl_prepare_for_sandbox` because MSYS2 ships `epoxy/egl.h`, clang
  rejected a seccomp socket rule with an incomplete argument comparison,
  and the release-build check in the pack scripts read meson's empty
  sanitizer list `[]` as a sanitizer and refused every release tree.
  The musl build retries its Alpine package install, so one CDN edge
  failing the TLS handshake for the package index no longer fails it.
* Builds with the nghttp2 HTTP backend (`-Dhttp_backend=nghttp2`) follow
  the cookie settings and learn HSTS. That backend sent and stored
  cookies on every request, so cross-site requests carried the user's
  session cookies and third parties could set cookies whatever the
  cookie policy said, and it ignored `Strict-Transport-Security`, so
  http:// links to HSTS sites were never upgraded. It now attaches and
  stores cookies only when the policy allows them for the request, and
  records HSTS from verified HTTPS responses in the same store the curl
  backend uses.
* `EventSource` follows CORS. A page could open an event stream on any
  other origin, including services on localhost or the local network,
  and read every event; a cross-origin stream now opens only when the
  response's `Access-Control-Allow-Origin` is `*` or the page's origin.
* The JavaScript bytecode cache can no longer load a half-written file.
  Every process writing the same script used one temporary file name, so
  two tabs compiling the same library at once could publish a file
  spliced from both, and the bytecode loader does not validate what it
  runs. Each write now uses its own temporary file and the entry carries
  a SHA-256 of its bytecode, checked before loading; old entries are
  ignored.
* WebGL, WebGPU and Web Audio no longer touch memory a page has freed.
  `readPixels`, `compressedTexImage*`/`compressedTexSubImage*`,
  `setBindGroup` and realtime `AudioBufferSourceNode` rendering took a
  pointer into a page's ArrayBuffer and then converted a later argument
  (or read a property) whose `valueOf` or getter could transfer or
  resize that buffer, leaving the pointer dangling for a GPU write or
  read. Arguments are now converted before the pointer is taken. A
  numeric data argument to `compressedTexImage*` was handed to OpenGL as
  an unpack-buffer offset even with no unpack buffer bound, where the
  driver reads it as a raw memory address; that now raises
  `INVALID_OPERATION`.
* WebGPU no longer reads past the end of a page's typed array. A
  length-tracking view (`new Uint8Array(rab)` over a resizable
  `ArrayBuffer`) kept reporting its original byte length after the buffer
  was shrunk with `resize()`, so `queue.writeBuffer` and
  `queue.writeTexture` copied the old length out of the now-smaller
  allocation and the page could read the adjacent heap back out of a GPU
  buffer. The engine now reports such a view's live length, and the two
  WebGPU uploads clamp the copy to the backing buffer's current size.
* A page can no longer abort the WebGPU renderer through
  `queue.submit()`. Resolving the command-buffer list ran page getters
  that could resubmit or free a command buffer while the outer call was
  still reading it, and a command buffer listed twice was handed to
  wgpu-native twice; both reach a wgpu-native path that aborts the
  process on the resulting validation error. The whole list is now read
  before any command-buffer handle is used, and an invalid,
  already-submitted or repeated command buffer raises a WebGPU validation
  error instead of reaching that path.
* `GPUBuffer.getMappedRange()` can no longer abort the WebGPU renderer.
  Calling it on a buffer that is not mapped, with an offset or size that
  is not correctly aligned (offset a multiple of 8, size a multiple of
  4), or with a range outside the region the buffer was mapped with
  handed those arguments straight to a wgpu-native call that aborts the
  process on the resulting validation error. The arguments are now
  checked against the buffer's live mapped range and bad input throws an
  `OperationError` in JavaScript instead.
* The Linux renderer sandbox no longer lets a compromised renderer talk
  to local services. Landlock does not cover `connect()` on UNIX
  sockets, and the seccomp filter allowed `socket()` of any family, so
  code running in a renderer could reach the session D-Bus and ask it to
  start programs outside the sandbox. The renderer may now only create
  internet and netlink sockets (DNS falls back from local resolver
  sockets to `/etc/resolv.conf` as libc does when they are missing), and
  `clone` can no longer create namespaces.
* A web page could read local files. The XML parser kept the engine's
  private `data-nd-*` attributes, so a document from `DOMParser`,
  `responseXML` or an XHTML/SVG page could forge the path behind an
  `<input type=file>` and read anything the renderer can open,
  including the cookie jars. The XML parser now drops those attributes,
  as the HTML parser already did.
* Frames fetch with their own origin. A frame's `fetch()` called the
  embedding page's `window.fetch` with the frame's window as `this`, so
  an embedder that replaced `fetch` received a cross-origin frame's
  window and every request it made, and the request was checked against
  the top page's origin instead of the frame's. Each frame now has its
  own native `fetch`.
* Cached pages keep their security headers. A response served from the
  HTTP cache (fresh, or revalidated with a 304) lost its
  `Content-Security-Policy`, `X-Frame-Options`, `X-Content-Type-Options`,
  `Content-Disposition`, `Content-Language` and `Refresh`, so a page's
  second load ran without its CSP. They are now stored with the cache
  entry; the cache is rebuilt once on upgrade.
* Smaller hardening: cookies from an IP-address host can no longer set a
  `Domain` that is a suffix of the address; newlines in the home page or
  search engine setting can no longer add lines to the config file;
  `NS_HTTP3_INSECURE`, which turned off certificate checks for HTTP/3,
  is gone; `XMLHttpRequest.send()` re-checks its method and headers.
* Web pages can no longer change settings or wipe browsing data. A page
  that navigated to `about:settings-save` (a link, `location`, a form
  POST, a `Refresh`) reached it with no referrer, which the about-page
  handler took for the browser's own UI, so any site could set the home
  page and search engine, turn off HTTPS-First, or clear history and
  cookies through `about:settings-clear`. Navigations from web content to
  `about:settings*`, `about:config`, `about:history` and `view-source:`
  are now refused unless they start from a browser page, and the save
  and clear endpoints only act on a POST. The safe-browsing "continue
  anyway" link likewise only works from the warning page for that host.
* The Windows diagnostic log no longer records browsing. The log file
  that is on by default on Windows also received every document address,
  every connection's origin and every `console.log` line, in private
  windows too, and grew without limit. By default it now keeps only
  warnings and errors and starts over past 4 MiB; `NS_LOG_FILE=<path>`
  still writes the full event log.
* WebGPU is on by default, like WebGL. Pages got `null` from
  `navigator.gpu.requestAdapter()` unless WebGPU was switched on in
  Settings or the browser was started with `--enable-webgpu`, so three.js
  fell back to its WebGL2 backend ("WebGPU is not available, running
  under WebGL2 backend"). The Settings switch still turns it off. The
  setting is now saved as `webgpu`; the old `webgpu_enabled` line that
  earlier releases wrote out with every save is ignored, so existing
  installs get the new default too.
* Google Maps draws its map on NVIDIA graphics. WebGL 1 shaders have
  no `#version` line, and on desktop OpenGL they went to the driver
  as-is; Intel's driver read them as GLSL ES anyway, but NVIDIA's read
  them as desktop GLSL 1.10, where `precision highp float;` and
  `invariant gl_Position;` are errors. Every map program failed to link
  and the map stayed an empty beige page, while laptops whose browser
  ran on the integrated GPU were fine. Shaders without `#version` are
  now marked `#version 100` (GLSL ES 1.00) on every desktop OpenGL
  driver, as on macOS before.
* Web Audio plays sound. `AudioContext` was a stand-in: `resume()` did
  nothing, `currentTime` stayed at 0 and no sample reached the speakers,
  so games and players built on it, Qwasm's Quake among them, were
  silent. A running context now renders its graph in 256-frame blocks
  about 120 ms ahead of its clock and streams the result as PCM to the
  `nordstjernen-audio` helper, which resamples it into its mixer.
  `ScriptProcessorNode` calls `onaudioprocess` once per buffer (the path
  Emscripten's SDL2 audio uses), `AudioBufferSourceNode`s and oscillators
  start and stop at their scheduled times, and stereo buffers keep both
  channels. As in Chrome, a context starts suspended until the page has
  had a user gesture; `suspend()` and `close()` work. Offline rendering
  is unchanged.
* A YouTube video no longer skips its first seconds. The window took
  frames from the video helper only while drawing the video, and while
  the page was still loading it drew no page layers and so no video.
  The helper's eight-frame queue filled, its clock kept running, and
  when the page appeared about two seconds of video were dropped at
  once. The window now takes the current frame on every display tick,
  whether or not it draws.
* YouTube's player controls work while a video plays. When the video
  helper was playing, the window ignored the page changes the renderer
  reported and repainted the page only every 300 frames (2.5 to 5
  seconds), so hovering the video never showed the control bar, and the
  progress bar, the time and captions stood still. Page changes now
  repaint during playback, at most 30 times a second; the video itself
  still advances at full rate in the compositor.
* Opacity and colour animations no longer make scripts relayout the
  page. Each animation tick marked the computed styles stale, and the
  next geometry read (`clientWidth`, `getBoundingClientRect()`, ...)
  restyled and laid out the whole page. YouTube reads `clientWidth`
  twice in every animation frame while its ambient-mode canvases fade,
  so the renderer spent 40% of its time in full relayouts during
  playback. These animations are painted from the animation engine, so
  they now only mark computed styles stale for `getComputedStyle()`.
* An animation tick counts as a page change only when an animated value
  moves. Every running transition or animation reported a change on
  every tick, so the page was repainted 60 times a second even when the
  value stood still, as with `steps()` easing or the hold before a
  delayed start. YouTube's ambient-mode cross-fade runs with
  `steps(75)` over five seconds and now repaints 15 times a second
  instead of 60.
* The video helper decodes on all CPU cores. libavcodec decodes on one
  thread unless asked otherwise, which is not enough for 1440p or 4K
  VP9 and AV1 at 60 frames a second.
* YouTube videos no longer jump back and stutter about 20 seconds in.
  The video helper decodes the MSE stream from a file that grows as the
  page appends segments, but the MP4 and WebM demuxers stop at the size
  they saw when the file was opened. The helper then reopened the file,
  sought to a keyframe a few seconds back and decoded those frames
  again, so up to 230 frames were dropped and the picture went back in
  time. Now only the demuxer is reopened: the decoder keeps its state
  and continues with the packet after the last one it received.
* Videos decoded by the video helper are scaled on the GPU. The window
  drew every frame through cairo, which scaled it on the CPU and then
  uploaded the result, about 20 ms per 1080p frame, so a 60 fps YouTube
  video showed 40 to 55 frames a second and the window process used
  64% CPU. Each frame is now a texture that GTK scales while it
  composites: all 60 frames reach the screen and the window process
  uses 25%.
* Canvases drawn from timers update on screen by themselves. The
  renderer only reported a new frame after `requestAnimationFrame`
  callbacks, animations, images or layout changes, and the repaint a
  WebGL draw asks for went nowhere, so a game whose main loop runs on
  `setTimeout` (Qwasm, Emscripten builds with vsync off) showed a new
  frame only when a click forced a repaint. The same request now also
  lets media play, mute and volume changes repaint at once.
* A `MessagePort` that leads to a worker can carry other ports and
  `File`s. Such a port encoded every message as if nothing were being
  transferred, so a port in the message failed with "DataCloneError:
  value could not be cloned", and ports transferred the other way arrived
  missing. Comlink sends its callbacks exactly that way, so libarchive.js
  never opened an archive and Qwasm (qwasm.m-h.org.uk) stopped before
  downloading its game data; both LibreQuake and the original shareware
  Quake now unpack and run.
* Release packages work with immutable GitHub releases. The release
  workflow ran when a release was published and then attached the .deb
  and .zip packages, which an immutable release refuses, so the 1.0.30
  release got no Linux packages. Pushing a version tag now builds the
  packages and attaches them to a draft release, with the changelog
  section as its notes; publishing that draft is the last, manual step.

1.0.30:
======
* WebGL points take their size from `gl_PointSize`. On desktop OpenGL
  the vertex shader's point size is ignored unless `PROGRAM_POINT_SIZE`
  is enabled, and compatibility contexts also need `POINT_SPRITE` for
  `gl_PointCoord`; WebGL and OpenGL ES always behave as if both were on.
  Neither was enabled, so every particle drew as a single pixel sampled
  at one texel and most point-sprite scenes came out empty
  (`webgl_points_waves`, `webgl_custom_attributes_points`,
  `webgl_interactive_points`). Both are now enabled when a desktop GL
  context is created.
* Worker messages may be up to 256 MiB. `postMessage()` between a page
  and its workers threw `DataCloneError: message is too large` above
  16 MiB, which a decoded mesh easily exceeds: three.js's Draco decoder
  posts the vertex arrays of a large model back from its worker, so
  `webgpu_postprocessing_sss` never showed its statue.
* Type selectors with capital letters match case-sensitive elements
  wherever they sit in a selector. Selector type names are stored
  lowercased, and elements outside the HTML namespace (XML documents,
  SVG) are compared case-sensitively, so `Link href` or `Folder Link`
  never matched in a `DOMParser` XML document, nor `linearGradient stop`
  in SVG; a lone `Link` only worked through a fast path. three.js's
  `KMZLoader` finds its model with
  `querySelector('Placemark Model Link href')` and failed with
  "Couldn't find .dae file". The name as written is now kept beside the
  lowercased one and used for those comparisons.
* WebAssembly runs on WAMR's fast interpreter instead of its classic
  one, many times faster: three.js's `webgpu_loader_gltf_compressed`
  model (Meshopt geometry, five KTX2 textures transcoded by the Basis
  wasm module) loads in about one second instead of 27, and
  `webgl_loader_ifc`, whose web-ifc parse used to run into the script
  time limit, now shows its building. The fast interpreter precompiles
  each function into a register-based form at load time; the WebAssembly
  JavaScript API tests pass exactly as before.
* An antialiased WebGL canvas shows everything drawn to it when the page
  leaves the scissor test on. The canvas renders into a multisampled
  buffer that is resolved with a framebuffer blit before it is shown or
  read back, and blits honour the scissor test, so only the last scissor
  rectangle reached the screen. Pages that draw several views into one
  canvas with `setScissor()` (three.js's multiple-views and
  `webgl_loader_texture_ktx2` examples) showed a single tile. The
  resolve now runs with the scissor test off.
* WebGPU supports the `subgroups` feature. wgpu-native implements
  subgroup operations on Vulkan, Direct3D 12 and Metal but offers them
  as a native feature rather than the standard one, so `subgroups` was
  never listed, and its WGSL front end rejects the `enable subgroups;`
  directive that WGSL requires before the subgroup built-ins. The
  feature is now listed and requestable when the adapter has the native
  one, and `subgroups` is taken out of a shader's `enable` directives
  (blanked, so error positions stay put) before naga sees it.
  `subgroupAdd()` and the other built-ins run, and three.js's
  `webgpu_compute_reduce` runs every kernel without validation errors.
* A WebAssembly function has one JavaScript function object.
  `table.get(i)` and `instance.exports` built a new wrapper on every
  access, so `table.get(0) === table.get(0)` was false. Emscripten
  checks its JavaScript copy of the function table against
  `table.get()` and aborts with "JavaScript-side Wasm function table
  mirror is out of date!", which stopped web-ifc and three.js's
  `webgl_loader_ifc` at start-up. Wrappers are now cached per instance.
* WebGL 2 `readPixels()` reads into a bound `PIXEL_PACK_BUFFER` and
  honours the destination offset, and `IMPLEMENTATION_COLOR_READ_FORMAT`
  / `_TYPE` describe the bound read framebuffer. The offset form of
  `readPixels()` was dropped, and with a pack buffer bound a typed-array
  destination was passed to GL as a buffer offset; the read format was
  queried from the driver, which answers 0 for integer render targets.
  three.js's `readRenderTargetPixelsAsync()` uses all three, so GPU
  picking (`webgl_interactive_cubes_gpu`) threw on every frame. Integer
  targets now report `RGBA_INTEGER` with `INT` or `UNSIGNED_INT`, float
  targets `RGBA`/`FLOAT`, others `RGBA`/`UNSIGNED_BYTE`.
* `toDataURL()` and `toBlob()` export what a WebGL or WebGPU canvas
  shows. Both read the canvas's 2D drawing surface, which a 3D canvas
  never draws to, so screenshots of a WebGL or WebGPU scene (three.js
  "save image" buttons, thumbnail generators) came out fully
  transparent. They now take the same surface `drawImage()` uses: the
  GL framebuffer read back for WebGL, the presented texture for WebGPU.
* `canvas.toBlob()` hands its callback a real `Blob`, from a task. The
  callback ran synchronously, before `toBlob()` returned, and received a
  plain object carrying `size` and `type` but not `Blob.prototype`, so
  `instanceof Blob`, `blob.arrayBuffer()`, `URL.createObjectURL()` and
  `createImageBitmap()` rejected it — three.js's screenshot and texture
  export code paths failed.
* New WebGL renderbuffers start cleared, as the WebGL specification
  requires: depth to 1.0, color and stencil to 0. The storage came from
  the driver uninitialised, usually zero, so a render target whose depth
  buffer was never cleared rejected every fragment. three.js's
  `PMREMGenerator.fromScene()` renders the six cube faces that way, so a
  `RoomEnvironment` environment map came out black and models lit only
  by it — `webgl_animation_keyframes`, most GLTF viewers — drew as black
  silhouettes. A renderbuffer is cleared the first time it is attached
  to a complete framebuffer after its storage is (re)allocated.
* WebGL `drawBuffers([gl.BACK])` and `readBuffer(gl.BACK)` work on the
  default framebuffer. A WebGL canvas draws into an offscreen
  framebuffer object, where `GL_BACK` is not a valid draw or read
  buffer, so the call failed with `INVALID_ENUM` — three.js makes it
  whenever it switches back from a multiple-render-target pass to the
  canvas. `GL_BACK` now maps to the canvas's color attachment.
* WebAssembly runs in more than one thread at a time on Windows. The
  WAMR runtime marks its per-thread state `__declspec(thread)`, which
  MinGW GCC ignores, so the stack boundary of the first thread to run
  WebAssembly was used for every other one, and the "current execution
  environment" was shared between threads. A module called from a second
  worker failed at once with "native stack overflow" — three.js's Draco
  mesh decoder, which runs in a pool of workers, never decoded a model
  (`webgl_animation_keyframes` stayed empty). GCC builds now use
  `__thread`.
* WebGPU adapters and devices report `core-features-and-limits`.
  wgpu-native is a full core implementation on Vulkan, Direct3D 12 and
  Metal but does not list the feature, so three.js took the device for a
  compatibility-mode one and generated compatibility WGSL: depth
  textures bound as `texture_2d<f32>` and gathered without a component,
  which naga rejects. `webgpu_postprocessing_ao` and other depth-reading
  passes failed to build their pipelines. The feature is now listed on
  every non-OpenGL backend, and a `requiredFeatures` entry for it is
  accepted there.
* Large progressive JPEGs decode. Wuffs needs a work buffer of about
  nine bytes per pixel for a progressive JPEG, and the decoder refused
  any work buffer over 64 MiB, so a 4096x2048 texture such as three.js's
  `earth_day_4096.jpg` failed with "could not decode image". The cap is
  now 256 MiB, matching the largest pixel buffer the decoder accepts.
* SVG elements that never draw anything report no box to scripts.
  `getBoundingClientRect()` of an `<animate>`, `<set>`,
  `<animateTransform>` or `<animateMotion>` returned a 0x0 rectangle at
  its parent's origin and `getClientRects()` one entry, so about 520
  animation elements in IMDb's icons had boxes that Chrome does not give
  them. The same held for `<mpath>`, `<discard>`, `<view>`, unknown SVG
  elements and everything inside them, and a `<tspan>` hidden by
  `display: none` or `systemLanguage` reported the box of its whole
  `<text>`. Now only the element types SVG 2 lists as renderable, with
  rendered ancestors, get a box; the others report `0,0 0x0` and an
  empty list, as in Chrome.
* Superscripts, subscripts and inline text with `vertical-align` are
  placed as in Chrome. `<sup>` and `<sub>` were shrunk twice, to 0.75em
  by the default style and by three quarters again when drawn, and
  raised by a fixed amount chosen by tag name, so footnote markers came
  out a third too narrow and their line did not grow; `vertical-align`
  on other inline elements was ignored. The default style now gives them
  `font-size: smaller` and `vertical-align: super` or `sub`. An inline
  element (not an inline block or image) is shifted from its parent
  box's baseline by `super` (up a third of the parent's font size plus
  one pixel), `sub` (down a fifth plus one), a length, a percentage of
  its own `line-height`, `text-top` or `text-bottom`; shifts nest, and
  the line grows to hold the element unless its `line-height` is 0.
  Images and inline blocks with `super` or `sub` use the parent box's
  font size too; `top`, `middle` and `bottom` on inline elements are not
  handled yet. In 16px Arial at `line-height: 1.5`, `<sup>raised</sup>`
  is 36px wide instead of 25px, and a line holding it and a `<sub>` is
  30.5px tall instead of 26.4px, as in Chrome.
* `position: relative` with `top`, `right`, `bottom` or `left` now moves
  an inline element such as a `<span>`, `<a>` or `<sup>` with
  `display: inline`. The offset was ignored, so an icon label nudged
  with `top: -2px` or a link shifted sideways stayed where the line put
  it. The element's text, background, border, underline, the images and
  inline blocks inside it, and an absolute box that sits at its static
  position inside it are now drawn at the offset, above the rest of the
  line like other positioned boxes (below the line's text with a
  negative `z-index`). Clicks on the moved text, selection,
  `getBoundingClientRect()` and `scrollWidth`/`scrollHeight` follow the
  moved element, and nested offsets add up, while the line keeps its
  height and the text after the element stays in place, as in other
  browsers. For example `<span style="position: relative; top: -10px">`
  is drawn 10px above the line.
* A site benchmark compares Nordstjernen with Chrome on sixty of the most
  visited sites (`scripts/sitebench/`, see `docs/sitebench.md`). It
  captures each site in headless Chrome and in Nordstjernen, scores
  visual parity from screenshots, component placement and text, and
  compares first paint with Chrome's First Contentful Paint, main-thread
  CPU and peak memory, writing an HTML and Markdown report with
  side-by-side shots and filmstrips. Sites that show headless Chrome a
  bot challenge are reported but kept out of the averages.
  `nordstjernen --headless --timing` now prints per-phase timings
  (fetch, parse, style, script, layout, images, paint) and the time of
  the first painted frame.
* Restyling after a DOM change touches only what the change can affect.
  A class, id or attribute change used to restyle the changed element's
  whole subtree whenever any selector named it in an ancestor position,
  so toggling a theme class on `<body>` recomputed every style on the
  page; inserting a child under a parent that `:first-child`-style
  selectors watch did the same. Changes now follow Chrome's
  invalidation sets: only descendants matching the affected selectors'
  subjects are restyled, an element whose computed style comes out
  unchanged leaves its subtree alone, and an insertion restyles the
  parent's children rather than its subtree. `:has()` rules without an
  ancestor key no longer switch incremental restyling off for the page.
* An incremental restyle no longer crashes when an element marked for
  restyling is freed before the next style pass. The marked set kept
  the freed pointer and the pass walked its ancestors; a page that
  replaced marked elements while a blocking script was still loading
  (Yahoo Japan) crashed about one load in three. Freed nodes now leave
  every restyle set.
* A full restyle costs half as much on design-system-heavy pages. Rules
  whose subject is `:root` or an `:is()`/`:where()` of keyed selectors
  are indexed instead of being tried against every element, stylesheets
  whose keys cannot match an element are skipped, `var()`-substituted
  declarations are parsed once per pass, identical custom-property maps
  are shared instead of chained as deep as the DOM, and custom-property
  values are no longer expanded just to check for CSS-wide keywords. A
  full restyle of GitHub's front page drops from 230 to about 110 ms and
  Stack Overflow's from 108 to 56 ms.
* A `:has()` rule no longer makes every DOM change restyle the whole
  page. Stack Overflow's `html:has(.disable-document-scroll)` made each
  inserted node - including every node the parser hands back after a
  script - mark the entire document dirty, and CNN's 600 `:has()` rules
  did the same to whole page sections. Like Chrome, a mutation now
  invalidates a `:has()` anchor only when it touches an element carrying
  a class, id, tag or attribute named in that anchor's own `:has()`
  argument (arguments with sibling combinators, structural
  pseudo-classes or unkeyed compounds stay conservative), and only what
  the rule can reach is restyled: the anchor itself when it is the
  rule's subject, the descendants matching the subject's key when only
  descendant combinators follow it, and its following siblings only
  when sibling combinators do. Anchors are looked up by key instead of
  being tested one by one against every ancestor of every change.
  Removing an element between `.a` and `.b` now re-matches
  `.a:has(+ .b)`. A script that inserts nodes and reads a computed style
  200 times under such a rule went from 4.2 s to about 0.7 s; on CNN's
  front page script time drops from 14 to 9 s and first paint from
  15.6 to 10.6 s.
* Changing an element's style no longer restyles everything inside it.
  When an element's computed style changed, every descendant was
  recomputed even if only a non-inherited property such as `padding`
  changed. Now, like Chrome, children are recomputed only when an
  inherited property, `display`, a custom property, or a property a
  child explicitly `inherit`s changed, and the check repeats one level
  down, stopping wherever a child's style comes out the same. An inline
  `style` change marks only its element unless a selector tests
  `[style]` outside its subject. A script that sets `body.style` and
  reads `offsetHeight` spends 6-7 ms on styles instead of 110 ms on
  CNN's and GitHub's front pages.
* A style flush after a small DOM change costs a fraction of what it did.
  Subtrees with nothing dirty in them are no longer walked element by
  element - their previous styles are carried over in one pass - the
  table of previous styles is updated in place instead of being copied,
  the stylesheet scan skips elements that cannot be a `<style>`,
  `<link>` or frame, pages without `@font-face` skip the font-usage walk,
  and the animation check is cached per style. Together with the `:has()`
  change, 200 insert-and-`getComputedStyle()` cycles on a 3,000-element
  page drop from 4.2 s to about 0.23 s.
* `getComputedStyle()` lays the page out only when it has to. Reading a
  property whose value does not depend on layout (colour, display,
  fonts and most others) now recomputes styles alone, so a script that
  toggles a class and reads a computed colour in a loop runs about five
  times faster; width, height, margins, paddings, insets, transforms and
  grid tracks still trigger layout as in other browsers.
* Scripts inserted by other scripts are fetched in parallel and run when
  they arrive, instead of being fetched one after another and run
  inline; component stylesheets are no longer re-parsed on every
  relayout, CSSOM rule insertion is batched, CSS property names are
  looked up in a hash table, libcurl keeps the CA store between
  connections, and font-family and `lang`/`dir` lookups are memoised per
  pass. BBC's front page loads in 3.3 s instead of 25 s.
* Fonts resolve the way Chrome resolves them on Linux and Windows:
  generic `serif` and `sans-serif` map to Times New Roman and Arial (or
  their metric-compatible Liberation equivalents), so text wraps at the
  same widths as in Chrome.
* Yahoo's front page no longer goes blank. `onerror` was missing from
  the event-handler accessors on `HTMLElement.prototype`, so an
  ad-recovery script that wraps that accessor threw on every script's
  `onerror` assignment and wiped the page.
* Reddit renders. A `<slot>` inside an inline element of a shadow tree
  (`<devvit-wrapper><slot></slot></devvit-wrapper>` around the whole
  app) dropped every block-level element slotted into it, and inline
  slotted text was lost too; slots now pass their assigned content
  through, and an inline shadow host joins the line it sits in.
* `var()` substitution keeps token boundaries, so a minified value such
  as `var(--weight)var(--size)/var(--line-height)var(--font)` no longer
  fuses into one invalid token: Roblox's headings were 16px instead of
  56px. A custom property declared empty (`--x:;`) substitutes to
  nothing instead of invalidating the declaration, and a `font`
  shorthand containing `var()` keeps its weight and line height.
* Netflix's "Get Started" button and email field are styled. Rules
  inserted through `insertRule()` (CSS-in-JS libraries) lost a
  shorthand set with `var()` after earlier values of the same property,
  and `cssText` folded `border-color: var(--b)` into a resolved colour.
* Twitch's search box has its rounded corners. The CSSOM rebuilt an
  `insertRule()` sheet from each rule's declarations one property at a
  time, and a `var()` shorthand that a later longhand partly overrides
  (`border-radius: var(--r); border-top-right-radius: 0`) has no value
  of its own, so it came back as `border-radius: ;`. Rules now keep
  their serialized text. `style.length` and `style[i]` are answered
  from a cache instead of re-serializing the whole style per call, and
  a value containing `;` (`url(data:...;base64,...)`) no longer adds a
  bogus property name.
* Pages that keep their theme in one long `style` attribute and read it
  back property by property are fast again: Twitch holds about a
  thousand custom properties in a 47 KB style and read each one by
  rescanning the text. Custom-property reads on long styles go through
  a per-string index, and other reads are memoized; Twitch's headless
  CPU time drops from 22-26 s to about 17 s.
* Inset box shadows are drawn as specified: inside the padding box, with
  the offset and spread shaping the unshadowed hole, its corners
  following the shrunken radii, and blur softening the edge. They were a
  fixed 4px stroke along the border edge that ignored spread, so the
  common `inset 0 0 0 1px` focus or field ring came out 2px wide.
* Form controls look and measure like Chrome's. A text input that is a
  box of its own (`display: block`, `flex` or `inline-block`) no longer
  applies its padding twice, so text starts at the content edge, and a
  `display: flex` or `grid` input, select or textarea lays its text out
  as a field rather than as a flex item stuck to the top (Twitch's
  search placeholder). An unstyled text field draws Chrome's 1px
  rounded frame instead of a 2px inset border. Checkboxes and radio
  buttons are 13px widgets with Chrome's default margins and look - an
  accent-filled box or ring and dot - independent of the font size, and
  no longer drawn over a ballot-box glyph whose fallback font set the
  width of the space next to it; `getBoundingClientRect()` reports
  their 13x13 box.
* `getComputedStyle()` resolves colours that default to `currentcolor`
  - the border, outline, column-rule and text-decoration colours, and
  `caret-color: auto` - to the element's colour, where it returned an
  empty string or `auto`, and serializes the `border`, `border-top`
  (and the other sides) and `outline` shorthands as Chrome does
  (`2px solid rgb(10, 20, 30)`, `rgb(10, 20, 30) solid 1px`, an empty
  string for `border` when the sides differ). Shorthands such as
  `border` and `outline` read as strings instead of `undefined`.
* `<slot>` is `display: contents`, as in every browser's default style
  sheet, and lays out the nodes assigned to it in place: slotted
  elements become flex or grid items of the shadow tree's container, a
  slot's own padding no longer applies, and fallback content shows when
  nothing is assigned. Slots used to make a block of their own, so a
  web component's flex row stacked vertically and absolutely positioned
  media in Reddit's posts sized itself to the whole page, covering the
  feed with one video.
* JavaScript modules load their import graphs in parallel. Each import
  used to be fetched only when the engine reached it, one round trip
  after another; now every module source is scanned for its static
  imports as soon as it arrives and those are requested at once, and a
  page's module scripts start fetching their graphs when parsing ends.
  The scan skips comments, strings, template literals and regular
  expressions, and a prefetch follows the page's Content-Security-Policy
  and never fetches http: modules for an https: page.
  Deferred scripts that are ready run back to back instead of one per
  event-loop turn with a relayout between each. On microsoft.com, which
  has 224 module scripts, 27 of them run within the benchmark's settle
  window instead of 17, and its main-thread CPU drops from 9.9 s to
  7.4 s.
* Calling `Intl.DateTimeFormat()` and the other Intl constructors
  without `new` no longer leaves a stray TypeError behind. The
  constructor read `prototype` off its undefined receiver, failed
  silently and returned a working object, and the pending error then
  surfaced in whatever script ran next: on microsoft.com, Microsoft
  Clarity's call aborted a web-component module mid-evaluation.
  `MutationObserver`, `IntersectionObserver`, `ResizeObserver` and
  `PerformanceObserver` called without `new` now throw a TypeError as in
  Chrome, and module load failures are logged with their stack.
* Headless page loads fetch images while the page settles, as the
  browser window does: each new layout requests the images it now needs,
  and their `load` events fire as they arrive. Images used to be fetched
  only once, just before the first screenshot, so a page that swaps a
  placeholder for the real picture in an `onload` handler (BBC's lazy
  photos) often had not done so when the final shot was taken.
* Unquoted font family names may contain a generic family keyword after
  their first word, as in `font-family: BBC Reith Serif, serif`. Any
  such word made the whole declaration invalid, so BBC's headlines and
  body text fell back to the default font instead of BBC Reith Serif. A
  name is now rejected only when its first word is `serif`,
  `sans-serif`, `cursive`, `fantasy`, `monospace`, `system-ui`, `math`
  or `-webkit-body`, which is where Chrome draws the line.
* `querySelectorAll` and `querySelector` with a selector list over the
  document use the class and tag indexes when every selector ends in a
  class or a type, checking only the elements that carry them instead of
  matching the whole list against every element. Google's ad library
  queries the selector text of every CSS rule this way; on ESPN that was
  10,000 calls and 3.4 s, and the page's main-thread CPU drops from
  about 20 s to 16 s.
* Blurred shadows paint up to 16 times faster. Inset shadows now blur
  a strip of the box and stretch its uniform middle, as outer shadows
  already did, instead of blurring the full box - Reddit draws one on a
  1280x2300 element - and the blur's vertical pass runs along rows
  instead of down columns. A page of assorted inset and outer shadows
  paints in 49 ms instead of 801 ms, pixel for pixel the same, and
  Reddit's paint time drops from 1.3 s to 0.1 s.
* A web component whose host is `display: inline-block`, `inline-flex`
  or `inline-grid` sits in the line like any inline block. Elements with
  a shadow root were treated as blocks whenever their display generated
  a box of their own, so a row of such components stacked one per line,
  and MSN's shortcut icons rendered as empty circles.
* Identical CSS declaration blocks are parsed once. Web components that
  carry the same stylesheet in every shadow root - Reddit puts one
  239 KB sheet in 93 of them - had that sheet rewritten for each host
  and every declaration reparsed, a quarter of the page's CPU time.
  Parsed blocks are now kept by their text and shared between rules;
  Reddit's main-thread CPU drops from 18 s to 13.5 s, and a page with 40
  such components loads in 1.2 s of CPU instead of 4.7 s.
* Image requests advertise only the formats the build can decode. The
  `Accept` header always listed `image/avif`, so in a build without
  libavif, CDNs that negotiate formats (AliExpress served 50 of its
  images this way) sent AVIF that then failed to decode.
* `text-decoration: inherit` works, so Tailwind's preflight removes the
  underline from links (Yahoo's navigation and headlines were all
  underlined), and outlines follow `border-radius` like Chrome's (pill
  search boxes drawn with `outline` were square).
* `text-overflow: ellipsis` only clips text that cannot wrap. Wrapping
  text (`normal`, `pre-line`, `pre-wrap`) wraps as in other browsers
  instead of being cut to one line with a visible line-break glyph, and
  a `<br>` in non-wrapping ellipsized text starts a new line.
* A column flex item with `margin-top: auto` moves its content down with
  it (Google's logo sat at the top of its box), stylesheet `<link>`s
  inserted by the HTML parser fire `load`, and `document.fonts` is a
  single per-document `FontFaceSet` that dispatches loading events, which
  claude.ai waits for before showing its app.
* Pages with WebM background video (claude.com) no longer crash the
  renderer: the in-process video frame buffer is padded for swscale's
  vector writes. The sandbox lets the renderer read a CA bundle named by
  `CURL_CA_BUNDLE` or `SSL_CERT_FILE`.
* quickjs-ng is at 0.17.0 plus upstream master (`60984dc`). It fixes a
  use-after-free in `AsyncDisposableStack`, a reference-count bug in
  `Promise.withResolvers`, an out-of-bounds read when creating typed
  arrays and a use-after-free when a context runs out of memory.
  `Reflect.set` with an undefined receiver returns false instead of
  throwing, bound functions keep their target's prototype, `Date.parse`
  accepts the narrow no-break space that locale-formatted times contain,
  and `Iterator.from` gives a string's or plain iterable's iterator the
  helper methods. Integer-keyed objects no longer pile into a few hash
  buckets, and the interpreter stays fast when built with GCC 14 or later.
  IndexedDB records stored by earlier builds remain readable, although
  the engine's serialization format changed.
* WebGPU can be switched on in Settings, next to WebGL, instead of only
  by starting the browser with `--enable-webgpu`. It stays off unless
  turned on, and `about:nordstjernen` says how it was enabled.
* WebGL can upload compressed textures: the S3TC/DXT (also sRGB), RGTC,
  BPTC, ETC2/EAC and ASTC extensions are offered wherever the graphics
  driver decodes those formats, and `compressedTexImage2D()`,
  `compressedTexSubImage2D()` and their 3D forms work instead of always
  failing. Games, map viewers and three.js scenes that ship DDS or KTX2
  textures show them instead of untextured surfaces.
* A WebGPU canvas is copied back from the GPU only when the page has
  drawn into it since the last paint, through a buffer kept for the
  canvas, instead of a full new copy into a freshly allocated buffer on
  every repaint of the page. `getCurrentTexture()` returns the same
  texture until the canvas is next presented, as the specification
  requires.
* Mistakes in a page's WebGPU commands no longer abort the renderer. A
  command buffer that failed validation, for example because a shader
  did not compile, or one submitted a second time used to stop the
  process inside wgpu-native, which took three.js's ambient-occlusion
  example down; they are now reported as validation errors and skipped.
  Destroying an occlusion query set, as three.js's occlusion example
  does every frame, also aborted the renderer.
* WebGPU reports errors the way pages expect. `pushErrorScope()` and
  `popErrorScope()` capture real validation, out-of-memory and internal
  errors as `GPUValidationError`, `GPUOutOfMemoryError` and
  `GPUInternalError` objects (they always reported "no error"), errors
  outside a scope fire an `uncapturederror` event on the device (the
  device is now an `EventTarget`, with `onuncapturederror`), and only
  unhandled ones are written to the log, at most twenty per device.
  `device.destroy()` destroys the device and resolves `device.lost`, and
  popping an empty error-scope stack rejects instead of aborting the
  renderer.
* WebGPU render bundles work: `device.createRenderBundleEncoder()`, the
  `GPURenderBundleEncoder` drawing commands and `executeBundles()` on a
  render pass. three.js records the passes that build texture mipmaps as
  bundles, so every textured three.js WebGPU scene, including its
  sprite, material and model examples, stopped at the first texture with
  "not a function"; they now render. Textures also report
  `textureBindingViewDimension`.
* WebGL offers the common extensions: instanced drawing, vertex array
  objects, 32-bit indices, float and half-float textures with linear
  filtering, depth textures, min/max blending, standard derivatives and
  float render targets in WebGL 1, and float and half-float render
  targets, float blending, parallel shader compilation and context-loss
  simulation in both versions. Only the debug-renderer and anisotropic-
  filtering extensions existed, so WebGL 1 pages that need instancing or
  float textures fell back or failed, and three.js could not render to
  the HDR targets its post-processing uses.
* The Linux and macOS clang builds compile again: WebGPU limit fields,
  half-float canvas readback and dynamic bind-group offsets were read
  through misaligned pointer casts that `-Wcast-align` rejects; they
  are now copied with `memcpy`.
* Pages that upload WebGPU textures without giving `rowsPerImage`, which
  three.js does for every texture, no longer abort the renderer: the
  missing value reached wgpu-native as an invalid zero and it stopped
  the process. `writeTexture()` writes to the mip level, layer and
  position the page names instead of always the top-left of the first
  layer, origins given as `{x, y, z}` are read correctly, and command
  encoders gain `copyBufferToTexture()`, `copyTextureToBuffer()` and
  `clearBuffer()`. Render passes support `drawIndirect()` and
  `drawIndexedIndirect()`, compute passes
  `dispatchWorkgroupsIndirect()`, and `queue.onSubmittedWorkDone()`
  exists.
* WebGPU bind groups support cube-map, array and 3D texture bindings,
  multisampled and integer textures, storage textures and dynamic buffer
  offsets; every texture binding used to be declared as a plain 2D
  texture, so cube-mapped reflections and skyboxes failed to bind, and
  dynamic offsets passed to `setBindGroup()` were dropped. A buffer
  binding with an offset but no size now covers the rest of the buffer
  instead of overrunning it, and a texture or buffer can be bound
  directly.
* The WebGPU interface objects (`GPUDevice`, `GPUTexture`,
  `GPURenderPassEncoder`, `GPURenderBundleEncoder` and the rest) exist
  as globals, as in other browsers. three.js tests command encoders
  against them, so its WebGPU renderer stopped on a `ReferenceError` at
  its first frame; the instancing and custom-lighting examples now
  render. WebGPU methods live on the interfaces' prototypes, so creating
  a render pass or a buffer no longer builds a fresh set of functions
  each time.
* WebGPU knows every texture format of the specification, including the
  signed-normalised, integer, packed, depth/stencil and BC, ETC2 and
  ASTC compressed formats; unknown names used to turn silently into
  `bgra8unorm`. Textures report their real `format`, `dimension`,
  `mipLevelCount`, `sampleCount`, `usage` and `depthOrArrayLayers`,
  `viewFormats` are honoured, and a canvas can be configured as
  `rgba16float` (HDR) as well as `bgra8unorm` or `rgba8unorm`.
* WebGPU render pipelines honour their full state: stencil tests and
  operations, depth bias (used against shadow acne), front-face winding,
  strip index formats, unclipped depth, multisample masks and alpha-to-
  coverage, and overridable shader constants. Vertex buffers can use
  every WebGPU vertex format; previously anything but a few float and
  uint32 formats was read as three floats, which scrambled packed
  normals, colours and skinning weights. A shader stage without an
  `entryPoint` uses its module's only entry point, and
  `createRenderPipelineAsync()` and `createComputePipelineAsync()`
  exist.
* WebGPU render passes honour `setViewport()`, `setScissorRect()`,
  `setBlendConstant()` and `setStencilReference()`, which were ignored,
  so split views, UI overlays and the stencil effects of three.js draw
  where the page asks. A render pass can write to several colour targets
  at once, as deferred shading and three.js multiple-render-target
  effects need, and its depth/stencil attachment honours the stencil
  load, store and clear values and the read-only flags. Occlusion
  queries can be started and ended inside a pass.
* A WebGPU canvas keeps showing what was drawn into it after the page
  lets go of its context object; it used to go blank at the next garbage
  collection, and calling `getContext('webgpu')` again created a second,
  empty context. WebGL contexts are kept alive by their canvas the same
  way. `device.limits` reports the device's real limits instead of
  zeros, `adapter.features` and `device.features` list what the GPU
  supports, and `requestDevice()` honours `requiredFeatures` and
  `requiredLimits`, so three.js can use compressed textures and float32
  filtering. Invalid usage flags on a buffer or texture are reported as
  a validation error instead of aborting the page's renderer, and a
  failed `mapAsync()` rejects its promise.
* WebGPU is now part of every Linux, macOS and Windows build, as WebGL
  already was. When wgpu-native is not installed, the build downloads
  the pinned release for the platform and links it into the browser, so
  no extra library has to ship beside it. FreeBSD, NetBSD, musl-based
  Linux, Android and iOS, which wgpu-native publishes no release for,
  still build without it. WebGPU stays off until the browser is started
  with `--enable-webgpu`.
* Text falls back through the page's own `font-family` list. Only one
  family of the list was handed to the text engine, so a character that
  family lacks came from the system's fallback font and never from the
  next family the page names: in `font-family: Icons, Georgia, serif`
  the letters were in neither Georgia nor a serif. Every available
  family of the list and its generic family are now passed on in the
  page's order. With that the list is also followed past a missing
  Arial, Helvetica, Segoe UI, Roboto or SF Pro name, which used to end
  it with a stand-in, the default sans-serif font or for SF Pro the
  system font: `'Segoe UI', SegoeUI, Arial` never reached the page's
  own `SegoeUI` web font, and `'Roboto Mono', monospace` was drawn in a
  proportional font. System emoji fonts named in the list are left out,
  emoji being drawn in the emoji font wherever they stand, so text in
  `font-family: 'Apple Color Emoji'` is no longer a row of boxes; a
  page's own font under an emoji font's name, such as Google Fonts'
  Noto Emoji, keeps its place in the list. A bare `fangsong` is a
  family name like any other, as in Chrome.
* JPEG XL images are displayed, as Chrome now does. `.jxl` files decode
  through libjxl, an optional dependency like libavif, in `<img>`, CSS
  backgrounds and `<picture>` sources typed `image/jxl`; transparency is
  kept, lossy images are decoded to sRGB, and animated JPEG XL
  plays like an animated GIF or WebP. Image requests advertise
  `image/jxl` in their `Accept` header so servers can pick it. A build
  without libjxl, or with `-Djxl=disabled`, carries no JPEG XL code.
* A page that declares several `@font-face` rules for one family is
  rendered with the same faces on every load. A variable font file named
  by one rule per weight had every named instance in it registered as
  that rule's weight, and faces of one family that matched a request
  equally well were ordered by which download finished first: text on
  YouTube and Trendyol came out regular in one load and light or bold in
  the next, and a `unicode-range` subset file could lose to a fallback
  font. A variable file with a weight, width or optical size axis is
  now registered as its variable face alone, and of the faces that
  match equally well the one declared last is used, as in other
  browsers.
* The home page set in Settings is saved and used. A text field never
  fired `change` when it lost focus or on Enter, so Settings, which saves
  on `change`, dropped a typed home page; text inputs and textareas now
  commit a user edit with `change` before `blur`, as other browsers do.
  Settings has a Save button for the General fields again, each control
  saves only its own value so a second Settings tab no longer writes back
  stale ones, and the Home button opens the configured page instead of
  always `about:start`.
* A frame's `history.pushState` and `replaceState` act on the History
  object they are called on. YouTube binds the methods of a hidden
  `about:blank` frame to the top window's history, so every navigation
  to another video changed that frame's URL and left the page's URL,
  `history.state` and back button on the first video.
* `ResizeObserver.disconnect()` and `unobserve()` work. Both were bound
  to a no-op on the prototype, so a disconnected observer kept firing;
  YouTube's like counter threw a `TypeError` from such a callback on
  every navigation.
* The address bar, tab title and back button follow same-document
  navigations. The renderer reported a page's URL and title only when it
  opened, so after YouTube moved to another video with
  `history.pushState` the shell kept showing the first video; the
  regular tick now carries both, and a pushed entry becomes a back step.
* Inline elements paint their own box: background over the padding,
  `border-radius`, and borders, sliced at line breaks so only the first
  and last fragment get the left and right edges. Before, an inline
  element's background covered only its glyphs and its borders were not
  drawn or given space at all. YouTube's description link chips and
  Stack Overflow's inline `code` now get their rounded, padded
  background.
* A translucent background on an inline element is painted with its
  alpha. Pango's background attribute is opaque, so YouTube's
  `rgba(0,0,0,.05)` link chip in a video description became a solid
  black bar that hid its text.
* `white-space` on an inline element applies to its own text. The
  whole inline run used the mode of its first node, so a `pre-wrap` span
  inside a normal block lost its line breaks, and a `normal` span inside
  a `pre-wrap` block kept its runs of spaces. YouTube's
  `yt-formatted-string[split-lines]` relies on this for the blank line
  between paragraphs of its notices and descriptions.
* `::before` and `::after` inside inline content get their own box
  model. An inline pseudo-element now keeps its horizontal margin and
  padding, so YouTube's `89K • Streamed 1mo ago` and El País's section
  separators are spaced as in Chrome instead of running together. An
  `inline-block` pseudo-element inside an inline element is laid out as
  a box instead of flattened into text, which brings back the Guardian's
  pulsing live dot; and a pseudo-element's padding and margin are no
  longer counted twice when its width is measured, which made Amazon's
  video controls and YouTube's ad badge 8-10px too wide.
* An inline-block in a centered or right-aligned `white-space: nowrap`
  line reports its real position to scripts and hit testing. Paint
  already aligned the line, but layout placed the inline-blocks as if it
  were left-aligned, so BBC's centered section menu reported x=0 instead
  of 259 and YouTube's search tab icon sat 8px left of its button center.
* Text and inline-blocks that share wrapped lines are painted on the
  line boxes that layout computed. Paint drew each line at Pango's own
  line height and each inline-block at Pango's position, so with a CSS
  line-height the second and later lines drifted away from the layout:
  a link after a wrapped paragraph on YouTube floated above the
  baseline and text overlapped the inline-blocks around it. Text on a
  single line is drawn as before, and the horizontal position still
  comes from Pango so `text-align` keeps working.
* An image or SVG with a percentage width no longer widens the boxes
  around it when they are sized to their min-content. Such a replaced
  element is compressible: its min-content contribution is zero, as in
  Chrome. Before, a YouTube channel name next to a 100%-wide verified
  badge kept the full name width, so the badge drew on top of the text.
* Flex layout stops laying the same item out again when nothing it
  depends on changed. A row flex item was laid out twice, once to
  measure its height and once at its final place, and a stretched item
  a third time with its new definite height; nested flex containers
  multiplied that, so a 1,500-box YouTube page took 37,000 box layouts
  per relayout. The second pass now moves the already laid out subtree
  when the width is the same and nothing inside read the item's
  definite height, and an inline-block is laid out a second time only
  when the first pass changed its size. A forced relayout of a saved
  YouTube watch page drops from 74 ms to 8 ms; the layout of 6,587
  flexbox, grid, alignment, sizing and inline WPT files is unchanged.
* Fewer styles are recomputed after DOM changes. Setting an attribute to
  the value it already has no longer restyles anything (YouTube rewrites
  the same custom properties into `ytd-watch-flexy`'s `style` attribute
  dozens of times, each restyling ~2,500 elements); removing a child
  restyles only the `:has()` anchors around it unless a structural
  selector applies; and a parent with more than 64 children is no longer
  restyled whole on every insertion, because the structural-selector
  check now scans all children with hash lookups instead of giving up.
* YouTube restyles incrementally again, about five times faster per
  forced layout. One `:has()` selector whose compound had no class, id,
  type or attribute to key on (`:not(:has(...))`, or a bare `:has(> x)`
  after a descendant combinator) turned incremental restyle off for the
  whole page, so every `offsetWidth` read recomputed all ~4000 styles.
  Such an anchor now keys on the compound that holds the `:not()`, or on
  the nearest keyed compound to its left. An anchor also has to match
  every key of its compound, not just the first: `#content.x:has(...)`
  used to match YouTube's top-level `#content` and restyle the whole app
  after any change.
* `-webkit-line-clamp` clamps. `display: -webkit-box` with
  `-webkit-box-orient: vertical` and a line clamp now lays out as a
  block container whose text stops at the clamp line with an ellipsis,
  as in Chrome, instead of a flex row that showed every line. YouTube's
  "N chapters" rows spilled their whole chapter list over the results
  below. `-webkit-box-orient: vertical` without a clamp stacks the
  children, and `getComputedStyle` reports `-webkit-box` as written.
* An empty block that starts a new formatting context (`display: flex`,
  `grid`, `flow-root`, `overflow: hidden`) stops margins from collapsing
  through it, so a later child's top margin no longer escapes to the
  parent's top edge.
* Underlines, overlines and line-throughs skip inline-blocks and images
  inside a link: an avatar inside a link no longer gets a stray line
  under it.
* SVG presentation attributes (`fill`, `stroke`, `stroke-width`,
  `stop-color`, `visibility` and the other paint attributes) take part
  in the cascade as presentational hints. A value inherited from an
  ancestor no longer beats the element's own attribute: YouTube's
  icon wrapper sets `fill: currentcolor`, which painted the red play
  button of the YouTube logo black. `getComputedStyle` reports the
  attribute value as well.
* CSS masks take several layers. The `mask` / `-webkit-mask` shorthand,
  `mask-clip` and `mask-composite` (with the legacy `-webkit-` keywords)
  are parsed per layer, and gradient layers are composited the way
  Chrome does: each layer inside its own clip box, with `add`,
  `subtract`, `intersect` or `exclude`. The common "border only"
  idiom, `linear-gradient(#fff 0 0) content-box exclude,
  linear-gradient(#fff 0 0)`, now leaves a thin rim. YouTube's buttons
  use it for their rim light, which was painted as a gradient band
  across the whole button.
* `querySelector` and `querySelectorAll` find every element whose
  selector ends in an id when the id is used more than once.
  `document.querySelectorAll('#owner #avatar')` returned nothing on
  YouTube, which repeats ids such as `avatar`, `content` and `text` in
  every component, because only the first element with that id was
  tested.
* A timer or animation frame callback belongs to the window whose
  `setTimeout` or `requestAnimationFrame` was called. When an iframe's
  script called a function of its parent that scheduled one, the
  callback was tied to the iframe and silently dropped once the iframe
  was removed, which could leave the parent's scheduler waiting forever.
* Inserting a `DocumentFragment` (`appendChild`, `insertBefore`),
  `replaceChildren()` and setting `textContent` now invalidate the
  styles that depend on sibling position. Before, an item that stopped
  being `:last-child` because a fragment was appended after it kept its
  `:last-child` style.
* The toolbar, tab-strip and address-bar icons render on systems without
  librsvg's GdkPixbuf loader (Debian/Ubuntu `librsvg2-common`), which a
  KDE or minimal desktop often lacks. GTK hands SVG icons, symbolic ones
  included, to GdkPixbuf, so without that loader every icon was GTK's
  image-missing placeholder, with no warning. The shell now draws its
  bundled icons through the in-engine SVG renderer (`src/gtk/icons.c`)
  at the screen's own scale, recolouring the symbolic ones to the theme's
  foreground as GTK did, and sets the window icon only when GTK can load
  it. Ported from Northstar (northstar-browser#16).
* The geometry APIs report an inline element's own box.
  `getBoundingClientRect()`, `getClientRects()`, `offsetHeight` and
  the rest returned the rectangle of the line a `<span>`, `<a>` or
  `<code>` sat on, so with `line-height: 1.6` a 16px link measured
  22px high and started at the line's top. They now return the content
  area of the element's font (ascent plus descent around the baseline,
  rounded as other browsers round them) plus its padding and border,
  the same box the background is painted in, and a line that mixes
  text directions is measured over all of it. That painted box also
  follows a raised or lowered `<sup>` / `<sub>`, is left open on the
  side its `direction` says when it wraps, and is no longer painted
  for a `visibility: hidden` inline. A border width without a border
  style no longer takes up room on the line.
* A printable key fires one `keydown`, not two. Embedders send a
  keydown and then a keypress (`kind` 3) for each typed character, and
  the keypress path dispatched `keydown` again before `keypress`, so
  every letter typed into a page reached its `keydown` listeners twice
  in the GTK and Java shells. Kind 3 now fires only `keypress`, as
  `libnordstjernen.h` documents, and is skipped when the keydown before
  it was cancelled.
* Clicking an `<a download>` link saves the file instead of navigating
  to it. Only a scripted `element.click()` honoured the attribute; a
  real mouse click followed the link like any other.
* Java browser: the page's own shortcuts no longer swallow the
  browser's. Alt+Left, Alt+Right and Alt+Home did nothing while the page
  had the focus, because the page view consumed every arrow and Home
  key before the window's key bindings ran.
* Java browser: Ctrl+X / Ctrl+V (and Shift+Insert) cut and paste in text
  fields, and the right-click menu of a field offers Cut, Copy and
  Paste. Text a page copies (`navigator.clipboard.writeText`, a copy
  button) reaches the system clipboard.
* Java browser: downloads work. The renderer reports a download as the
  URL and the page's suggested file name separated by a tab, which the
  Java shell handed whole to `URI.create`, so every page-initiated
  download was silently dropped. The save dialog now opens in the
  Downloads folder with the suggested name, and `data:` and local
  `file:` downloads are saved too.
* Java browser: Space pages down (Shift+Space up) when no text field has
  the focus, and the arrow, Page and Home/End keys move the caret in a
  focused field instead of also scrolling the page. Pages receive
  `keyup` for every key, `code` `"Space"` for the space bar, and AltGr
  characters such as `@` on European layouts on Windows.
* Java browser: zoom reflows the page like the GTK shell — the CSS
  viewport is the window width divided by the zoom, the zoom steps
  through the same 25–500 % ladder, and resizing the window, opening the
  find bar or showing the horizontal scrollbar relays the page out.
  Pages render sharp on HiDPI screens: frames are rasterised at the
  screen's scale factor and `window.devicePixelRatio` reports it.
* Java browser: page audio plays through `nordstjernen-audio`, which the
  shell starts beside the renderer and silences on navigation, as the
  GTK shell does. A page can take the window full screen (Esc leaves),
  a middle click opens a link in a new window, touchpad scrolling and
  Shift+wheel sideways scrolling work, animations refresh at about
  30 frames a second, and a link clicked while a page is loading is
  followed once the load finishes instead of being ignored.
* Java browser: an address typed without a scheme is normalised like
  the GTK shell's — an existing local path opens as a `file:` URL,
  `localhost` and `host:port` are hosts, and the command-line start URL
  is normalised too.
* Java library: `RemotePage.render` and `renderRgba` return the frame
  again when called twice for the same region; the second call used to
  come back fully transparent because the renderer answers an identical
  request with `X-Unchanged` and no pixels. Renderer headers are decoded
  as UTF-8. `RemoteBrowser` adds `paste`, `cutSelection`,
  `clipboardText`, `openContextMenu`, `setDevicePixelRatio` and
  `audioCommands`, and frames report `downloadName`, `clipboard`,
  `audio` and `requestedScrollX`; the new `AudioHelper` plays a
  session's audio for any embedder.
* Android: pages no longer stay blank and white after a load until they
  are reloaded. The progress bar resizes the page view as a load starts
  and ends, and every resize gives the view a fresh, white bitmap. When
  a render of the previous page was still running as the new page
  arrived, the new page's render request was dropped, so the white
  bitmap stayed on screen; animated pages such as `about:nordstjernen`
  hit this most. The request is now kept, and a frame the renderer
  reports as unchanged is copied into a bitmap that has not yet received
  it, so a view resized away and back is repainted too.
* Icon fonts keep the ligatures that start with "s". ns-pango hands
  HarfBuzz made-up glyph ids for characters a font lacks, and HarfBuzz
  14.4 stores per-lookup coverage answers under the low 14 bits of the
  id. In a font without a space glyph, the made-up id for a space was
  remembered as "not covered" under glyph 32, the letter "s" in Material
  Icons, so once any text with a space had been shaped in that font,
  `search`, `settings`, `star` and `share` were drawn as plain words
  while other icons kept working (Britannica, Google). ns-pango now
  gives HarfBuzz per-call stand-in ids below that range and writes the
  made-up glyphs back afterwards. `subprojects/ns-pango.wrap` moves to
  the ns-pango commit that carries the fix; it also brings the fork's
  shape and item cache fixes and the merge of upstream Pango 1.58.2.
* A `::before` or `::after` with text content that becomes a flex or
  grid item paints its background once, on the item box, sized by its
  `width` and `height`. The generated text painted the background again
  over its own line box, so Tripletex's hidden `width: 0; height: 2px`
  focus underlines showed as blue bars under every input.
* `@font-face` rules honour their `font-weight` and `font-style`
  descriptors. A downloaded face was registered under its CSS family
  with whatever weight and slant the font file reports for itself, so
  when one family listed several files the choice between them followed
  the files' metadata rather than the stylesheet, and a face declared
  `font-weight: 700` whose file calls itself regular was emboldened
  again on top. The declared weight and style now describe the face.
  A face without the descriptor keeps what the file reports, and so
  does the weight of a face declared with a weight range or backed by a
  variable font. FINN's category labels were drawn in a bolder face
  than the regular one they ask for, Spotify's headings in the wrong
  face of their family, and the New York Times' summaries came out
  about ten pixels wider per line than in their declared face.
* Absolutely and fixed positioned elements assigned to a shadow root's
  `<slot>` find their containing block in the flattened tree, through the
  slot and its shadow ancestors, instead of among their light-DOM
  ancestors. A slotted `position: absolute; inset: 0` scroll container
  was placed against the viewport and painted under the component's
  opaque layout, so Tripletex showed its menus but no page content.
* Elements inside an inline `<svg>` report their geometry to scripts.
  `getBoundingClientRect()` returned an empty rectangle at 0,0 and
  `getClientRects()` an empty list for every `<g>`, `<path>`, `<rect>`,
  `<use>` and `<text>`, `getBBox()` ignored the transforms of child
  elements and knew nothing about `<use>`, `<text>`, `<image>` or a
  nested `<svg>`, and `getCTM()` / `getScreenCTM()` carried only the root
  `viewBox` scale, without `preserveAspectRatio`, element transforms,
  nested viewports, the root's padding and border, CSS transforms or page
  scroll. All of them are now measured by the SVG renderer itself, with
  the transforms, `viewBox` fitting, `<use>` and `<switch>` handling it
  paints with, so a script that positions a tooltip, measures a chart
  label or checks whether an icon is on screen gets the box that is
  drawn. A path arc that ends where it starts is skipped instead of
  drawing a stray curve, and CSS rotations by a multiple of 90 degrees
  use exact sines and cosines.
* SVG `systemLanguage` is honoured. An element whose `systemLanguage`
  list names none of the user's languages is no longer drawn, and
  `<switch>` picks the first child whose language matches instead of
  always the first one, so a translated diagram shows the reader's
  language rather than whichever translation comes first in the file.
* Clicking into the address bar selects the whole address, as in other
  browsers; a second click places the cursor, and dragging still selects
  part of the text.
* The title bar shows the version after the browser name
  ("Nordstjernen Browser 1.0.29"; just "Nordstjernen" when space is short).
* 32-bit builds: the selector-cache hash folded a pointer-sized value
  with `>> 32`, which is undefined on i386 and put every key in one
  bucket, so each lookup scanned the whole cache. The fold is now done
  in 64 bits. minimp3's short-block scalefactor loop states its array
  bound, so a 32-bit LTO link no longer fails `--werror` on
  `-Wstringop-overflow`. Ported from northstar-browser.
* No more 64-bit format and pointer-type warnings on macOS in the
  IndexedDB, Temporal and WebAssembly code. Ported from
  northstar-browser.
* `<picture>` is an ordinary inline element again and the `<img>` inside it
  is the image, as in other browsers. The image used to be laid out with
  the `<picture>` element's style at its natural size, so the `<img>`'s own
  `width`/`height` attributes and CSS (`width: 100%`, `max-width`,
  `position: absolute`, ...) were ignored: hero images covered headlines,
  card images grew to twice their height and product shots were squeezed
  instead of cropped. A `<picture>` without an `<img>` now renders nothing.
  `<source>` selection is unchanged.
* An inline `<svg>` that has only a `viewBox` (no `width`/`height`) no
  longer stretches the box around it. Floats, inline-blocks, buttons,
  absolutely positioned boxes, `auto` grid tracks and table cells measured
  it at the full width of the page, so icon buttons became hundreds of
  pixels wide and drew their icons as huge black shapes. Such an SVG now
  adds no width to its container's min- and max-content size, as in other
  browsers, takes its width from a definite `height` and its aspect ratio,
  and still fills the line of a flex container or an ordinary block.
* An image, video or SVG with a percentage width (`width: 100%` and the
  like) inside a box that sizes itself to its content -- a float, an
  inline-block, an absolutely positioned box, an auto table column, a
  flex or grid item -- adds its natural width to that box's max-content
  size and nothing to its min-content size, as CSS Sizing specifies (an
  SVG without a natural width counts as 300px here, a definite height
  and aspect ratio take precedence). It used to add the percentage of the
  page width, so such a box grew to the full width and the image was
  drawn at that width.
* A `::before` or `::after` with `display: block` (or `flex`, `grid`)
  and text content is a block box of its own. It used to be laid out as
  inline text at the start of the element's first line or the end of its
  last one, so it did not start a new line, and its width was added to
  the text's in shrink-to-fit sizing instead of the wider of the two being
  taken. Tabs that reserve their bold width with a hidden block `::before`
  grew by about half, and headings and counters drawn with block pseudo
  content ran into the text beside them.
* Table cells (`<td>`, `<th>`) get their `::before` and `::after`
  generated content. It was never built for cells, so sort arrows,
  `content: attr(data-label)` labels in responsive tables and icons drawn
  in a cell's pseudo-element were missing.
* CSS grid placement by name follows the spec. `grid-column: content`
  finds the lines named `content-start` and `content-end` (the implicit
  area that line names create), the end edge of `grid-row: top / nav` or
  `grid-area: a / 1 / b / -1` resolves to `nav-end`/`b-end` instead of
  the area's start line, and an item with only an end line
  (`grid-row-end: main`) is placed against it. Such items used to fall
  back to auto-placement, which squeezed the Guardian's front-page
  containers into 60px columns.
* Grid rows are sized from single-row items first and then from spanning
  items, smallest span first, and a spanning item's extra height goes to
  rows that have not reached their content height limit before it is
  shared out evenly. An empty row next to a spanning header no longer
  takes half of the header's height.
* `flex` with only a basis (`flex: 100%`, `flex: 30px`,
  `flex: calc(...)`) sets `flex-grow: 1` and `flex-shrink: 1`, as the
  shorthand defines. The grow factor stayed 0, so such items did not grow
  into the free space of their flex line.
* A single-value `overflow` (`overflow: hidden`) now sets `overflow-x`
  and `overflow-y`, so it takes part in the cascade like any shorthand.
  Any `overflow-x`/`overflow-y` from another rule used to win over it,
  even when the `overflow` rule was `!important` or more specific, so
  `overflow: hidden !important` utility classes did not clip.
  `element.style.overflowX` and a rule's `style.overflowX` read back the
  value as well.
* A custom property whose value is `var(--b, initial)` (or `inherit`,
  `unset`) sees `--b` when `--b` is a plain value declared later in the
  same rule or in the inline style. The fallback keyword used to win and
  the property was treated as unset, so Netflix's card grid lost its
  `flex-basis` and stacked the cards.
* Form controls get the default look other browsers give them:
  `<button>`, `<input>` and `<select>` use a 13.33px system font and
  `<textarea>` a 13.33px monospace font instead of the page's font, buttons have `1px 6px` padding and a
  2px border, and `<select>` and `<textarea>` a 1px border with Chrome's
  padding. Unstyled buttons and search boxes were drawn in the page's
  16px serif with wider padding, and fixed-size icon buttons left too
  little room for their icon.
* A `<video>` whose metadata has not loaded uses the 300x150 default
  object size when only its width or only its height is set, as in other
  browsers. `<video style="width: 100%">` without a loaded source used to
  be as tall as it was wide, a square blank box that pushed the page down.
* A wrapping flex container (`flex-wrap: wrap`) with a percentage height
  resolves it against its containing block's height. It used to take the
  percentage of its own width, so a one-line header with `height: 100%`
  became as tall as it was wide and `align-items: center` pushed its
  items hundreds of pixels down.
* An absolutely positioned box placed at its static position inside a
  flex or grid container, or in a right-to-left block, now moves with its
  content. Only the box itself was moved, so its text and children stayed
  where block layout had first put them: search placeholders and icons
  were drawn below their input.
* Table cells with `display: none` no longer take a column. They were
  still built into their row, so a hidden responsive header cell
  (`colspan="2"`, `width: 100%`) widened GitHub's file table past its
  container and pushed the commit message and date columns out.

1.0.29:
======
* The about:nordstjernen splash shows version 1.0.29.
* Clipboard in text fields: paste with Ctrl+V, Shift+Insert or Cmd+V on
  macOS, and from a new right-click menu on inputs, textareas and
  contenteditable elements (Cut, Copy, Paste, Select All). Ctrl+X cuts and
  Ctrl+C, Ctrl+Insert and Select All act on the focused field's text
  instead of the page. Pasting fires a cancelable `paste` ClipboardEvent
  whose `clipboardData` holds the text, honours `readonly` and `maxlength`,
  and turns line breaks into spaces in single-line inputs. Password fields
  cannot be copied or cut. `beforeinput`/`input` are now InputEvents with
  `inputType` and `data` for typing, deleting, pasting and cutting, and
  `DataTransfer` treats the `text` and `url` formats as `text/plain` and
  `text/uri-list`.
* Fixes for the HiDPI, layout and smooth-scrolling changes:
  - Keyboard scrolling (arrows, Page Up/Down, Space, Home/End) moves the
    page again instead of the scroll container under the mouse pointer.
  - On scroll-snapping pages one wheel notch or key press moves one snap
    point; the eased scroll used to skip about a dozen sections.
  - Zooming out below about 35% no longer lays the page out narrower and
    shorter than the window.
  - A page restored with Back after the window moved to a screen with a
    different pixel density picks up the new density, `resolution` media
    queries re-apply when the density changes, and out-of-range device
    pixel ratios are clamped instead of ignored.
  - Absolutely positioned children of 3D-transformed elements are drawn
    inside the transformed element again.
  - `vw`/`vh` inline styles read back from `element.style` follow
    viewport resizes; `getComputedStyle()` on a `display: none`
    `::before`/`::after` returns its real values.
  - A crafted WOFF2 file can no longer decode to a font of over 64 MB.
  - A float in the first paragraph of a block whose top margin collapses
    through (common in blog posts: `<p><img style="float:left"></p>`) no
    longer drops below the text beside it, and blocks below every float
    no longer rebuild the float bands (pages with many floats laid out up
    to seven times slower).
  - `<hr>` beside a float stops at the float's edge again (UA
    `overflow: hidden`, as in other browsers); column-flow grids measure
    their min-content with their own font; very large `line-height`
    values no longer overflow to a zero-height paragraph.
  - Each tab in single-process mode no longer commits its whole
    framebuffer up front, and the shell rejects frames larger than it
    asked for.
* Pages are drawn at the screen's real pixel density. On a Retina or other
  HiDPI display the renderer used to paint at one device pixel per CSS pixel
  and the window stretched the frame, so text and images were blurry. The
  frame is now rendered at the window's scale factor (2x on a Retina Mac,
  fractional scales on Linux) and shown pixel for pixel, re-rendering when
  the window moves to a screen with another scale. `devicePixelRatio`,
  `resolution` and `-webkit-device-pixel-ratio` media queries and `srcset`
  report the real ratio, so pages pick their sharp images. The renderer
  framebuffer limit grows from 2560x1600 to 6144x3456 device pixels, so wide
  windows are no longer cut off at 2560 CSS pixels.
* Text flows around floats like in other browsers: a paragraph next to a
  floated figure keeps its full width and only its lines beside the float
  are shortened, so text returns to the full width below the float. The
  whole paragraph used to be narrowed for its entire height, which made
  Wikipedia articles about 50% taller than in Chrome. Floats also no longer
  get their top margin twice, and a float before a block whose top margin
  collapses through the parent moves down with that margin.
* Absolutely positioned and `display: none` table rows are taken out of the
  table. Wikipedia hides collapsed table rows that way, and they used to
  stay in the grid at full height.
* Definite `min-width` and `max-width` limit a box's min- and max-content
  width, and the flex items of a single-line row contribute their min-content
  width as the flex spec describes (clamped by their flex base size when
  they cannot grow or shrink). A centered flex column holding a heading with
  `max-width` no longer stretches to the full width.
* Lit and other web components that define their reactive properties in an
  `observedAttributes` getter work: `customElements.define` now reads
  `observedAttributes` once at definition time, as the spec says, instead of
  after the first element was constructed. Lit components on MDN never
  re-rendered, so every dropdown menu in MDN's header stayed open.
* A `display: contents` shadow host lays out its shadow tree, so content
  assigned to a hidden `<slot>` is not drawn.
* `visibility: hidden` hides `::before`/`::after` text, and in flex and grid
  containers those pseudo-elements become their own items. Stack Overflow's
  menu labels ("About", "Active") were drawn twice.
* Percentage widths of inline-blocks resolve against the line's containing
  block during layout. The real layout sized them correctly and then laid
  them out again against their own content width, so a `width: 50%`
  inline-block came out a few pixels wide (apple.com's region picker showed
  "..").
* `display: none` on `::before` and `::after` removes the pseudo-element,
  as when another rule sets its `content`.
* `::placeholder` honours `opacity` and `visibility`, and keeps the default
  grey (#757575) when a rule changes other properties. GitHub's sign-up
  field drew its hidden placeholder in black on top of its label.
* Reading an element's inline style from script is much faster:
  `style[i]`, `style.length`, `getPropertyValue()` and
  `getPropertyPriority()` no longer re-serialize and re-parse the whole
  `style` attribute on every call. bbc.com/news loads in about 6 s of CPU
  instead of 33 s; in the desktop browser it used to pass the renderer's
  30-second reply timeout, restart, and never finish loading.
* Scrolling is smooth. Touchpad deltas are applied 1:1 (they were multiplied
  by 60, so a small swipe jumped hundreds of pixels), the scroll continues
  with momentum after the fingers lift, mouse-wheel notches and the arrow,
  Page Up/Down, space, Home and End keys glide to their target, and each
  scroll rides on the next frame request instead of a separate round trip.
  The browser no longer re-runs a hover hit test after every frame while
  the pointer is still (GTK repeats the last motion event), and holds hover
  updates until scrolling stops; hovering tests only the exact point under
  the pointer. Scrolling Wikipedia went from about 9 to about 55 frames per
  second on a 2x display. Wheel and touchpad scrolling also lets the
  renderer delay page timers and relayouts while the gesture lasts, as it
  already did when the scroll position came from the browser window.
* A single-line row flex container is as wide as the sum of its items'
  min-content widths, not its widest item, when it is squeezed. GitHub's
  header menu shrank below its content and the buttons ran into each other.
  Text under `white-space: nowrap` or `pre` is never measured as if it could
  wrap, including text with letter or word spacing.
* A `grid-auto-flow: column` grid is as wide as the sum of its columns, so
  button rows like apple.com's "Learn more / Buy" are no longer cut off.
* Paint order follows stacking contexts: an element with a positive
  `z-index` inside a positioned `z-index: auto` box is painted above later
  positioned siblings, and flex and grid items with a `z-index` are lifted
  even without `position`. apple.com's hero headline and buttons were
  hidden under the hero image.
* Text uses the same fonts and widths as Chrome on macOS. `sans-serif` is
  Helvetica (it was Verdana, about 14% wider, so text wrapped earlier and
  overflowed its boxes), `serif` is Times, `monospace` Menlo, `cursive`
  Apple Chancery, and `system-ui`, `-apple-system` and `BlinkMacSystemFont`
  the San Francisco system font. Glyph advances are no longer rounded to
  whole pixels, and font sizes reach HarfBuzz as CSS pixels, so San
  Francisco gets the same optical size and tracking as in Chrome; measured
  string widths now agree with Chrome to a tenth of a pixel. `line-height:
  normal` comes from the font's own ascent, descent and line gap.
* WOFF2 web fonts load on systems whose FreeType was built without Brotli,
  such as Homebrew's on macOS. Those fonts used to fail silently and pages
  fell back to a default face (GitHub's Mona Sans showed as Verdana). The
  new in-tree decoder `src/woff2.c` unpacks the Brotli stream and rebuilds
  the transformed `glyf`, `loca` and `hmtx` tables over libbrotlidec.
* Every named instance and the variable pattern of a web font are now
  registered under its CSS family, so a variable font such as Mona Sans
  renders at the requested weight instead of its first instance.
* Zoom reflows the page like other browsers: at 150% the page is laid out
  for a viewport 1.5 times narrower instead of being magnified and cut off
  at the right edge.
* Security audit of the engine, shell and helpers. Fixed memory-safety
  bugs that web content could reach:
  - Out-of-bounds reads and writes: WebGL texture uploads sized for the
    wrong pixel format or ignoring the unpack state; a grid
    `repeat(auto-fill, ...)` track count past the stored tracks; CSS
    per-rule match arrays one slot short for `::file-selector-button`;
    `container-name` lists of 16+ names; word selection over text with
    lone surrogates; Ogg Vorbis links and libav frames whose channel
    layout changes mid-stream in the audio helper; shared-memory video
    geometry re-read after it was validated in the shell.
  - Use-after-free when page script runs in the middle of an operation:
    custom element upgrades and `whenDefined`, `replaceChildren` and
    template `innerHTML`, radio groups, inline event handlers,
    `addEventListener` with an AbortSignal getter, EventSource dispatch,
    structured clone and worker messages over resized or detached
    buffers, `getAnimations()`/`getKeyframes()`, performance entries and
    observers, IndexedDB handles, canvas state and paths, WebAssembly
    memory buffers passed to `transfer()`, WebCrypto ECDH peer keys,
    scrollbar and headless hit-testing, and queued scripts or document
    index entries for removed nodes.
  - Stack exhaustion from deep nesting: `:nth-child(of ...)`, selector
    chains, `@supports`, `@container`, `image-set()`, time values,
    `random-item()`, nested grids and inline runs. CSS nesting can no
    longer expand a small stylesheet into gigabytes of selectors.
  - Integer overflow and runaway sizes: textarea rows, fitted input
    columns, multicol splits, animation delays, SVG arcs and sizes, PDF
    page rasters, print spans, Web Audio and microphone buffers.
* More fixes from the security audit:
  - `fetch()` and message delivery take the requesting document from the
    engine, not from `this.location`, which a page could forge to reach
    about: pages, local files or another site's cookies.
  - Engine-private `data-nd-*` attributes can no longer be read or written
    through `toggleAttribute`, `setAttributeNode`, `Attr.value` or the
    namespaced attribute methods; a page could otherwise make
    `<input type=file>` read any local file the renderer can open.
  - The unused `__ndDocEnter`/`__ndDocExit` globals are gone.
  - WebGL validates draws against the GL driver's own buffer and
    vertex-array state, keeps the calling context current while page
    `valueOf` code runs, and reads the canvas back without the page's pack
    settings; WebGPU keeps borrowed handles and mapped ranges alive while
    in use.
  - Use-after-free fixes for live collections, IntersectionObserver and
    ResizeObserver callbacks, Attr wrappers, form validation, pointer lock,
    `scrollIntoView()`, `document.scripts`, `document.body`, table row and
    cell insertion, `hashchange`, frame creation, and DOM insertion methods
    whose custom element callbacks move nodes; freed nodes no longer stay
    the `:active`/`:hover`/`:focus` element.
  - Media elements only send engine-issued tokens to the audio helper, and
    long chains of safe-browsing "continue" prefixes no longer recurse.
  - Titles and URLs with invalid UTF-8 can no longer inject markup into
    about:history. An iframe's internal realm document and window are no
    longer reachable as properties of the iframe element, so a
    cross-origin frame's DOM stays out of the embedding page's reach.
  - Extension content-script natives are removed from the page even when
    the content script fails; `DecompressionStream` output per chunk is
    capped at 256 MiB; assigning to read-only accessors such as
    `element.dataset` no longer crashes; error reports copy the file name
    before running the thrown value's `toString()`; orphaned nodes are not
    swept while page script is still on the stack, and freed nodes are
    dropped from video-frame callbacks and the pending fullscreen target.
* The shell and helpers trust the sandboxed renderer less: media helper
  commands with line breaks or over-long lines are refused, saved pages
  are not copied through symlinks, cursor names are limited to CSS
  keywords, renderers no longer inherit other tabs' descriptors, and
  `file:` downloads from web pages are refused.
* Sandbox: Landlock now also restricts creating symlinks, fifos, sockets
  and device nodes, and restricts truncation; it picks the rights the
  running kernel supports instead of failing on older kernels. Seccomp
  refuses the TIOCSTI/TIOCLINUX terminal-injection ioctls.
* Web security: subresource redirects keep their top-level site (cookies,
  `Sec-Fetch-Site`, `Origin`); `document.cookie` can no longer replace
  HttpOnly cookies; about:blank/about:srcdoc no longer count as browser
  pages; HSTS applies to mixed-case URLs; the nghttp2 backend refuses
  request methods containing line breaks and caps response headers at
  1 MB; frame documents read cookies for their own URL; IndexedDB is
  refused for opaque origins (file:, data:, about:) instead of sharing
  one database between them; extension content scripts keep their
  privileged natives away from the page.
* Pages load again in the desktop browser on macOS versions whose
  `shm_open()` rejects `O_CLOEXEC`. Creating a tab's shared framebuffer
  failed there, so no renderer process was started and every page stayed
  blank with "Done" in the status bar. The framebuffer is now opened
  without the flag and marked close-on-exec afterwards in that case.
* Event listeners are indexed by their target. Dispatching an event to a
  node, dispatching to the window, and checking for a duplicate in
  addEventListener each walked every listener of the page; they now look
  only at the target's own listeners.
* IntersectionObserver entries are only built for targets whose
  intersection changed. Every relayout built a full entry with three
  DOMRects for every observed target and dropped most of them.
* The animation check after each style pass skips elements that cannot
  have anything to do: those without animation state and without an
  animation or transition property, and those whose style was reused and
  have nothing running. It no longer computes their depth and sorts them.
* Style elements inside shadow roots and frames are no longer rewritten on
  every relayout. Their CSS is flattened and scoped to the host, which is a
  pure function of the text and the host, so the result is now kept by
  that text. Pages with many such style elements relayout faster
  (Speedometer's Svelte-Complex-DOM 204 ms to 115 ms).
* Relayouts measure text once per distinct run instead of on every pass.
  The size, line count and baseline of a measured text layout are kept,
  keyed by its text, font, attribute list and layout settings, so a forced
  layout after a small change no longer shapes and breaks every paragraph
  of the page again. Speedometer's NewsSite layout time halves.
* Pages that repeat the same `<style>` many times, such as inline SVG
  icons that each carry their own style element, restyle much faster.
  Consecutive style elements are merged into one sheet, and every copy of
  a rule was matched against every element it could apply to; an earlier
  copy can never win over a later identical one, so only the last copy of
  each repeated style text is kept. A Speedometer Complex-DOM page has 416
  copies of one icon style, 98% of its selector matching.
* Shadow DOM pages restyle faster. Style sheets in shadow roots are scoped
  by an attribute on the host, so their rules read `[data-nd-host="7"] .x`;
  the ancestor filter that skips rules whose ancestors are not on the
  element's path ignored attributes, and every host's copy of a rule was
  matched in full against every element. Exact attribute values in ancestor
  position now go into the filter too. Speedometer's TodoMVC-WebComponents
  style pass takes 57 ms instead of 221 ms.
* Placing absolutely positioned boxes nested in other positioned boxes is
  faster: finding each box's static position no longer walks up the tree
  for every box it visits, but compares document order ranks and a set of
  the box's ancestors made once.
* Large blurred box shadows paint up to 250 times faster. A blurred rounded
  rectangle is the same along its straight middle, so the blur now runs on a
  copy with the middle cut short and the uniform row and column are
  repeated back to full size. TodoMVC's 550 by 6000 pixel list shadow took
  300 ms per paint and now takes about 1 ms. The pixels are unchanged.
* Blurred box shadows are drawn once and reused. Every frame blurred every
  visible shadow again, three passes over a fresh surface each; the blurred
  surfaces are now kept, keyed by size, corner radii, blur and colour, up to
  32 MB.
* Loading a frame no longer measures the whole JavaScript heap. The frame's
  `performance` object needs to know whether the parent has
  `performance.memory`, and reading it to find out walked every object of
  the runtime.
* Event dispatch no longer walks every listener of the page after each
  target it visits to clear out removed listeners when none was removed.
* Dispatching an event no longer searches the document. Looking up the
  window's `on<type>` handler fell through to the window's named
  properties whenever the page had not set one, which walked the whole
  document for a frame and then an element with that name, for every
  event.
* Relayouts skip the transition and animation check for elements whose
  style was reused unchanged and that have nothing running. An element with
  `transition: all` compared every transitionable property on every
  relayout.
* Restyles after a DOM change are much faster on pages whose elements
  declare `transition`. Every element that had ever been checked for a
  transition was restyled on every relayout, with its whole subtree, even
  when nothing was animating; now only elements whose style an animation
  or transition actually changed are. Speedometer's Complex-DOM suites run
  two to five times faster (Svelte-Complex-DOM 748 ms to 244 ms).
* The title bar always shows the browser name. "Nordstjernen Browser" sits
  centred in the window, moves to the right edge once the tabs reach the
  middle, and shortens to "Nordstjernen" when the full name no longer fits.
* The Nordstjernen "N" logo is back at the right end of the toolbar; clicking
  it opens nordstjernen.org.

* `flex: unset`, `flex: inherit` and the other CSS-wide keywords reset all
  three flex longhands. `flex-basis` kept its old value, so GitHub's
  security section drew its screenshot as an 18px wide sliver.
* Auto margins work in wrapping flex containers (`flex-wrap: wrap`): free
  space on each line goes to the items' `auto` margins, and `margin-top` or
  `margin-bottom: auto` aligns an item in its line. MDN's Baseline box
  showed the browser icons next to the label instead of at the right edge.
* Links, labels and summaries with `display: inline-block` are laid out as
  inline blocks, with their vertical padding, instead of as plain text.
  MDN's table of contents links were 19px tall instead of 32px. Inline
  blocks and images with a horizontal margin are no longer moved right by
  that margin a second time.
* Margins collapse as in other browsers. When a first child's top margin
  collapses through its parent, the parent's box now starts below that
  margin, so its background and border no longer cover it. A top margin
  also collapses with the margin above the parent, and flex and grid items
  keep their children's margins inside. The root element keeps its
  children's margins too, while `<body>` lets its last child's bottom
  margin collapse through it. MDN's page header was 16px shorter than in
  Chrome.
* Grid sizing: `minmax()` tracks keep their minimum when a grid with
  flexible columns is too narrow (MDN's three columns overflowed the
  window), a stretched grid item stops at its `max-height`, and `0fr` or
  `0.5fr` rows in a grid without a fixed height get that fraction of their
  content. The `grid-template-rows: 0fr` accordions on github.com showed
  every closed panel open. Flex and grid items with `overflow: hidden` now
  clip their content even when they are zero pixels tall.
* Each line box takes the `line-height` of every inline element on it, as
  CSS describes. A `<span>` with a larger font or line height inside a
  paragraph made its lines taller when drawn but not in the layout, so the
  text overlapped the next block; GitHub's feature descriptions were 9px
  short. A line made only of smaller text keeps the paragraph's line height.

* A box shadow without blur is drawn only outside its box. A shadow
  shifted sideways also showed a strip inside the box on the opposite
  edge, so MDN's table of contents links had a grey line on both sides.

* Solid borders whose sides have different colours meet in a diagonal
  mitre, as in other browsers, so CSS triangles drawn with transparent side
  borders show as triangles. Stack Overflow's "More" dropdown arrow was a
  black bar.

* An absolutely positioned `::before` or `::after` with `content: ""`
  no longer draws its borders and background a second time around an empty
  line of text next to the element.

* A box with `aspect-ratio` and an explicit `min-height` (or one that
  scrolls vertically) takes the height from its ratio even when its content
  is taller, as the spec's automatic minimum size describes. Content still
  grows such a box when `min-height` is `auto`.

* The experimental V8 JavaScript backend is removed. The `js_engine` and
  `v8_root` build options, `src/js_v8.cc`, docs/V8.md and the V8 CI job are
  gone; every build binds the DOM to QuickJS, with `-Dquickjs` still picking
  the in-tree quickjs-ng fork or Bellard's original QuickJS.

* `-Dquickjs=quickjs` builds again. The binding had started calling four
  quickjs-ng functions that the adapter for Bellard's original QuickJS did
  not provide (`JS_ToNumber`, `JS_GetClassCount`, `JS_NewForwarder`,
  `JS_CloneCFunction`), so `src/js.c` no longer compiled there. The adapter
  now supplies them; a frame's copies of native functions forward to the
  page's functions on that engine, as docs/quickjs.md describes.

* The window hands each page frame to GTK as a texture instead of painting
  it through cairo on every redraw. GTK had to rasterize the whole frame
  into a new image and upload it each time the window redrew, also when
  only a wheel event or a video frame changed; it now uploads a frame once.
  Scrolling a results page in a 1200x760 window on a 2x screen draws 51-54
  frames a second instead of 44-46, and the window's memory stays around
  100-130 MB instead of 120-250 MB.
* Scrolling no longer waits for the renderer. The renderer paints the page
  as tiles and keeps each `position: fixed` and `position: sticky` part in
  its own layer; the window keeps the tiles as textures and moves them
  itself, so a long task in the page's scripts no longer stops the page from
  moving, and only tiles that come into view are uploaded. After a change on
  the page only the visible tiles are painted again, and tiles whose pixels
  did not change stay on the GPU. A playing YouTube video is drawn under the
  tiles. Scrolling at 1500 px/s in a 1280x800 window on a 2x, 120 Hz screen:
  Wikipedia 56 -> 102 frames a second, GitHub 51 -> 102, BBC News 42 -> 100,
  a YouTube video page 38 -> 95, and the longest pause on the YouTube video
  page went from 509 ms to 25 ms. Pages that cannot be split this way (for
  example `background-attachment: fixed`) still get full frames;
  `NS_TILES=0` turns tiles off.
* A grid item can span more than 24 rows. `grid-row: span N` and the other
  span forms were cut to 24, the limit on explicit tracks in a template,
  although implicit rows go up to 4096. Google's image results lay their
  tiles out on 5px rows with spans of 25 to 100, so every tile was 24 rows
  tall, the images were cropped and the captions were drawn over them.
  Column spans keep the 24 track limit.
* Web fonts used only by `::before` and `::after` content are downloaded.
  The window decided which `@font-face` files to fetch from the text nodes
  in the document, so an icon font that a page only uses through generated
  content (Britannica writes every icon as `content: attr(data-icon)`) was
  never loaded, and the icon names were drawn as plain words.

* Signing in to Google works: Gmail opens after the email and password
  steps, where the sign-in page used to turn the browser away with "This
  browser or app may not be secure" after the email. Methods and
  attributes of Node, Element, Document and the other node interfaces now
  check that `this` is a real node, as WebIDL requires: called on any other
  object they throw a TypeError ("Illegal invocation"), the promise-returning
  ones reject, and the `[LegacyLenientThis]` handlers `onmouseenter`,
  `onmouseleave` and `onreadystatechange` return undefined. Before, they
  quietly returned null or 0, or ran on the wrong object, and Google's
  sign-in checks for this. `HTMLImageElement.decode()` called on something
  that is not a node now rejects at once instead of never settling.
* `meson setup` checks every hard system-library version floor -- libcurl
  8.5; with ns-pango, GLib 2.80, Cairo 1.18, HarfBuzz 8.3, FriBidi 1.0.6
  and fontconfig 2.15; with `-Dgtk=enabled`, GTK 4.14 -- before it
  configures ns-pango, and names each library that is missing or too old
  in one error. On a release older than Ubuntu 24.04 the build used to
  stop inside the ns-pango subproject on whichever floor it met first, as
  a bare GLib version mismatch. The error also points at
  `-Dns-pango=disabled`, which shapes through the system Pango instead.
* The release ships one .deb per supported distro release -- Ubuntu
  24.04 LTS, Ubuntu 26.04 LTS and Debian 13 -- named for the release it is
  for (`nordstjernen_<version>_ubuntu24.04_amd64.deb`,
  `..._ubuntu26.04_...`, `..._debian13_...`). The single .deb was built on
  Debian 13, so it depended on that release's FFmpeg 7.1 packages
  (libavcodec61, libavformat61, libavutil59, libswscale8, libswresample5)
  and on libwebp 1.5, and dpkg refused to install it on Ubuntu 24.04
  (FFmpeg 6.1, libwebp 1.3.2) and Ubuntu 26.04 (FFmpeg 8.0). FFmpeg puts
  its ABI in its package names, so no single package can depend on every
  release's FFmpeg. Each .deb is now built in a container of its own release
  against that release's libraries, then installed there and started
  headless before it is attached to the GitHub release.
  scripts/pack-deb.sh takes the release tag for the file name from
  /etc/os-release (`DEB_DISTRO_TAG` overrides it). (Reported by Danik-a-a.)

1.0.28:
======
* Scrolling no longer waits behind the page's own work. While a page is
  animating, the window asked the renderer for a page tick every frame and
  put those requests ahead of everything else, so the frames that carry the
  wheel movement waited behind them; while the user scrolls it now asks for
  frames, which run the page's work at a lower rate themselves.
* `Map` and `Set` with number keys are fast again. Small integers hashed to a
  handful of buckets, so a `Set` of a few thousand numbers searched long
  chains on every `add`/`has`/`set` (100,000 operations took about 180 ms,
  now about 5 ms).
* Pages with container queries restyle incrementally again: after a small
  DOM change only the affected elements get new styles, instead of all of
  them. Incremental restyle was turned off whenever container sizes were in
  use, which on Google's results page was every relayout; a style write
  followed by a layout read on a 4,800 element container query page takes
  35 ms instead of 45 ms.
* Scrolling stays smooth on pages that react to it. While the user scrolls,
  frames are painted from the current layout and the page's timers, scroll
  events and relayouts run at most every 250 ms (longer when they are slow);
  before, every frame waited for them, and a page that restyles its header
  on scroll, as Google's results page does, dropped to a few frames per
  second. The page sees the final scroll position as soon as the user stops.
* A grid that gets its height from `top` and `bottom` (absolutely positioned,
  no `height`) sizes its `fr` rows from that height; they were 0 px tall, so
  the items collapsed or took their content height (the picture mosaic at
  the top of a Google results page showed one picture and an empty tile).
* Percentages inside `round()`, `mod()`, `rem()` and `abs()` resolve against
  the same basis as a plain percentage. They were resolved against the
  viewport width when the style sheet was parsed, so
  `width: round(nearest, 100%, 1px)` made a box as wide as the window
  whatever its container (Google's results page laid out its header, its
  top cards and its news list too wide, over the right-hand column).
* A column flex container with `min-height` and no `height` is as tall as
  its content again; the minimum was used as the height, so the items were
  shrunk to fit it and the rest of the page was laid out over them
  (DuckDuckGo's comparison page drew its table over the introduction).
  `overflow: clip` on a flex item no longer lets it shrink below its
  content, since it does not make a scroll container.
* Relayouts of pages with container queries are about 17% faster when the
  containers keep their size (measured on a 6,000 element page relaid out
  after each style write): the selector match cache that serves the second
  container pass is no longer filled and thrown away on relayouts that need
  no second pass. It is used again as soon as a relayout needs one.
* The about:start splash shows version 1.0.28.
* Nordstjernen is now dual-licensed: it may be used, modified and
  redistributed under either the Nordstjernen Source License v1.0 or the GNU
  General Public License version 3 or (at the recipient's option) any later
  version (`LicenseRef-NSL-1.0 OR GPL-3.0-or-later`). The GPL text ships as
  `COPYING` in every package and shows at `about:gpl`; the About page and the
  Debian,
  RPM, openSUSE, Alpine, Maven and AppStream metadata declare both licenses.
* Style resolution is faster on pages with attribute selectors: whether an
  attribute's value compares case-insensitively is decided once per selector
  instead of for every element (Speedometer's Complex-DOM suites run about 18%
  faster).
* Scripts with many functions parse faster (about 9% on a 1.2 MB script of
  40,000 small functions): a nested function now shares its script's file
  name instead of looking the URL up again in the atom table.
* Reading any property of a `<form>` no longer rebuilds the list of its
  controls: forms resolve control names before their own members, so every
  `form.action` or `form.q` walked the document for the form's controls. The
  list is now cached until the DOM changes, about three times faster on a
  form with a hundred controls. Changing a control's `name` or `form`
  attribute now also updates `form.elements` and `getElementsByName()`
  collections a page already holds, which kept the old members before.
* Pages with container queries relayout in one pass instead of two when no
  container changed size: the previous relayout's container sizes are used
  for the first cascade and checked against the new layout, and only a
  change in a container's size or position among its siblings runs the second
  pass. Google's results page ran the second pass on 44 of its 45 relayouts.
* Constructed style sheets adopted by a shadow root style it again. The
  engine scopes them like a `<style>` at the end of that shadow root, so
  `:host` works, `innerHTML` set later no longer drops them,
  `adoptedStyleSheets.push()` takes effect, and a frame's adopted sheets no
  longer pile up in the top document (they made every later relayout slower;
  Speedometer's later suites ran several times slower than alone).
* `instanceof` on an interface that extends `Node`, `Element`, `HTMLElement`
  or `Document` is the ordinary prototype chain test: every HTML element was an
  instance of `SVGElement`, `HTMLUnknownElement` and `HTMLMediaElement`, so Vue
  rendered whole apps as SVG elements without `click()` (Speedometer's
  TodoMVC-Vue, TodoMVC-Vue-Complex-DOM and NewsSite-Nuxt failed). MathML
  elements are `MathMLElement`s, an HTML element named with upper-case letters
  through `createElementNS()` is an `HTMLUnknownElement`, and the events the
  engine fires (submit, wheel, keyboard, touch, drag, animation, transition,
  WebSocket close, EventSource, media query change, offline audio completion)
  have their interfaces. Frame realms get their own `customElements`,
  `WindowProperties` and stream objects, and named access on a kept frame
  window follows its navigations.
* A box that sizes itself to its content (flex, inline-block, float) counts a
  child's `calc()` width. Wikipedia's "Checked" review indicator came out
  20 px too narrow, its icon shrank to half width and the text ran into the
  lock icon.
* A grid item that spans a `1fr` row in a grid without a set height grows
  only that row, not the `min-content` rows it also spans. Wikipedia's
  Appearance sidebar spans the title, tab bar and article rows, and pushed
  large blank gaps above and below the Article/Talk tabs.
* A page with many shadow roots no longer crashes the renderer. The cache of
  parsed `<style>` sheets dropped its oldest entries when it grew past 64,
  even sheets the relayout in progress was still using (Speedometer's
  TodoMVC-WebComponents crashed as soon as it added its items).
* A style sheet styles only its own document. The page's rules no longer
  apply to the elements of its frames, and a frame's `<link>` style sheets no
  longer apply to the page.
* `loadedmetadata`, `loadeddata` and `canplay` fire once per video resource
  instead of after every layout, and `progress` fires only when the buffered
  range grows. YouTube got them several times a second and ran its player
  handlers for each one.
* A `<video>` that switches to a new source stops getting events from the old
  one. After a YouTube ad the old stream kept sending its buffered range,
  position and `ended` to the element, so the player saw the video stall,
  stopped at 0:00 and reloaded it at 144p.
* A page that registers one custom property with `@property` no longer
  makes every element that sets its own custom properties copy all the
  inherited ones. YouTube registers one and carries 1361 variables, so each
  forced layout on the watch page took 444 ms; it now takes 56 ms.
* On macOS the sandboxed renderer can create its profile directories when
  their parents do not exist yet, so history and IndexedDB work on a fresh
  profile (before, every `indexedDB.open()` failed with `UnknownError`).
* The fetcher looks for a bundled CA certificate file next to the browser
  through the executable path the app resolved at startup, instead of
  resolving that path a second time with its own copy of the code.
* The built-in pages share one modern style with light and dark colours.
  about:start is a new-tab page with the Nordstjernen mark, a large search
  field that also opens typed addresses, and shortcuts to History,
  Settings, About and nordstjernen.org; the release splash moves to the
  top of about:nordstjernen. about:settings has a section list, a short
  description under each option and switches that save as soon as they
  change. about:history groups visits by day and has a filter box, error
  pages use drawn icons instead of emoji, and the license pages match.
* The browser window has a new, flatter look that follows the light or
  dark desktop theme. The old toolbar stayed light with black text on a
  dark desktop, and the active tab drew white text on a near-white tab.
  Tabs now sit in the title bar at full width, and the selected tab joins
  the toolbar below it. The toolbar has round icon buttons drawn for
  Nordstjernen (Back, Forward, Reload, Home, Bookmarks, Downloads, Menu),
  Reload turns into Stop while a page loads, and each tab shows a spinner
  while its page loads, so the address bar no longer jumps when loading
  starts. The address bar is a rounded field with a lock or warning icon,
  the Nordstjernen mark on built-in pages and a star that bookmarks the
  page. Private tabs and the toolbar above them are tinted purple, the zoom
  level is a pill next to the address, and the find bar, status bubble and
  window buttons are rounded to match. Print stays in the menu and on
  Ctrl+P, and tabs shrink when many are open.
* Switching tabs updates the tab strip, the address bar, the window title
  and the Back and Forward buttons for the tab you switch to. The shell
  read the current tab before GTK had changed it, so after a click on a
  tab, Ctrl+Tab or Ctrl+Page Down these kept showing the tab you left.
* Content too wide for a centred line starts at the line's start and
  overflows the end edge, as CSS Text says, instead of being centred with its
  start cut off. reCAPTCHA's image challenge showed every tile one column off
  and the last column empty; it can now be solved.
* The IndexedDB interfaces (`IDBFactory`, `IDBDatabase`, `IDBObjectStore`,
  `IDBIndex`, `IDBCursor`, `IDBKeyRange`, `IDBRequest`, `IDBTransaction`,
  `IDBVersionChangeEvent` and the rest) have the shape of other browsers: their
  attributes are getters on the prototypes, their state is no longer kept in
  `_records`, `_store` and `_meta` members, `IDBRequest`, `IDBDatabase` and
  `IDBTransaction` inherit `EventTarget`, `IDBVersionChangeEvent` is an
  `Event`, and `objectStoreNames` is a `DOMStringList`. A transaction no
  longer stays open forever when a request is issued from a promise callback
  after the last one finished (idb-style wrappers never saw `complete`), a
  request's `result` throws until it is done, errors bubble from the request to
  the transaction and the database and abort the transaction unless cancelled,
  `cursor.continue(key)` lands on the key, `cursor.update()` works on stores
  with a key path, and `getAll()` takes an options dictionary.
* `MediaSource`, `SourceBuffer` and `SourceBufferList` keep their state out of
  sight, inherit `EventTarget`'s listener methods instead of carrying copies,
  and lose `appendBufferAsync()`, `removeAsync()`, `item()`, `audioTracks`,
  `videoTracks` and `textTracks`, which other browsers do not have; `handle`
  exists only in dedicated workers. Missing or empty arguments throw `TypeError`
  and an invalid `SourceBuffer.mode` is ignored, as in other browsers.
* `Cache` and `CacheStorage` are real interfaces (also in workers) whose
  operations reject for a wrong receiver or missing arguments. `ignoreSearch`
  now applies to `delete()` and `matchAll()`, `keys()` takes a request,
  `caches.match()` takes `cacheName`, and a cached response keeps its own `url`.
* `Observable` follows the current specification, and `Subscriber` exists (also
  in workers): `subscribe()` returns nothing, the subscribe callback gets a
  `Subscriber` with `active`, `signal` and `addTeardown()`, concurrent
  subscriptions to one Observable share one producer, and the operators are
  enumerable methods of the standard length.
* A document, a text node, a comment or a document fragment no longer
  has the members of an element. The element member table was installed
  on the `Node`, `Document`, `HTMLDocument` and `DocumentFragment`
  prototypes as well, so `document.click`, `document.style`,
  `document.tagName` and hundreds more existed and `Node.prototype` had
  519 members (47 in other browsers). Each of these prototypes now holds
  the members its interface defines; `CharacterData`, `Text`,
  `DocumentType` and `ShadowRoot` get the ones (`appendData()`,
  `splitText()`, `remove()`, `innerHTML` and so on) they only reached
  through `Node.prototype`, and `EventTarget.prototype`'s listener
  methods work on any node. Elements get the same treatment: what an
  HTML element interface defines (`value`, `href`, `checked`, `rows`,
  `play()`...) is on that interface's prototype and what every HTML
  element has (`style`, `click()`, `focus()`, `title`...) on
  `HTMLElement.prototype`, so a `<div>` no longer has `href` or
  `checked` and an SVG element no longer has `click()`;
  `Element.prototype` holds Element's own members.
* A redirect turns a request into a `GET` only where the Fetch standard
  says so (a `POST` on 301 and 302, anything but `GET` and `HEAD` on 303),
  and the redirected `GET` drops the request's `Content-Type` and the
  other headers that described its body. A `HEAD` request stayed a
  `HEAD` only on 307 and 308, and a `PUT` became a `GET` on 301 and 302;
  a `POST` turned `GET` still sent its `Content-Type`.
* A `POST` without a body (`XMLHttpRequest.send()` or `send(null)`, an
  empty `fetch()`) goes out with `Content-Length: 0`. libcurl read such a
  body from the renderer's standard input and sent it chunked; a server
  that does not take chunked requests then read the end of that body as
  the start of the next request on the connection and answered it with
  an error, so the next request on a kept-alive connection failed.
* `XMLHttpRequest` sends the `Content-Type` its body calls for: a string
  as `text/plain;charset=UTF-8`, a `Blob` as its own type and an
  `ArrayBuffer` or untyped `Blob` without one, instead of
  `application/x-www-form-urlencoded` for all of them. An author
  `Content-Type` on a string body has its charset changed to UTF-8, and
  a header set to an empty value is sent with an empty value instead of
  being dropped. Requests from scripts no longer get libcurl's form type
  when they have none.
* `SharedArrayBuffer` is no longer on the global object of pages,
  frames and workers. The HTML standard exposes it only to documents and
  workers that are cross-origin isolated, which no document here is
  (`crossOriginIsolated` is always false), and other browsers hide it the
  same way.
* `prepend()` with the parent's first child no longer hangs the page. The
  child was inserted before itself and became its own next sibling, so
  the next walk over the document never ended; example.com's new script
  does this, and loading it hung the renderer.
* Events the browser fires (messages from frames, workers, ports and
  broadcast channels, `XMLHttpRequest` progress, `load` and the others)
  carry a `timeStamp`, as in other browsers; it was `undefined`. Events
  at a port, worker, request or channel are at their target while their
  listeners run (`eventPhase` is 2 and `composedPath()` returns the
  target) and have no phase or current target afterwards. Messages and
  errors from a worker are trusted (`isTrusted` was false), and
  `XMLHttpRequest` progress events are `ProgressEvent`s.
* A frame without a source or with `srcdoc` shows `about:blank` or
  `about:srcdoc` as its `location.href`, `document.URL` and
  `document.location`, as in other browsers, and keeps the base URL and
  origin of the document that holds it. These frames showed the holding
  page's URL. A frame's initial `about:blank` document now reads as
  complete and same-origin with its creator from the start.
* A same-origin frame no longer sees the page's own global variables and
  functions as its own. A frame's window started with a copy of every
  property of the page's window, so a script in the frame found the
  page's `var` declarations, functions and `window.x` values (reCAPTCHA's
  frame found the page's `grecaptcha` configuration); it now gets only
  the names the platform defines.
* An asynchronous `XMLHttpRequest` a frame sends to its own origin works
  when that origin differs from the page's. The response was checked
  against whichever document the event loop was in when it arrived,
  usually the page, so it failed with status 0; synchronous requests and
  `fetch()` were not affected.
* The canvas, WebGL and geometry objects have the shape their interfaces
  define. A 2D context carried its attributes, its methods and the
  engine's bookkeeping as own properties, a gradient its stops and
  `addColorStop`, an `ImageData` or a `TextMetrics` its values, an
  `OffscreenCanvas` was an `HTMLCanvasElement`, a WebGL context carried
  about 400 members and writable constants, a `DOMRect` and a `DOMMatrix`
  their numbers, and `OffscreenCanvasRenderingContext2D`, `CanvasGradient`,
  `CanvasPattern`, `ImageBitmap`, `DOMQuad` and the WebGL object
  interfaces did not exist. `CanvasRenderingContext2D`,
  `OffscreenCanvasRenderingContext2D`, `CanvasGradient`, `CanvasPattern`,
  `ImageData`, `ImageBitmap`, `TextMetrics`, `Path2D`, `OffscreenCanvas`,
  `WebGLRenderingContext`, `WebGL2RenderingContext`, `WebGLBuffer` and the
  other WebGL objects, `DOMRect`, `DOMPoint`, `DOMQuad` and `DOMMatrix`
  (and their read-only bases) are classes with their attributes and
  methods on the prototypes, the constants on the interface and its
  prototype as read-only, WebIDL's argument counts and lengths, and a
  wrong receiver or too few arguments throwing `TypeError`. The objects
  are made in the realm of their canvas, so a canvas in an iframe gives
  the iframe's objects.
* `canvas.getContext('2d')` returns the same context each time, `null`
  once the canvas has another kind of context, and a resized canvas has a
  fresh context state. The context's attributes validate as the HTML
  standard says: an invalid value is ignored, `fillStyle`, `strokeStyle`
  and `shadowColor` read back as `#rrggbb` or `rgba(r, g, b, a)`, `font`
  reads back in pixels without a line height, and `color(srgb ...)` and
  `color(display-p3 ...)` colors parse. `new ImageData()` works, `new
  OffscreenCanvas()` is an `EventTarget` that resizes and converts to a
  `Blob`, `CanvasPattern.setTransform()` exists, and `createImageData()`
  and `getImageData()` throw `IndexSizeError` for an empty region.
* `OffscreenCanvas` and its context, `ImageData`, `ImageBitmap`, `Path2D`,
  `createImageBitmap()`, `DOMRect`, `DOMPoint`, `DOMQuad` and `DOMMatrix`
  exist in workers, where an `OffscreenCanvas` draws. `structuredClone()`,
  `postMessage()` and worker messages carry `ImageData`, `ImageBitmap` and
  the geometry objects; the other canvas objects throw `DataCloneError`.
* WebGL: `getAttachedShaders()`, `getIndexedParameter()`,
  `getSamplerParameter()`, `getTransformFeedbackVarying()`,
  `getUniformIndices()`, `invalidateSubFramebuffer()` and
  `drawingBufferStorage()` exist, `stencilFuncSeparate()`,
  `stencilOpSeparate()`, `stencilMaskSeparate()` and `sampleCoverage()`
  call GL instead of doing nothing, `copyTexImage2D()` and
  `copyTexSubImage2D()` work in WebGL 1, `drawingBufferWidth` follows a
  resize, the stencil masks read back unsigned and `getContextAttributes()`
  lists its members in dictionary order.
* CI no longer runs CodeQL: the `codeql` workflow, its configuration and
  the README badge are gone. The Semgrep badge is gone too.

1.0.27:
======
* The about:start splash shows version 1.0.27.
* The default search engine is DuckDuckGo (`https://duckduckgo.com/`)
  instead of DuckDuckGo Lite, for the address bar, the about:start search
  box and the Android app. A saved configuration still holding the old
  Lite default moves to the new one; other choices are kept.
* A CSS value with thousands of nested parentheses or functions, in an
  `@property` `initial-value` or in `CSS.registerProperty()`, no longer
  crashes the renderer. Values nested deeper than 128 levels are
  invalid.
* An SVG with thousands of nested `<g>` elements, as an `<img>` or
  inline, no longer crashes the renderer. Rendering stops descending
  after 256 nested elements.
* A page nested tens of thousands of elements deep no longer crashes the
  renderer. Font-usage collection, video discovery, container-unit
  detection, animated-value propagation and iframe cleanup walked the
  tree recursively and ran out of stack around 50,000 levels (a plain
  run of `<div>` or `<li>` was enough); they now walk it in a loop.
* The desktop browser now records visited pages in History. The shell
  recorded each page title into a history database it never opened, so
  in the default multi-process mode `about:history` stayed empty. A
  `--private` launch still records nothing.
* A link opened in a new tab from a private tab (middle-click,
  Ctrl+click or "Open in new tab") opens in a private tab. It opened in
  a normal tab, so its cookies, cache and storage were written to the
  profile on disk and its address was saved in the session file.
* The shell checks every `open` and `reload` command a renderer sends to
  the video helper, as it already did for the audio helper: only a
  stream file under `~/.cache/nordstjernen/msvideo/` is passed on. A
  renderer could make the unsandboxed video helper open any local file
  or URL. Both checks now split a command on spaces and tabs the way the
  helpers do, so a tab after `open` no longer skips the audio check, and
  both helpers open media with FFmpeg's `file` protocol only.
* Each published release gets a Debian/Ubuntu `.deb`, a portable Linux
  x86_64 zip and a `SHA256SUMS` file attached by a new `release`
  workflow. The packages are built and checked with the same script as
  the nightly builds, which installs the `.deb` and runs it headless
  before anything is uploaded.
* A connection that fails to one port of a host no longer makes
  requests to the host's other ports fail for two minutes: recent
  connection failures are remembered per origin (scheme, host and port)
  instead of per host.
* `performance.getEntriesByType('resource')` lists the document's
  scripts, stylesheets, frames and images along with `fetch()` and
  `XMLHttpRequest` requests, as `PerformanceResourceTiming` entries with
  the timings the network layer measured (DNS lookup, connection, TLS,
  request and response), the connection's protocol in `nextHopProtocol`,
  the real `responseStatus`, transfer and body sizes, and
  `renderBlockingStatus`. A cross-origin resource without a
  `Timing-Allow-Origin` header naming the page keeps only its start and
  end time, and a no-CORS cross-origin response shows status 0, as in
  other browsers. Only `fetch()`, `XMLHttpRequest` and script-made images
  were listed before, with every phase at the start or the end of the
  request, `nextHopProtocol` always `"h2"` and `responseStatus` always
  200. A second image with the same URL comes from memory and gets no
  entry, nor does a frame whose response is a download, and
  `PerformanceObserver.supportedEntryTypes` is in alphabetical order.
* Each document has its own performance timeline. A frame's
  `performance` listed the page's entries and marks and its
  `performance.mark()` added to the page's; now marks, measures and
  resource entries stay with the document that made them, a
  PerformanceObserver sees the entries of the document its callback
  comes from, and `clearResourceTimings()` clears resource entries
  instead of doing nothing.
* Scripts inserted with `append()`, `prepend()`, `before()`, `after()`,
  `replaceWith()` or `replaceChildren()` run, as they do with
  `appendChild()`. They never ran, so `document.head.append(script)`
  loaded nothing and Svelte 5 components lost the scripts in their
  `<svelte:head>` (Stack Overflow's Google sign-in among them).
  Stylesheet links and `srcdoc` frames these methods insert load now
  too. Custom
  elements these methods insert or move get `connectedCallback` and
  `disconnectedCallback` before the method returns, moving a node out of
  another parent produces its MutationObserver removal record and
  updates NodeIterators, and for every insertion method scripts run
  before custom element callbacks, as in other browsers.
* Images in the page's own markup fire `load` and `error` events, and
  the window's `load` event waits for them, as in other browsers. A
  broken or missing image could finish without an `error` event and
  still read as incomplete when the page's `load` event fired.
* Dedicated workers follow the HTML standard more closely. Messages to
  and from workers use structured cloning, so `Error` objects (with
  `cause`), `DOMException`, `Blob` and `File`, non-index array
  properties, shared references and cycles arrive intact, functions and
  symbols throw `DataCloneError`, and a transferred `MessagePort` can be
  sent back to where its other end lives. `new Worker()` accepts `data:`
  URLs (which run with an opaque origin), resolves URLs against the
  document's base URL, throws `SyntaxError` only for a URL that does not
  parse and otherwise reports failures through an `error` event.
  Uncaught worker errors reach `self.onerror`, then the `Worker`'s
  `onerror`, then the page's `window.onerror`, unless one of them
  cancels it; a worker keeps running after one, and `terminate()` drops
  messages the worker had already sent.
* `document.write` runs the scripts it writes; they used to be skipped.
  A write whose markup closes everything it opens is inserted right away,
  so the written elements exist when `write()` returns and a written
  inline script runs inside the call, as in other browsers. A written
  external script runs before the rest of the page is parsed.
* Scripts run against the part of the page parsed so far, as in other
  browsers: a script in `<head>` sees `document.body` as `null`, a
  script is the last `<script>` in the document while it runs, elements
  further down cannot be found yet, and the rest of the page is inserted
  after the script, with the MutationObserver records parser insertions
  produce. The whole page used to be visible to every script.
* Shadow roots behave as document fragments: nodes directly inside one
  have a `null` `parentElement`, the root's `nodeName` is
  `#document-fragment`, it is not `instanceof Element`, and `closest()`,
  `contains()` and `compareDocumentPosition()` stop at the shadow
  boundary. Document-wide queries such as `getElementById` and
  `querySelector` no longer return elements inside shadow trees, which
  they did once a script had looked those elements up inside the shadow
  root.
* A frame starts with its own `onload`, `onclick` and other window event
  handlers set to `null`. It used to start with copies of its parent's,
  so the page's `window.onload` could run again for the frame.
* Nested frames know their place: a frame inside a frame has the middle
  frame as its `parent`, so `parent.frames`, `parent.document` and
  `parent.name` refer to it, while `top` stays the page. `parent.location`
  and `top.location` read in a frame give that window's URL instead of
  the frame's own, setting `parent.location.hash` fires `hashchange` at
  the page, and a frame's `document.referrer` is the URL of the document
  holding it, cut down by the referrer policy as in other browsers.
* Focus follows the HTML focus update steps. `blur` and `focusout` run
  while no element has focus, `relatedTarget` names the other element,
  and the windows get `blur` and `focus` when focus moves between a page
  and its frames, by script or by a click. `document.activeElement` is
  the iframe, not the element inside it, when a frame has focus, so a
  page can no longer see which element of a cross-origin frame is
  focused. `document.hasFocus()` is true only for the focused document
  and the documents containing it, and `focus()` does nothing on an
  element that cannot take focus or is not in the document. Clicking
  plain content inside a frame focuses the frame's document, as in other
  browsers, instead of the iframe element around it.
* Events the browser fires carry the flags other browsers give them:
  `focus`, `blur`, `readystatechange`, element `scroll` and media events
  no longer bubble, and `DOMContentLoaded`, `input`, `change`, `scroll`
  and `focusin`/`focusout` can no longer be cancelled. `invalid` can be.
* Window events look as they do in other browsers: `load` reaches only
  window listeners, with the document as its target; `hashchange` and
  `popstate` are fired at the window and do not bubble; `pageshow` and
  `pagehide` have the document as their target; `window.onload`,
  `window.onmessage` and the other window handlers see `eventPhase` and
  `currentTarget`; and `<body onload>`-style handlers run with the window
  as `this`. Scrolling the page fires one `scroll` event instead of two,
  and `resize` is fired at the window only.
* Transferring a `MessagePort` moves it: the receiver gets a new port
  object, references to the port inside the message point to that new
  port, and the sender's port stops sending and receiving. Messages
  already queued for the port go with it. Transferring a port twice,
  transferring the port that sends the message, or listing a port twice
  throws `DataCloneError`, and a message that fails to clone leaves its
  ports in place. `window.postMessage` transfers its ports even when the
  target origin does not match, as in other browsers.
* A frame's document no longer shows through its iframe element:
  `textContent`, `innerHTML`, `outerHTML`, `getHTML()`, `XMLSerializer`,
  `TreeWalker`, `hasChildNodes()` and `cloneNode(true)` treat the iframe as
  having only its fallback content, as `childNodes` already did. They used
  to include the frame's text and markup, even for a cross-origin frame.
* Deep recursion in a worker throws `RangeError` instead of crashing the
  browser: the worker's JavaScript stack limit now fits its thread's stack.
* Message ports work across frames: a frame that receives a transferred
  `MessagePort` gets its message events, `data` and `ports` in its own
  realm, so arrays, dates and objects pass `instanceof` checks there,
  `addEventListener` on a port accepts `{handleEvent}` objects, and the
  handlers run against the frame's document. Exceptions thrown by port
  handlers and by window `on<event>` handlers now reach `onerror` and
  `error` listeners instead of being dropped.
* Events inside a frame reach that frame's window: window listeners and
  `window.onclick`-style handlers see clicks, pointer and key events,
  `DOMContentLoaded` and bubbling custom events, and a frame's `load`
  event fires once with the document as its target.
* When the browser dispatches an event, such as a user click or a port
  message, microtasks queued by one listener run before the next
  listener, as in other browsers.
* The window keeps being ticked while a `requestIdleCallback`, a posted
  message or a script-started image load is waiting, so they no longer
  stall until an unrelated timer fires.
* `window.postMessage` throws `SyntaxError` for an unparseable target
  origin and defaults to `"/"` when none is given; messages to and from a
  frame sandboxed without `allow-same-origin` use the opaque origin
  `"null"`; message events target the receiving window and carry a
  frozen `ports` array from the receiving realm.
* Aliased built-ins keep their spec names (`String.prototype.trimLeft`
  is the function named `trimStart`), and `Function.prototype.name` is
  empty again.
* `postMessage` and `MessagePort` messages are delivered as tasks, after
  the sender's microtasks, as in other browsers. They ran as microtasks,
  so a message arrived before promise callbacks queued ahead of it, and a
  handler that posted back to itself kept `setTimeout` callbacks from
  ever running.
* A frame's `WindowProxy` stays the same object across its first
  navigation. A `contentWindow` read while an iframe still showed its
  initial `about:blank` now reaches the document that loads into it:
  same-origin frames reuse the initial window, as the HTML spec
  requires, and messages posted through the early reference to a
  cross-origin frame are delivered. The link between a frame's outer
  window and its realm global moved out of JavaScript-visible properties,
  which had let a cross-origin frame reach its embedder's window.
* Structured data sent between windows, frames and `MessageChannel`
  ports arrives as objects of the receiving realm: `e.data instanceof
  Uint8Array`, `Map`, `Date`, `Array` and `Object` hold in the receiver,
  as in other browsers. Messages crossing a frame boundary carried the
  sender's objects, and on ports `Map`, `Set`, `Date`, `RegExp`,
  `DataView` and boxed primitives degraded to plain objects.
* Frames have their own document lifecycle and geometry. Each frame's
  `document.readyState` runs `loading` -> `interactive` -> `complete`
  with `readystatechange` at each step, instead of reporting the top
  page's state (usually already `complete`). `innerWidth`/`innerHeight`
  in a frame are the frame's size, not the top window's, element rects
  are measured from the frame's content box rather than its border box,
  and `document.elementFromPoint` in a frame hit-tests that frame.
* A message from a cross-origin frame has the frame's WindowProxy as
  `event.source`, the same object as `iframe.contentWindow` and
  `frames[i]`, so pages can tell which frame spoke. It was a different
  wrapper, so `e.source === iframe.contentWindow` was false.
* A `Response` or `Request` built from a string keeps that string as its
  body. `new Response('{"a":1}').json()` rejected with a `SyntaxError`
  because `text()` saw an empty body, and `fetch(new Request(url,
  {method: 'POST', body: 'x'}))` sent nothing.
* Rounded solid borders whose sides differ in color, or have some sides
  transparent, follow the corner radius. Each side was stroked as a
  straight line, so a `border-radius` ring with two transparent sides,
  such as the reCAPTCHA checkbox spinner, drew as a right angle.
* Events carry the interface their type implies: messages from windows,
  `MessageChannel` ports and workers are `MessageEvent`s, and `error`,
  `hashchange`, `popstate`, `storage`, `pageshow`/`pagehide` and promise
  rejection events get their own interfaces. Port messages were plain
  objects. `isTrusted` lives on each event, not on `Event.prototype`, so
  objects deriving from `Event.prototype` can define their own, as in
  other browsers. Assigning to a getter-only property now names it in
  the `TypeError`.
* Page scripts enumerating the global object (`Object.keys(window)`,
  `Object.getOwnPropertyNames`, `for...in`) no longer see the engine's
  own `__nd`/`__ns`/`__js` helper properties, which no other browser
  exposes. The engine's own code still reaches them by name.
* Objects the engine hands to pages inherit from their WebIDL interface
  and report its name: `new FileReader() instanceof FileReader`,
  `Object.prototype.toString.call(localStorage)` is `[object Storage]`,
  and canvas contexts, `TextMetrics`, `ImageData`, `MediaQueryList`,
  `FontFaceSet`, `location`, `screen` and the `navigator` sub-objects
  follow suit. `Location`, `Screen`, `BarProp`, `CustomElementRegistry`
  and the other interfaces these belong to now exist as globals.
* Functions the engine implements in JavaScript print as native code,
  `function animate() { [native code] }`, like every other built-in.
  434 of them printed their JavaScript source and many carried internal
  names (`elementAnimate`, `value`), which no browser does. Page scripts,
  inline handlers and `new Function` keep their source.
* Inside a frame, `window`, `location` and `history` report themselves
  as `[object Window]`, `[object Location]` and `[object History]`, and
  `history instanceof History` holds, as on the top-level page. The
  frame's global still carried QuickJS's `global` tag.
* A worker's `navigator` matches the page's: `appVersion` follows the
  user agent instead of a fixed Linux string, and `platform`, `product`
  and `deviceMemory` are present. `performance.getEntries*` return empty
  lists in workers instead of throwing. A frame's document has `domain`,
  `timeline`, `pictureInPictureEnabled`, `adoptedStyleSheets`,
  `xmlEncoding` and `xmlStandalone` like the top-level document.
* Dedicated workers have `Intl` and `crossOriginIsolated`. A worker that
  read its time zone or formatted a number threw `ReferenceError`, and
  since worker errors do not reach the page, the page waited forever.
* Numbers the engine formats keep a `.` decimal point under locales that
  use a comma, such as Turkish or Norwegian. `--single-process` runs the
  engine inside the GTK shell, whose startup applies the OS locale, so
  `Accept-Language` went out as `tr-TR,tr;q=0,9`, an invalid header.
* `window.postMessage(message, [port])` with an array as the second
  argument follows the `(message, options)` overload, as WebIDL overload
  resolution requires: the array is read as an options dictionary, so
  nothing is transferred. It was taken as a transfer list, so a library
  that posts `postMessage(token, [channel.port2])` from code shared with
  workers handed its own port to every `message` listener on the page,
  and a listener waiting for a port from another frame accepted that one
  instead. Any second argument that is neither an object nor
  `undefined`/`null` is the target origin, and `postMessage()` with no
  arguments throws `TypeError`.
* The Android app builds with the current toolchain: Android Gradle
  plugin 9.4 with its built-in Kotlin, Gradle 9.8, compileSdk 37
  (Android 17) with build-tools 37, CMake 4.1.2 and the current AndroidX
  libraries. targetSdk stays 36. Native libraries are still stored
  compressed and extracted at install, now requested from the build script
  (packaging.jniLibs.useLegacyPackaging) because AGP 9 rejects
  android:extractNativeLibs in the manifest.
* Nordstjernen can run on Fabrice Bellard's original QuickJS as well as the
  in-tree quickjs-ng fork, chosen in meson with `-Dquickjs=quickjs` or
  `-Dquickjs=quickjs-ng` (the default). The original engine is fetched at
  configure time through `subprojects/quickjs.wrap`, pinned to its
  2026-06-04 release, and is never vendored. The same binding runs on both:
  `src/ns_quickjs.h` maps the quickjs-ng API onto the original's, and the
  original keeps its own bytecode cache. On the original engine, named
  access into another frame's window, a view taken on an imported
  WebAssembly memory before instantiation, and the fork's language
  compatibility changes (`RegExp.$1`, `Function.prototype.caller`) behave
  as stock QuickJS does; `docs/quickjs.md` lists the differences.
* A module script that imports other modules runs again after the page
  has created an event, posted a message, opened IndexedDB or fetched
  something. Native code that built those objects assigned `isTrusted`
  over the read-only accessor on `Event.prototype`, and a fetched
  response's `body` over the read-only `Response.prototype.body`, ignoring
  the failure; quickjs-ng kept the error pending and reported it from the
  next module evaluation as `TypeError: no setter for property`, so the
  whole module was lost. Each page load also left two such errors behind
  from start-up: `Event.prototype` was being made its own prototype, and
  `new URL()` built its `searchParams` before `URLSearchParams` existed.
  Trusted events keep `isTrusted` true through the accessor.
* `new Response(body)` and `new Request(url, { body })` keep a string body
  again. The constructors assigned it over the read-only
  `Response.prototype.body` accessor, so the text never reached the body,
  and `text()`, `json()` and `clone()` returned an empty body,
  `new Response(null).body` was a stream instead of `null`, and reading
  the stream failed. The raw body is now defined on the object and
  replaced by the buffered body once it is read, as the GPL edition does.
* On the original QuickJS, `Array.prototype.sort` calls the comparator for
  identical values, as the fork and every other engine do, through one
  patch applied to the fetched source
  (`subprojects/packagefiles/quickjs-sort-calls-comparator.patch`).
  Without it jQuery 4's `uniqueSort` kept duplicates, so `$(a).add(a)` and
  `.closest()` returned the same element twice. The adapter also pads
  short argument lists to `JS_NewTypedArray`, whose original constructor
  reads three arguments whatever `argc` says, gives `JS_EvalThis2` the
  quickjs-ng default file name when none is passed, and refuses a
  resizable external `ArrayBuffer` instead of quietly making it fixed.
* `window[i]` and `frames[i]` return the WindowProxy of the i-th child
  frame, and `window[name]` returns the frame whose `name` attribute
  matches, as the HTML named-access rules specify. Indexed access always
  gave `undefined`, and from inside a frame `parent.frames` counted the
  frames of the calling document instead of the parent's, so sibling
  frames could not reach each other to `postMessage`. Named and indexed
  access resolves in the document of the window being read, so a frame's
  `window.foo` no longer finds an element in its parent. A cross-origin
  parent now exposes its child frames by index and name too, each behind
  the same cross-origin WindowProxy, while every other property still
  throws `SecurityError`.
* Inline event-handler content attributes inside a frame, such as
  `<body onload="...">`, are compiled and run in that frame's realm. They
  ran in the top-level page's realm, so they could not see functions
  declared by the frame's own scripts and failed with `ReferenceError`,
  and a frame without scripts ran its handlers with the parent's document.
  An `<iframe onload="...">` attribute runs in the page that holds the
  iframe, not inside the frame.
* A frame's `window.name` starts as its `<iframe name>`, and a same-origin
  frame's `window.frameElement` is its `<iframe>`. Both were empty, so a
  frame could not find itself in `parent.frames`.
* `postMessage` into a same-origin frame reports the caller as
  `event.source`. It reported the receiving frame itself, so replying to
  `event.source` sent the answer back into the frame instead of to its
  parent. A message from another origin hands the frame a cross-origin
  WindowProxy as `event.source` rather than the sender's own window.
* The in-tree HTML parser, lexbor, is refreshed to upstream master
  (327a8b6). It fixes memory corruption when a pooled allocation shrinks,
  an out-of-bounds write in `CharacterData.replaceData()`, and
  uninitialized memory in IDNA host processing. URLs parse more exactly:
  `.` and `..` path segments no longer swallow the `?` or `#` after them
  or miscount the path (`/a/b/../../../c/é/../../x` is `/x`), `//./c`
  keeps its empty segment, a username may contain `@`, and spaces at the
  end of an opaque path such as `sc:a ?q` are encoded. A `<form>` inside
  a template's `innerHTML` is parsed as in the rest of the template.
* `align-content` works on block containers, as CSS Box Alignment
  specifies: `center`, `end` and their `safe`/`unsafe` forms move the
  content of a block with a fixed height. It only worked in flex and grid
  containers, so a vertically centered block kept its text at the top.
* A block-level `<textarea>` with a CSS height is sized by that height.
  Its text run was sized as the whole control, padding included, so a
  single-row field overflowed its own content box: it drew a scrollbar
  and reported a `scrollHeight` 20px too tall, which auto-growing chat
  inputs copied into their height.
* A focused, empty `<textarea>` keeps showing its placeholder, with the
  caret in front of it, as `<input>` already did. Placeholder text is no
  longer spell-checked.
* Web fonts whose files carry a family name other than the `@font-face`
  family are registered under the CSS family with each file's own
  weight. A family split over Regular, Medium and Bold files used to be
  aliased to whichever file loaded first, so normal text could render
  bold.
* Nordstjernen builds against GLib 2.90. Its `g_new()`/`g_renew()`
  macros now declare a local named `_n`, which the CSS selector matcher
  shadowed, so the Windows (MSYS2) build failed under `--werror`.
* The macOS CI smoke test of the bundled app accepts the redesigned
  example.com page, which no longer carries the "Example Domain"
  heading the test looked for, so every macOS run failed after a
  successful build.
* YouTube and other MSE players play video again.
  `SourceBuffer.appendBuffer()` still called a helper that the Blob
  rewrite removed, so every append threw `ReferenceError` and no media
  byte reached the decoder: YouTube showed "An error occurred". It now
  copies the `ArrayBuffer` or view it is given and throws `TypeError`
  for anything else, before the state checks, as WebIDL requires.
* `animation` and `transition` set to a CSS-wide keyword (`inherit`,
  `initial`, `unset`, `revert`, `revert-layer`) give that keyword to
  every longhand. The shorthand expansion read the keyword as an
  animation list, which crashed the renderer on pages such as YouTube
  and made `animation: inherit` compute to `none`.

1.0.26:
======
* Grids with more than 24 rows lay out fully. Auto-placement stopped at
  row 24 and piled every later item onto it.
* Grids that use `grid-template-areas` are laid out by the full grid
  algorithm. They went through a reduced code path that gave `fr` rows no
  share of a fixed container height (a header / `1fr` / footer page left
  the footer under the header), sized the columns the areas added as `1fr`
  instead of by `grid-auto-columns`, and ignored `align-content`,
  `align-items` and `grid-auto-rows`. Area names also work as line names,
  so `grid-row: main` places an item on a named area.
* `fr` rows grow to fill a container's `min-height`, so the `min-height:
  100vh; grid-template-rows: auto 1fr auto` page layout keeps its footer
  at the bottom.
* A grid row with a fixed size keeps it: content taller than a `20px` row
  overflows instead of pushing later rows down. Items given both a row and
  a column claim their cell before auto-placed items flow in, instead of
  landing on top of one.
* Grid track sizing follows the specification more closely: an item
  spanning several `auto` or content-sized columns widens them instead of
  overflowing; `fit-content()` tracks shrink to their content;
  `minmax(<length>, 1fr)` columns no longer push the grid wider than its
  container; `repeat(auto-fill / auto-fit)` counts repetitions in the
  space the other tracks leave and now works for rows too, empty
  `auto-fit` rows collapse, and line names inside the repetition repeat
  with it; columns created past the explicit grid are sized from
  `grid-auto-columns`.
* `grid`, `grid-template`, `grid-row`, `grid-column`, `grid-area` and
  their longhands follow their grammar: invalid values such as
  `grid-template: 10px` or `grid-row-start: 0` are dropped instead of
  partly applied, omitted parts are reset, rows written without a size in
  the template form are `auto`, line and area names keep their case, and
  `element.style` and `getComputedStyle()` read the shorthands back in
  shortest form. Computed track lists keep `repeat()`, `minmax()`,
  `fit-content()` and subgrid line names.
* `self-start` and `self-end` on a grid item use the item's own writing
  mode.
* `sibling-index()` and `sibling-count()` in a container size query
  resolve against the container element.
* Popovers follow the HTML standard. `showPopover()` left the element
  hidden until something else restyled the page, opening one auto popover
  never closed another, nothing threw for elements without a `popover`
  attribute or for disconnected ones, `toggle` fired synchronously as a
  plain event, and a `popovertarget` submit button inside a form toggled
  the popover instead of submitting. Popovers now use the standard auto
  and hint stacks, fire a cancelable `beforetoggle` and a queued
  `ToggleEvent` carrying `source`, close when the user clicks outside or
  presses Escape, hide when removed or retyped, and get the standard
  centred fixed box. The `popover`, `popoverTargetAction`,
  `popoverTargetElement`, `command` and `commandForElement` properties
  reflect their attributes, and `commandfor`/`command` buttons work: show,
  hide and toggle-popover, show-modal, close, request-close, and custom
  `--` commands through `CommandEvent`.
* `<dialog>` follows the HTML show and close steps: `show()`,
  `showModal()` and closing fire `beforetoggle` and a queued `toggle`, and
  the `close` event is queued; `close()` on a closed dialog no longer
  changes `returnValue`; `show()` on an open modal dialog throws, as does
  `showModal()` on a dialog outside the active document; modal dialogs
  stack in the order they were opened, so the last one opened is drawn on
  top and stays interactive, and `:modal` matches every open modal dialog;
  focus returns to the element focused before the dialog opened;
  `requestClose()`, Escape and `closedby="any"` light dismiss go through a
  close watcher that honours `closedby`, and cancel can no longer re-enter
  itself.
* Light dismiss of popovers and dialogs runs before the pointer event
  reaches the page, so `beforetoggle` arrives before the page's
  `pointerup` listeners, as the standard orders it.
* A click on a popover opened inside a modal dialog lands on the popover,
  not the dialog behind it.
* Hiding a popover no longer moves focus back onto an element the page has
  since moved into that popover.
* `:focus-visible` is no longer the same as `:focus`: a button or link
  focused by a mouse click no longer shows the focus styling pages reserve
  for keyboard users, and `:focus:not(:focus-visible)` now matches.
  Keyboard focus, text fields and script focus remain visible, and a
  focused control that turns into a text field starts matching.
* Pages' `autofocus` attribute works: the first visible, focusable element
  with `autofocus` gets focus before the page finishes loading, unless the
  page already focused something or the URL fragment points at an element.
* The `--wpt` runner sends test_driver clicks, action sequences and keys
  as trusted input, so light dismiss, Escape, Tab, keyboard activation and
  click-to-focus are exercised the way real input exercises them, and
  WebDriver key codes are no longer typed into fields.
* The audio helper only opens what a page may play. It opened any
  `file://` path the renderer named, and treated any other string that was
  not an http, https or data URL as a local path, so the page's JavaScript
  check was the only thing keeping a web page from playing (and so
  probing) local files. The shell now forwards `open` and `reload`
  commands only for http, https and data URLs, the browser's own MSE audio
  stream files, and local files when the tab itself shows a `file:` page;
  the helper no longer reads bare paths at all.
* The Windows process mitigations are the ones intended. The policies were
  passed as bare numbers and two were wrong: 0 is DEP, not ASLR, and 7 is
  Control Flow Guard, not the dynamic-code policy -- DEP is always on for a
  64-bit process and CFG cannot be turned on after start, so both calls did
  nothing. ASLR now forces image relocation; dynamic-code prohibition stays
  off, since the renderer's GPU driver and a V8 build need executable
  memory; SECURITY.md is corrected to match.
* A frame whose URL redirects to another site takes the origin of the page
  it actually loads. The frame kept the URL it was requested with, so a
  same-origin address that redirected elsewhere gave the other site's
  document the embedding page's origin: it could read the parent's DOM and
  cookies, and the parent could read it. The frame now uses the response's
  final URL, and a redirect into a source the page's CSP `frame-src` or
  `object-src` does not allow is blocked.
* A page can no longer read the pixels of another site's images. Drawing
  a cross-origin image into a canvas -- directly, through a pattern,
  another canvas, an ImageBitmap, an OffscreenCanvas or a video poster --
  left its pixels readable through `getImageData`, `toDataURL`, `toBlob`
  and `convertToBlob`, and WebGL's `texImage2D` plus `readPixels` read them
  back too. The canvas is now marked tainted and those calls throw
  `SecurityError`; WebGL and WebGPU refuse cross-origin sources outright;
  a redirect to another origin counts as cross-origin. Same-origin, `data:`
  and `blob:` images are unaffected, and so are images loaded with
  `crossorigin` from servers that allow it through CORS, so WebGL texture
  and map-tile pages keep working.
* `OfflineAudioContext` and `createBuffer` reject impossible sizes with
  `NotSupportedError`. A page could ask for an 8 GB render buffer, or raise
  `length` after construction, and crash the browser, and bad channel
  counts, lengths or sample rates were quietly replaced with 1. Very deep
  audio graphs no longer abort when scratch memory runs out.
* AES-CTR honours the counter `length`: the whole 128-bit block was used as
  the counter, so once the counter wrapped the ciphertext no longer
  decrypted in other browsers. Invalid lengths and messages that would
  reuse a counter block are rejected.
* `crypto.getRandomValues` throws the errors the specification names:
  `TypeMismatchError` for a DataView and `QuotaExceededError` for more than
  65536 bytes.
* Changing an element's `class` or `id` to a name no style sheet mentions
  no longer restyles everything inside it: toggling an unused theme class
  on `<body>` re-ran the whole cascade, about 200 ms on a page of 12,000
  elements and 3,000 rules. Names used anywhere in a selector, including
  inside `:is()`, `:not()`, `:has()`, `:nth-child(... of S)` and `@scope`,
  and any `[class]`/`[id]` attribute selector, still restyle as before.
* Class changes and element insertion no longer walk sibling lists to keep
  the document's class and tag indexes in order; large index entries are
  re-sorted only when read, so 3,000 class changes on a 12,000-element page
  take 5 ms instead of 480.
* Removing or inserting children no longer counts the node's position
  among its siblings when no live `Range` exists: emptying a 20,000-item
  list from the end took 19 seconds and now takes 58 ms.
* A CSS `font-family` list is resolved to a font once rather than on every
  text run of every layout and paint, until the system font set changes or
  a web font loads.
* An image with a CSS `filter` is filtered once and the result kept with
  the decoded image, not on every paint.
* Ordered lists are numbered once per layout or paint pass instead of once
  per item.
* Page zoom scales each element's font size once; computed values shared
  between sibling styles were multiplied once per sharer.
* An absolutely positioned grid child placed with `grid-column`/`grid-row`
  stays on its tracks when the grid moves after layout, under a
  relatively positioned ancestor or in a reversed wrapping flex container.
* A cross-origin frame no longer reaches the embedding page through what
  the two share. A frame's global object received a copy of every global
  on the parent's window, including the page's own variables, so
  `window.someState` or any stored reference to `document` handed the
  frame the parent's DOM and cookies; `new Text()`, `new Comment()` and
  `new Range()` produced nodes belonging to the parent's document;
  `customElements.define()` in the frame upgraded the parent's elements
  with the frame's class; and the `cookieStore` shim returned the parent's
  cookies. A cross-origin frame now gets only the browser's own globals,
  captured before the page's scripts run, and none of the parent-bound ones
  (`cookieStore`, `caches`, `getSelection`, `opener`, `frameElement`,
  `name`, `origin`, `navigation`); nodes and ranges a frame creates belong
  to the frame's document; each document has its own custom element
  registry, as HTML specifies; and `self.origin` reports the frame's
  origin.
* URL setters follow the URL Standard where the parser library does not:
  `url.host = "example.com:99999"` changes the host and keeps the port,
  clearing the host of a non-special URL with credentials is refused, and
  `new URL("??a=b").searchParams` keeps the second `?`. Links whose `href`
  does not parse report `":"` as their protocol, and an `href` containing
  a NUL is no longer cut short there.
* `innerText` follows the rendered-text rules: a shadow host's text no
  longer includes its shadow tree, an inline `<svg>`'s `<text>` counts, a
  `visibility: hidden` paragraph or `<br>` adds no line breaks, and setting
  `innerText` or `outerText` to a string with a NUL keeps what follows it.
* Reflected attributes that ignored writes or read the wrong type are
  fixed: `meta.content`, `textarea.rows` and `frameset.rows` can be set
  from script; ARIA properties read `null` when absent and the missing
  ones exist; `font.size` is a string; `progress.max` ignores non-positive
  values; progress and meter use the HTML number rules; and `label` and
  `defaultValue` writes reach mutation observers.
* `innerHTML`, `outerHTML`, `insertAdjacentHTML` and
  `Range.createContextualFragment` parse markup in the context element's
  namespace, so gradients, filters and shapes that D3, icon libraries and
  chart code insert into an `<svg>` that way are drawn.
* A `<script>` inserted empty runs once it gets text or a `src`, and
  `src=""` fires `error` instead of running the inline text.
* Page images start downloading when the document is laid out rather than
  at first paint; each `<img>` fires `load` when its image arrives,
  `complete` and `naturalWidth` report it, and the window `load` event
  waits for the page's non-lazy images.
* Setting `document.title` on a page without a `<title>` creates one that
  later reads find and mutation observers see.
* `reportError(value)` reports the value like an uncaught exception, as a
  cancelable `ErrorEvent` at the window, and uncaught-exception events are
  `ErrorEvent`s.
* Elements whose interface is plain `HTMLElement` (`article`, `section`,
  `b`, `nav`, `summary`, ...) are no longer `HTMLUnknownElement`, and
  `listing`/`xmp` are `HTMLPreElement`s.
* Enter activates a focused link, button or `<summary>`, and Space on
  release a focused button, checkbox, radio button or summary, with a
  trusted `click` as a mouse press would; and Tab continues from where you
  last clicked instead of from the top of the page.
* Form validation: every radio button in a required group reports
  `valueMissing` while none is checked; submit buttons are validation
  candidates, so a custom validity message on one blocks submission; and a
  `readonly` input of any type is left out of validation.
* `relList.supports()` answers per element and `<form>` has a `relList`;
  `String(link)` gives an `<a>`'s or `<area>`'s URL; and natively
  implemented interfaces have their `Symbol.toStringTag`.
* Client-side image maps work: clicking, hovering or `elementFromPoint()`
  over an `<img usemap>` lands on the `<area>` under the pointer, and
  clicking an area follows its link.
* `Blob` and `File` follow the File API: any iterable of parts, `endings:
  "native"`, printable-only `type`, prototype getters, clamping `slice()`
  and `blob.bytes()`.
* `structuredClone()` and `postMessage()` follow HTML's serialization
  rules more closely: transferring an `ArrayBuffer` detaches it, a detached
  or duplicate transfer throws `DataCloneError`, resizable buffers and
  shared views survive, and a page that replaces `window.structuredClone`
  no longer changes what `postMessage()` sends.
* Styling a large page is much faster. Every rule used to be tried on each
  element whose tag, class or id matched its last compound, and each try
  walked all the way up the ancestors. The cascade now keeps a small
  filter of the tags, ids and classes above the element being styled and
  drops a rule at once when an ancestor it needs cannot be there: a page of
  16,000 elements and 3,000 rules loads in under a second instead of three.
* A selector whose left end cannot match no longer makes matching
  exponential in the depth of the page. `.nomatch div div div span` on a
  deep tree took seconds, in a style sheet or in `querySelectorAll`;
  matching now stops as soon as the rest of the selector cannot match.
* `:nth-child`, `:nth-last-child`, `:nth-of-type` and `:nth-last-of-type`
  number each list once per style pass instead of counting siblings for
  every element, so a long list is no longer quadratic to style: 40,000
  rows with `li:nth-child(even)` load in about two seconds instead of 25.
* A child no longer inherits from the wrong parent through style sharing.
  Sharing identified parents by a counter restarted on every style pass,
  so after a partial restyle, or under parents styled with `attr()`, two
  different parents could look the same.
* Relayouts no longer re-resolve, re-scan and re-key every style sheet,
  and `@import`ed sheets are parsed once rather than on every relayout,
  which also lets a page with an import restyle incrementally. Identical
  inline CSS on two pages in different directories resolves its `url()`
  values against each page's own address.
* `@container` conditions are parsed once per rule instead of for every
  element they are tested against.
* Changing the desktop colour scheme or the reduced-motion preference takes
  effect on reload; cached style sheets parsed for the old preference were
  being reused.
* `<img style="width:100%">` no longer crashes the renderer. Measuring a
  percentage-width image asked for its own natural width, which asked for
  the percentage basis again, until the stack ran out; replaced elements
  resolve the percentage against their container again.
* `srcset` is parsed as the HTML standard describes: a `data:` URL or any
  URL containing a comma is no longer cut short, malformed descriptors are
  rejected, and a `1x` candidate beats `src`. An image picked from a `2x`
  or `w` candidate is laid out at its density-corrected size and reports it
  through `naturalWidth`/`naturalHeight`, and a `<picture>` only considers
  the `<source>` elements before its `<img>`.
* Legacy presentational attributes follow the rendering section. Dimension
  attributes use HTML's parsing rules (`width="20.25e2"` is 20.25px, not
  2025px); `<font size="+1">` is relative to size 3 and nested sizes no
  longer compound; hspace/vspace take percentages and apply to embed,
  object and image buttons. Newly mapped: body topmargin/leftmargin/
  marginwidth/marginheight (including the containing frame's),
  `background`, `nobr`, `br clear`, `caption align` and legend `align`;
  `<marquee>` shows its text. Table `border`, `frame`, `rules` and
  `bordercolor` give the spec's outset/inset borders, and a width/height
  pair on img, video and image buttons sets `aspect-ratio`, taken from the
  selected `<source>` inside a `<picture>`.
* The `dir` attribute sets CSS `direction`, so right-to-left pages lay out
  flex rows and list markers from the right, not only their text.
* The default stylesheet follows the HTML rendering section instead of
  house style: lists get disc/circle/square by nesting depth with no gaps
  around nested lists; text and links use the system colours;
  `code`/`kbd`/`samp` are plain monospace; `pre` has 1em margins;
  `<dialog open>` is centred instead of pushing the page down; form
  controls no longer inherit uppercase, indent or letter-spacing. Also the
  hidden-element and form-in-table rules, `appearance: auto` on controls,
  the default iframe border with `frameborder`, and fieldset's groove
  border.
* A `<legend>` sits in its fieldset's top border, with the border broken
  around it, positioned by its margins and `justify-self`.
* The `<details>` disclosure triangle is a list marker, so `list-style:
  none` or `display: block` on the summary removes it, and content inside
  `<details>` is no longer indented 16px per level.
* Frames and objects are no longer forced with user-agent `!important`, so
  a page can hide a loaded helper iframe, and an `<object>` without a
  document shows its fallback content.
* No-doctype pages get HTML's quirks-mode rules: tables stop inheriting
  body fonts and alignment, forms keep a bottom margin, and a nowrap cell
  with a pixel width wraps.
* An image loaded into an iframe shows as an image rather than its bytes
  parsed as HTML.
* Each `<style>` element is its own style sheet. Adjacent inline sheets
  were joined before parsing, so one that ended inside an unclosed block
  or comment swallowed every sheet after it. `<style type="text/foo">`, a
  `<link>` whose `type` is not CSS and `<link disabled>` no longer apply,
  and `styleEl.disabled` / `sheet.disabled` switch a sheet off.
* A declaration whose `var()` cannot be substituted computes as `unset`
  instead of letting an earlier declaration win, as CSS Variables
  requires; a substituted value carrying `!important` counts as failed.
* Declarations written after a nested rule keep their place in the
  cascade instead of losing to the nested rule.
* A stray `;` or `}` between rules invalidates the rule after it, and a
  selector list with a trailing comma, an empty item or junk is dropped
  whole, as CSS Syntax says and other browsers do. A type selector after
  an id, class or attribute is rejected too.
* Comments inside a media query are whitespace, so
  `@media (min-width: 100px) /* desktop */` applies again.
* An inline `!important` beats a layered `!important` rule.
* `initial` gives inherited properties their real initial value instead
  of behaving like `inherit`; `color: currentColor` takes the parent's
  colour; and `bolder`/`lighter` resolve against the parent's weight with
  the CSS Fonts 4 table.
* `text-shadow`, `orphans`, `widows` and `dominant-baseline` are
  inherited, so a shadow on a container reaches its paragraphs.
* A percentage `line-height` is inherited as a length rather than
  re-applied to each child's font, and `rem` in the root's `font-size`
  refers to the initial size rather than to itself.
* Every layer of a multi-image background resolves its `url()` against
  the stylesheet, not the document.
* A `min()`, `max()` or `clamp()` inside `calc()` resolves against the real
  percentage basis instead of the window width, and NaN or infinite
  `calc()` results are clamped instead of reaching layout.
* `display: contents` computes to `none` on replaced elements, form
  controls and an outermost `<svg>`, so their fallback no longer leaks.
* `translate()` and the `translate` property keep percentages and font
  units, so the `translateX(calc(-50% + 10px))` centring idiom works, and
  `getComputedStyle().transform` no longer folds in `translate`, `rotate`
  and `scale`.
* `selectorText` and a style rule's `cssText` drop comments and write the
  attribute case flag as ` i]`.
* A flex item with a height of its own keeps it. Stretching ignored
  whether an item's height was `auto` and ignored `min-height`/`max-height`,
  so a 20px item in a 100px row came out 100px tall; only auto-height items
  stretch now, within their min and max, and the relayout that stretching
  triggers keeps the flexed width.
* A `position: fixed` box inside a transformed element is positioned and
  painted relative to that element and scrolls with it, as css-transforms
  requires, instead of being pinned to the window.
* Border-box sizing is honoured in more places: floats are placed by their
  border box, so a Bootstrap-3-style row of padded `width: 50%` columns no
  longer wraps; shrink-to-fit widths stop counting padding twice; a
  percentage height inside a border-box parent resolves against its content
  box; and tables honour `box-sizing` and are border-box by default, so a
  bordered `width: 100%` table no longer overhangs its container.
* A float is never narrower than its longest word, and a `width: 0` child no
  longer widens a shrink-to-fit parent.
* Absolutely positioned boxes shrink-wrap including their margins, padding
  and border, honour `min-height`/`max-height`, find their static position
  inside their parent rather than after it, and treat `margin: auto` as 0
  unless both `left` and `right` are set.
* A last child's bottom margin stays inside `overflow: hidden` blocks,
  floats, inline-blocks and parents with a fixed or minimum height instead
  of escaping through them, and the document contains the body's bottom
  margin.
* Flexbox: images and other replaced items stretch across column
  containers, items move with their line when `align-content` grows it, and
  row and column follow a vertical `writing-mode`.
* `min-content`, `max-content`, `fit-content` and `stretch` work in
  `min-width`, `max-width`, `min-height` and `max-height`, and as flex item
  sizes.
* Text around an HTML comment or a hidden element keeps its spaces ("Text
  after", not "Textafter").
* `<center>` and `align="center|right"` move block-level children too,
  including a table nested in an aligned cell.
* `document.fonts.load()` and `FontFace.load()` wait until the web font has
  loaded, and `document.fonts.ready` resolves with the FontFaceSet, so
  scripts that measure text after them see the web font's metrics.
* A text input's line height is never smaller than `normal`, so a reset
  such as `input { line-height: 1px }` no longer clips the field.
* Viewport units in an iframe resolve against the frame, even when a
  stylesheet sizes the frame, and `calc()` expressions with vw/vh follow the
  current viewport rather than the one in effect when the stylesheet was
  parsed.
* An embedding page can no longer read a cross-origin frame's document.
  `iframe.contentDocument` returned the framed page's DOM and
  `contentWindow` its real window whatever their origin, so any page
  could frame another site and read or script it. For a cross-origin
  frame, or one sandboxed without `allow-same-origin`, `contentDocument`
  is now `null` and `contentWindow` (and `window.frames[n]`) a restricted
  window that allows only `postMessage`, the `location` setter, `closed`,
  `length`, `window`/`self`/`frames`/`parent`/`top`/`opener` and
  `close`/`focus`/`blur`. Same-origin, `about:blank` and `srcdoc` frames
  are unaffected.
* `window.scrollTo()`, `scroll()` and `scrollBy()`, and setting
  `scrollTop`/`scrollLeft` on the root element, move the page. They only
  changed the position script read back; the view stayed where it was. They
  now lay out if needed, clamp to the scrollable range and scroll the
  viewport in both axes. `scrollBy()` called bare, as it almost always is,
  read its position from `undefined` and scrolled to NaN, and `scrollY`
  briefly snapped back to the old position before the view caught up.
* `postMessage`'s `targetOrigin` is checked against the origin of the
  window the message goes to. The check read that window's `location`,
  which answers with the URL of whichever frame's script is running, so
  when a frame posted to its parent, the parent seemed to have the
  frame's own origin: a message addressed to the parent's real origin was
  dropped, and one addressed to any other origin -- the case
  `targetOrigin` exists to stop -- was delivered. The top-level window's
  origin now comes from its document, `"/"` means the sender's own origin
  instead of matching everything, and an origin is compared as an origin,
  not as a string prefix.
* A cross-origin iframe can no longer script the page that embeds it.
  A frame's `parent` and `top` were the embedding page's real window, and
  the frame's global object inherited from it, so a framed site could read
  and rewrite the embedder's DOM, `document.cookie` and `localStorage`
  (only its own storage threw SecurityError). A cross-origin frame now
  gets a restricted window proxy for `parent` and `top`, exposing only
  `postMessage`, the `location` setter, `closed`, `length`,
  `window`/`self`/`frames`/`parent`/`top` and `close`/`focus`/`blur`, and
  throwing SecurityError for anything else. Its global inherits
  `Window.prototype` rather than the parent's global. Messages it
  exchanges with the parent carry the right `source` in both directions.
  A frame sandboxed without `allow-same-origin` is treated the same way,
  whatever its URL.
* A framed document's `document.cookie` reads and writes the cookies of
  the frame's own URL. It used to return the embedding page's cookie
  string, and assigning to it replaced that string. Documents that have no
  browsing context -- from `DOMParser`, `cloneNode` or
  `createHTMLDocument` -- are cookie-averse and return the empty string,
  as HTML specifies. The `Document.prototype` accessor also no longer
  hands the top-level page's cookies to another document it is called on.
* An iframe whose load handler navigates it again no longer hangs the
  page. Loading a queued frame fires its load event synchronously, so a
  handler that set `src` once more re-queued the same frame and the loader
  never returned: timers, painting and the rest of the page starved while
  the renderer spun at full CPU. Each pass now loads a frame at most once;
  a frame queued again waits for the next tick.
* A multi-column block splits a list, not just a run of siblings. The
  column code distributed a container's own children and gave up below
  two of them, so `column-width` on a wrapper whose sole child is an
  `<ol>` -- which is how a Wikipedia reference list is built -- laid the
  whole list out in one column. A lone in-flow block child is looked
  through now and its children distributed instead.
* A multi-column block establishes a block formatting context, as the
  spec says, so it sits beside a float rather than under it.
* A block that establishes a formatting context is placed clear of every
  float it spans, not just those beside its top edge. It was narrowed
  against the float band at its first line and kept that width all the
  way down, so a wider float lower down overlapped it.
* A table column is never narrower than its cells' contents need. The
  auto layout measured a cell's minimum through measure_min_width, which
  returns a specified width when it has one, so a cell's own width
  doubled as its minimum: `width: 1%` on a heading cell -- the idiom
  Wikipedia's navboxes use to shrink a column to its label -- left the
  column one per cent of the table wide and its text ran across the cell
  beside it. The floor is the cell's min-content width now, and when the
  minimums together exceed the width the table asked for, the table grows
  to their sum instead of scaling every column down below what it can
  hold, as CSS 2.1 requires.
* `min-width` and `max-width` on a table cell take part in the column
  measures, clamped max-then-min the way the rest of the box model is.
* A table cell inherits `text-align` from the table or the row. The
  default stylesheet pinned `td, th` to `text-align: left`, which no
  browser's does, so `text-align: center` on a `<table>` or a `<tr>`
  reached the caption and nothing else. `vertical-align` likewise moves
  from a pinned `middle` on the cell to the spec's arrangement -- the row
  groups carry it and the cells inherit -- so a row can set it, and
  `align`/`valign` now map on the row, row-group and column elements too.
* An inline-block whose width is a percentage no longer drags the
  intrinsic width of whatever contains it up to the width of the page:
  a percentage is indefinite while intrinsic sizes are measured, so the
  atomic is measured against its own content.
* `content: '[' / ''` renders just the bracket. The alternative text a
  `content` value carries after a slash, for a screen reader to read in
  place of the glyphs, was drawn as part of the text, so MediaWiki's
  section-edit links came out as `[/ edit ]/`.
* A list item styled `display: inline-block` or `display: block` draws no
  bullet; only a `list-item` display generates a marker.
* `<th>` paints no background of its own and `<caption>` is not bold,
  `<figcaption>` is not italic, and `<figure>` and `<dl>` carry the
  margins the HTML rendering rules specify. None of these are in a
  browser's default sheet, and each showed through wherever a page paints
  its own tables or figures.
* The Android app is about 8 MB smaller. The build staged every shared
  library in the dependency sysroot into the APK, including ones this
  build does not link at all -- llama/ggml, gobject-introspection and the
  unused harfbuzz and pcre2 variants -- so 19 of the 51 libraries per ABI
  were dead weight. Only the engine's `DT_NEEDED` closure is packaged now.

1.0.25:
======
* Restyling a large document is roughly 40% faster. The style-sharing
  cache builds a lookup key for every element on every cascade pass by
  serialising that element's matched declarations; on Speedometer 3.1's
  6,650-node complex-DOM pages that key cost more than the cascade it
  was meant to avoid — 76ms of a 190ms pass. The key is now written
  once into a correctly sized buffer instead of through ~2 million
  incremental byte-array appends, the container-query part of the key
  no longer scans every matched custom property when no container is on
  the stack, and the key hash reads eight bytes at a time. Selector
  gathering also jumps straight to the pseudo-element bucket a matched
  selector belongs to rather than testing all ten. The same pass now
  takes 120ms. Across the 22 loadable Speedometer 3.1 TodoMVC workloads
  the aggregate score improves 31.7% (1.328 to 1.749); Vue-Complex-DOM
  drops from 4810ms to 881ms and jQuery-Complex-DOM from 4948ms to
  3140ms. Layout output is byte-identical.
* The toolbar takes the classic look of the Northstar web browser: a
  raised, softly shaded bar with labelled colour buttons for Back,
  Forward, Reload, Stop, Home, Print and Downloads, bevelled hover and
  pressed states, etched separators, an inset address field that shows
  a page icon when there is no certificate state to report, labelled
  Bookmarks and Menu buttons, and the Nordstjernen logo on a dark tile
  at the far right. Stop stays in place and greys out when nothing is
  loading instead of disappearing, Print and Downloads have their own
  toolbar buttons, the Go button is gone (Enter and the address bar do
  the same thing), and the bookmark button uses the bookmark icon, which
  fills in with a gold star when the current page is saved. The README
  screenshot shows the new toolbar.
* Fullscreen mode is announced: when a page calls requestFullscreen the
  shell overlays a notice at the top of the page naming the site's host
  and saying it is now full screen and that Esc exits, in the style of
  Chrome and Firefox, so a page can't hide the address bar and paint a
  spoofed one without the user being told. The notice stays for five
  seconds and can't be covered by page content. Element fullscreen now
  also ends by itself when the fullscreen tab navigates to a new
  document, when another tab is switched to, or when the tab is closed —
  the header and toolbar used to stay hidden across all three. And per
  the Fullscreen API, requestFullscreen() now needs transient user
  activation: called from a timer or on load without a recent click,
  tap or key press it rejects with a TypeError, fires fullscreenerror
  and logs to the console instead of taking over the screen.
  (Reported by Muhammad Wishal.)
* The nightly .deb installs again on a Debian that is a patch release
  behind the build container. dpkg-shlibdeps copied Debian's FFmpeg
  shlibs floor, which is the exact upstream version of the build host's
  FFmpeg, so the package demanded e.g. libavcodec61 (>= 7:7.1.5) and
  dpkg refused it on a system with 7:7.1.1 although the SONAME, and so
  the ABI, is the same. scripts/pack-deb.sh now relaxes the libav* and
  libsw* floors to the FFmpeg major.minor release (>= 7:7.1) while the
  SONAME-numbered package names keep guarding the ABI, logs the final
  Depends line, and no longer Recommends an external media player the
  shell doesn't launch. The container build then installs the .deb, .rpm
  or .apk it produced and runs the installed browser headlessly, so a
  package whose metadata, maintainer scripts, dependencies or installed
  paths are broken fails the nightly stage instead of reaching the
  download links. (Reported by guest271314.)
* The nightly download links no longer 404 when one platform's build
  fails: scripts/nightly.sh publishes a stage's directory only once it
  holds artifacts and otherwise keeps the previous night's files, a
  container that fails after pack-linux.sh still ships its portable zip,
  the Linux zip link falls back from the Ubuntu build to the Debian or
  openSUSE one, dangling stable links are removed instead of left to
  404, and MANIFEST.txt records why a stage failed and that its files
  are stale.
* The README's download table lists the Windows Store and Google Play
  listings and the source release tags; the nightly build links are
  gone from it.
* The .deb no longer bundles the dynamic loader: pack-deb.sh's core
  runtime deny list matched ld-linux only when a dot followed the name.
* The lexbor encoding module is trimmed to UTF-8. Its 43 legacy codecs
  (Big5, GB18030, EUC-JP, Shift_JIS, the ISO-8859 and Windows code
  pages, UTF-16 and the rest) had no caller: page bodies are decoded
  through uchardet and g_convert, and lexbor's own URL parser only ever
  needs UTF-8, yet its codec lookup table kept every conversion table
  alive through the linker. Dropping them removes 11 MB of generated
  source, about 1 MB from each binary that links lexbor, and the
  per-encoding branches from the URL parser's query serializer.
* The C DOMMatrix in js_canvas.c is gone. The startup polyfill defines
  the 4x4 DOMMatrix, DOMMatrixReadOnly, DOMPoint and WebKitCSSMatrix
  and assigned them over the native constructors on every page, so the
  C class was dead at runtime while canvas getTransform() and the SVG
  getCTM()/getScreenCTM() helpers still minted the C flavour, which
  failed instanceof DOMMatrix. They now construct through the page's
  DOMMatrix constructor, and about 250 lines of duplicate matrix code
  and their declarations are removed.
* The startup polyfill no longer stubs the Credential Management API:
  navigator.credentials resolved every call to null and Credential,
  PasswordCredential, FederatedCredential, PublicKeyCredential and
  IdentityCredential were empty data holders, so sites that feature
  detect WebAuthn or password autofill took a code path that could only
  fail. With the properties absent they fall back to plain forms.
* Repository weight: the 1.0.22, 1.0.23 and 1.0.24 splash frames
  (1.4 MB of PNGs nothing referenced) are deleted, and the QuickJS
  tree drops the harness sources the build never compiled (api-test.c,
  lre-test.c, fuzz.c, ctest.c, cxxtest.cc and the WASI reactor) with
  their CMake and Makefile targets.
* CI moves to current toolchains: CodeQL Action v4 (v3 is retired in
  December 2026), setup-java v6, actions/cache restore and save v6 on
  Windows, FreeBSD 15.1 and NetBSD 11.0 VMs (14.2 and 10.0 are past
  end-of-life), NDK r30 (30.0.16248370) for the Android and CodeQL
  builds, and the V8 15.2 monolith for the js_engine=v8 job. The V8
  backend follows the V8 15 embedder API, which requires a type tag on
  every v8::External and aligned internal-field pointer, and the build
  now passes the pointer-compression defines the just-js monolith is
  built with; docs/V8.md notes that the CREL relocations in those
  releases need lld 19 or newer. NDK r30's bionic refuses
  malloc_usable_size under _FORTIFY_SOURCE=3, so the QuickJS allocator
  reports the usable size as unknown on Android instead of calling it.
* about:start wears the Northstar web browser's splash, carried over
  from that project's scripts/gen-splash.py and retitled "Nordstjernen
  web browser" with this release's version read from meson.build: a
  flat, sunny xkcd-style comic of Noah's ark in Comic Neue lettering,
  with the animal pairs walking two by two to the gangplank behind Noah
  and his clipboard ("Two of each. Yes, even browsers."), a wooden ark
  with a flag, portholes, a chimney and a penguin on deck, blue wavy
  water with a spouting whale, a red-and-white lighthouse with its
  keeper waving from the gallery, gulls, a dove, drifting clouds and a
  yellow sun. Every frame is drawn at three times supersampling and the
  32 frames (walking gaits, a bobbing ark, a fluttering flag, chimney
  smoke, spinning sun rays, flapping gulls) are quantized to one shared
  256-colour palette and squeezed by gifsicle into the embedded GIF.
  scripts/gen-splash.sh regenerates it and writes the first frame to
  data/about-splash-<version>.png; the earlier build-splash-art.py and
  build-splash-gif.py generators are gone.
* Container queries evaluate the full condition grammar: not/and/or
  with nesting, size features in plain, boolean and range form
  (double-sided ranges and math functions included), aspect-ratio and
  orientation, unknown features that make the enclosing condition
  false, comma-separated condition lists, name-only rules and vertical
  writing-mode containers. Invalid preludes are dropped from the engine
  and the CSSOM, conditionText serializes canonically, container-name
  and the container shorthand validate their values, and
  CSSContainerRule exposes containerName, containerQuery and
  conditions.
* image-set() is validated against the CSS Images 4 grammar (url and
  string images, gradients, resolutions in x, dppx, dpi and dpcm, a
  type() hint, no duplicate or missing options) and serializes
  canonically; unicode-range validates and canonicalizes its ranges
  (U+26, u+0-7F, U+4?? read back U+26, U+0-7F, U+400-4FF).
* An absolutely positioned box whose static position comes from an rtl
  ancestor sits at that ancestor's content-right edge, and the used
  values of auto insets are reported physically. font-family keeps
  random-item() and -webkit-generic() items, validates random-item()'s
  arguments and rejects a generic family inside a multi-word name; the
  background-position and object-position shorthands accept CSS-wide
  keywords; specified grid track lists serialize their line names.
* Transitions and animations run for every property. The animation
  engine keeps one channel per (element, property): a transition starts
  whenever a property named by transition-property (or "all") computes
  to a different interpolable value, lengths, percentages, calc()
  mixes, numbers, colours, shadow lists and op-compatible transform
  lists interpolate, visibility flips discretely, and keyframe
  animations sample every declared property between the surrounding
  keyframes, so margins, sizes and colours animate, not just opacity
  and transform. Interpolated values are written into the computed
  style after each cascade, so layout, paint and getComputedStyle see
  the in-flight value; a frame whose animated properties affect layout
  marks the page for relayout.
* The Web Animations surface: document.getAnimations() and
  element.getAnimations() return CSSTransition and CSSAnimation
  objects (stable identity per element, property and run) with
  currentTime and startTime that seek the engine, playState, pending,
  the ready and finished promises, play/pause/finish/cancel, the finish
  and cancel events, transitionProperty/animationName and an
  AnimationEffect whose target, getTiming() and getComputedTiming()
  describe the run. Element.animate() builds a keyframe animation from
  a keyframe list or a property-indexed object with duration, delay,
  iterations, direction, fill and easing.
* Several CSS animations run on one element, one per animation-name
  entry, each with its own duration, delay, timing function, iteration
  count, direction, fill mode and play state from the animation
  longhands; animation-timing-function, animation-iteration-count,
  animation-direction, animation-fill-mode, animation-name,
  transition-property and transition-timing-function are real
  longhands that parse, cascade and serialize on their own, and
  AnimationEvent and TransitionEvent are constructible.
* The animation and transition shorthands parse per comma-separated
  item against their full grammar (a time is a duration before it is
  a delay, an easing keyword, steps() or cubic-bezier(), a
  transition-behavior keyword, "auto" and "none" where allowed),
  expand into their longhands with the omitted ones reset, and
  style.animation, style.transition and getComputedStyle rebuild the
  shorthand from the longhands in canonical order. animation-timeline,
  animation-range-start, animation-range-end, animation-composition and
  transition-behavior are properties.
* Animation and transition events fire by phase: animationstart at
  the end of the delay, animationiteration on every iteration boundary,
  animationend once, transitionrun when the transition is created,
  transitionstart after its delay, transitionend when it completes,
  and the cancel events when a run is interrupted; elapsedTime and
  pseudoElement are filled in. A transition can start from an unset
  value (the property's initial value) and a keyframe that leaves a
  property out fills it from the base style.
* attr() is substituted at cascade time, so content: attr(data-x)
  and attr() in other properties follow attribute changes; an attr()
  URL is tainted. Boxes honour width: stretch and height: stretch,
  grid item margins are resolved against the grid area, a canvas
  takes its width and height attributes as dimension hints, and the
  specified style serializes shorthands from their longhands.
* aspect-ratio keeps its numerator and denominator (16 / 9 reads back
  16 / 9), an absolutely positioned box with both insets set is
  aligned inside them by justify-self and align-self rather than
  stretched unconditionally, and a shrink-to-fit abspos box measures
  against the inset width.
* A declaration whose value is exactly one {}-block is a declaration
  rather than a nested style rule when the CSSOM splits a style block,
  and a custom property keeps a {}-block anywhere in its value.
* A table's max-content and min-content widths are measured column by
  column, as css-tables-3 requires: each column takes the widest cell
  it holds, the columns are summed once with the border spacing, and
  captions widen the result. They used to be the sum of every row, so
  a table in a flex or grid item, a floated infobox and a table nested
  in a cell reported several times their real width.
* position: fixed elements stay anchored to the viewport while the
  page scrolls: paint offsets a fixed box by the viewport origin,
  hit-testing applies the same offset so clicks land on the fixed
  element, getBoundingClientRect reports its viewport position, and
  mouse events carry viewport-relative clientX/clientY with document
  coordinates in pageX/pageY. position: sticky boxes are hit-tested
  where they paint through one shared ns_box_sticky_offset that
  resolves percentage and calc() insets against the scrollport and
  measures a sticky box inside an overflow container against that
  container's padding box.
* box-shadow and text-shadow serialize their specified value in
  canonical order (colour, offsets, blur, spread, inset) with 0
  written as 0px, and reject the forms the grammar excludes: a lone
  length, a fifth length, two colours, inset twice, a negative blur,
  a percentage, or a colour splitting the lengths. A shadow without a
  colour takes currentcolor from the computed color, and rgb(0, 255,
  0) with spaces inside the parentheses no longer splits into tokens.
  A colour keyword keeps its lowercase spelling in the specified style
  and the deprecated CSS2 system colours map to their CSS Color 4
  replacements.
* The background shorthand is parsed layer by layer against the
  css-backgrounds grammar: every comma-separated layer sets all eight
  longhands (image, position, size after the slash, repeat,
  attachment, origin and clip, with the colour on the final layer) and
  a longhand the layer leaves out resets to its initial value, so
  background: red no longer keeps an earlier background-image.
  background-attachment is a property, background-clip,
  background-origin and background-attachment take comma-separated
  lists, paint resolves origin and clip per layer, clips the colour by
  the last layer's clip and positions a background-attachment: fixed
  layer against the viewport, background-position keeps the keywords
  it was written with, background-position-x/-y accept x-start,
  y-end and an edge with an offset, and getComputedStyle composes
  border-radius and background-position from their longhands.
* -webkit-border-radius and the -webkit-border-*-radius corners are
  aliases of the unprefixed properties, and the border-radius
  shorthand is validated before any corner is written: a fifth value,
  a negative radius or a second slash rejects the declaration, and the
  specified value collapses each half as a quad.
* transform is validated function by function against css-transforms:
  each function checks its argument count and types, so translate(1px,
  2px, 3px), scale(6, 7, 8) and skewX(0, 0) are rejected, and the
  specified value serializes canonically (percentages in scale()
  become numbers, rotate(0) reads rotate(0deg), 0 lengths read 0px,
  function names are lowercased). The scale, rotate and translate
  properties get the same treatment, transform-origin and
  perspective-origin follow the position grammar, perspective: 1000
  without a unit is rejected, and transform-box is a property.
* The border, border-top/right/bottom/left, border-block-*,
  border-inline-*, outline and column-rule shorthands are validated
  against their grammar before any longhand is written: a second
  width, style or colour, a negative or percentage width, a unitless
  number other than zero or an unknown keyword rejects the whole
  declaration instead of leaving a partial expansion behind, and the
  outline and column-rule shorthands reset the longhands they leave
  out. outline-style accepts auto.
* Percentage border radii resolve against the box (border-radius: 50%
  on a 200x100 box is an ellipse, not a 50px circle), a corner takes a
  horizontal and vertical radius pair (border-top-left-radius: 10px 5px)
  and the border-radius shorthand honours the vertical radii after the
  slash; paint draws elliptical corners and scales overlapping radii
  down together as css-backgrounds requires, and em/rem pairs resolve
  against the font size in the computed style.
* A transition from transform: none no longer resets the target
  transform to identity: the interpolation built its identity endpoint
  on an alias of the target value and zeroed it in place. An animated
  value propagates to descendants only for inherited properties, so a
  child sharing the parent's opacity, width or transform value is no
  longer animated along with it. A transition on a property paint does
  not read live (box-shadow, filter, border colours, visibility) now
  restyles the page each frame instead of showing the stale value.
* A frame's parent.postMessage() reaches the listeners the top document
  added with addEventListener: the message used to be dispatched
  against the frame's own document, so only window.onmessage saw it.
* Setting style.borderTopLeftRadius (or another corner) on an element
  whose inline style carries a later border-radius appends the corner
  after the shorthand, so the new value wins as the CSSOM requires.
* When several options of a single-choice <select> carry the selected
  attribute, the last one wins, as the HTML selectedness setting
  algorithm requires. HTMLOptionsCollection exposes selectedIndex, and
  every event the engine dispatches carries a composed flag.
* quickjs-ng is at v0.16.2: bytecode constant pools are 8-byte
  aligned, proxy traps consult IsExtensible() on the target so a
  nested proxy's trap is observable, ownKeys must return an object,
  the array iteration builtins poll for interrupts so a long loop
  stays interruptible, TypedArray.prototype.with converts through
  ToBigInt on the 64-bit arrays, and the regexp parser rejects the
  identity escapes that are invalid in unicode mode outside a class.
  WAMR is at 2.4.5: the constant-expression loader rejects an invalid
  reference type in ref.null and the fast-interpreter constant table
  can no longer desynchronise its two passes.

1.0.24:
======
* about:start wears a new splash: the same night scene, painted in an
  impressionist hand with a gilded frame, rendered by
  scripts/build-splash-art.py from the version in meson.build so a
  release regenerates the artwork with two scripts and no image editor.
* Flex layout resolves flexible lengths the way css-flexbox-1 §9.7
  describes: one implementation shared by row, wrapping-row and column
  containers distributes free space with the item freezing loop, so flex
  factors below one scale the free space, flex-shrink is weighted by the
  flex base size, and min/max violations are frozen and re-distributed.
  The automatic minimum size of a flex item is min(content size,
  specified size) rather than the specified size, so width: 200px in a
  100px container shrinks as browsers do; min-content and max-content
  minimums are honoured, and a percentage size on a replaced element or
  text control counts as zero for the specified size suggestion.
* Column flex containers wrap: flex-wrap: wrap and wrap-reverse break
  items into lines against the definite main size, align-content places
  the lines (start/end resolve in the inline axis; space-around and
  space-evenly fall back to start when the lines overflow), a wrapping
  container with a single line is still multi-line, rtl mirrors the
  cross axis, column-reverse packs from the main end, auto margins in
  the main axis absorb free space, and an indefinite-height column sizes
  itself from its items' content contributions so flex: 1 items no
  longer collapse.
* Negative free space overflows in the right direction: space-between,
  space-around and space-evenly fall back to start, flex-end and center
  overflow the start edge, and a scroll container packs overflowing
  content toward its start so it stays reachable; row wrap-reverse
  mirrors lines against the container's definite height.
* scrollWidth and scrollHeight include the scroll container's end
  padding and, in rtl, overflow to the left. offsetTop and offsetLeft
  round negative values to nearest and flush pending layout before
  locating the offset parent.
* The static position of an absolutely positioned flex child honours
  start, end, left and right on justify-content and align-self as
  writing-mode-relative keywords, self-start/self-end use the child's
  own direction, and last baseline aligns to the cross end.
* align-items, align-self, align-content, justify-content, justify-items
  and justify-self parse first baseline, last baseline and the safe and
  unsafe prefixes.
* WPT css/css-flexbox: 1465 -> 1997 of 3670 subtests on a 2026-09
  checkout of the horizontal-writing-mode suites.
* An absolutely positioned box whose containing block is a grid
  container takes that block from its grid-column and grid-row lines,
  as css-grid-1 §9 requires: a line inside the explicit grid resolves to
  the edge of the adjacent track, a line outside it, an unknown name or
  a span resolves to the padding edge after the start/end swap, and
  offsets, percentages and shrink-to-fit sizes resolve against that
  area. A shrink-to-fit abspos box no longer squeezes below its
  min-content width when the area is narrower than its content.
* align-content: stretch on a grid container distributes free block
  space only to rows whose max track size is auto; fixed-length rows
  kept their length.
* An absolutely positioned element with an inline-level display that
  follows inline content takes its static position from the line it
  would have occupied, after the preceding text, instead of the top of
  the block.
* document.fonts.ready waits for the web fonts the page needs: it
  flushes style so pending @font-face loads are requested, resolves
  once the loader is idle and marks the document for relayout;
  fonts.status reports loading meanwhile.
* Alignment properties keep their full specified keyword: safe and
  unsafe prefixes, legacy left/center/right, first baseline (computed
  as baseline) and last baseline parse and serialize, and the
  place-self, place-items and place-content shorthands split two-word
  values and serialize a repeated value once.
* offsetTop/offsetLeft flush pending layout before locating the offset
  parent, so a first read during parsing no longer returns viewport
  coordinates.
* Grid containers with direction: rtl lay their columns out from the
  right, and grid-placed absolutely positioned boxes mirror with them.
* repeat(auto-fit, ...) collapses the repeated tracks that no in-flow
  item occupies, so a card grid with fewer cards than columns stretches
  the remaining fr tracks as browsers do.
* A grid item's percentage height resolves against its grid area when
  the rows it spans have definite track sizes, and an absolutely
  positioned child of a grid container with auto offsets takes its
  static position from its grid area, aligned by justify-self and
  align-self.
* getComputedStyle on a grid container returns the used track sizes for
  grid-template-columns and grid-template-rows, with explicit line names
  in place, as CSSOM requires.
* Track lists resolve em against the element's own font size and calc()
  percentages against the track axis; an auto track grows to its
  max-content contribution before fr tracks share the remainder, fr rows
  fill a definite container height, over-constrained minmax() rows
  shrink toward their minimum, percentage rows in an indefinite-height
  grid re-resolve against the final height, and an auto column measures
  its content with real text metrics.
* The grid track-list parser rejects negative sizes, stray commas,
  consecutive or trailing-only line-name lists, reserved words as line
  names, a second auto-repeat and non-fixed tracks beside one, and
  supports line names inside repeat().
* JavaScript can be turned off: an "Enable JavaScript" toggle in
  Settings parses pages with scripting disabled (so noscript content
  renders) and skips script execution entirely — the user decides what
  runs, in the old Mozilla tradition.
* about:mozilla shows the maroon page every browser of this lineage
  owes its readers, and about:config opens the settings page.
* The status bar reads "Done" for a moment when a page finishes
  loading, as it always did.
* Fixed a use-after-free of the session URL: timer, event-dispatch and
  requestAnimationFrame callbacks saved the current URL pointer and restored
  it unconditionally after the callback, so a handler that navigated (a
  fragment click, location.hash =, history.pushState) left the engine
  reading and double-freeing a freed URL. The URL is now restored only when
  it was actually swapped for an iframe realm.
* Added view-source: — Ctrl+U / "Page Source" in the menu shows the current
  page's HTML with classic syntax highlighting. Only chrome-initiated
  navigations can use the scheme; web content is refused.
* input.showPicker() and select.showPicker() are implemented per spec:
  InvalidStateError on disabled or readonly controls, NotAllowedError
  without a user gesture, and a successful call consumes the activation.
  WPT show-picker suites pass 129/129.
* stepUp()/stepDown() follow the spec: they throw InvalidStateError on
  non-numeric input types and step="any", honor the per-type default
  step and scale, round to the step grid, clamp to min/max, and
  serialize date, month, week, time and datetime-local values back to
  their canonical strings. WPT input-stepup 53/53 and time 32/32.
* The color input sanitizes through the CSS color parser: keywords,
  rgb() and #rgb shorthand normalize to lowercase six-digit hex, and
  surrounding whitespace is stripped.
* Label association follows the spec: label.control resolves the for
  attribute against the label's own tree to the first element with that
  id (null when it is not labelable or the attribute is empty),
  label.form returns the associated control's form owner, and .labels
  is a live NodeList.
* The WPT harness's testdriver bridge grants real user activation for
  simulated gestures, and the __nsWpt* hooks are inert outside the
  harness.
* Form constraint validation follows the HTML spec much more closely:
  ValidityState flags are computed for disabled and readonly controls
  (bars from validation affect willValidate, not the flags), valueMissing
  is suppressed on disabled/readonly controls, the pattern attribute
  compiles as a JavaScript regular expression with the v flag (invalid
  patterns are ignored) and applies to each address of a multiple email
  input, tooLong/tooShort fire only after a user edit as the spec's dirty
  value flag requires, and willValidate is false inside a datalist.
  WPT form-validation: patternMismatch, tooLong, tooShort, typeMismatch
  and badInput suites now fully pass.
* Live HTMLCollection/NodeList property semantics follow WebIDL: silent
  sloppy-mode failures and strict TypeErrors for read-only indexed and
  named properties, spec-compliant descriptors, expando support, and
  Object.keys listing only indices; moveBefore() is ParentNode-only;
  replaceChildren() queues a single mutation record; Node.isConnected is
  true for any node whose root is a document.
* JavaScript can be turned off: an "Enable JavaScript" toggle in
  Settings (and the NS_NO_JAVASCRIPT=1 environment variable) parses
  pages with scripting disabled, so noscript content renders, and skips
  script execution entirely.
* about:mozilla shows the maroon page every browser of this lineage
  owes its readers, and about:config opens the settings page.
* The status bar reads "Done" for a moment when a page finishes
  loading, as it always did.
* Popup blocking, in the Firefox 1 tradition: window.open only navigates
  when called within five seconds of a real user gesture (click, key
  press, touch), consumes that activation, and logs blocked attempts to
  the console. navigator.userActivation now reports the live activation
  state instead of constants.
* Ctrl+Enter in the address bar completes a bare name to www.name.com,
  Shift+Enter to .net and Ctrl+Shift+Enter to .org, as in classic
  Firefox.
* Ctrl+Shift+R and Ctrl+F5 reload the page bypassing the HTTP cache.
* Ctrl+D bookmarks the current page, with a matching "Bookmark This Page"
  menu entry, in the classic browser tradition.
* about:book — every browser of the lineage carries its Book.
* Updated the ns-pango subproject pin to the latest upstream commit.
* Optimized event dispatch throughput by lazily evaluating composedPath()
  arrays on demand using active dispatch paths.
* Added node-level listener filtering with NS_NODE_HAS_LISTENERS flag, skipping
  listener array iterations on intermediate DOM tree nodes without listeners.
* Bound standard Event prototype methods (preventDefault, stopPropagation,
  stopImmediatePropagation, cancelBubble, composedPath) directly on Event.prototype.
* Accelerated document.createElement with lowercase ASCII fast paths and
  ASCII-first element name validation.
* Optimized inline style property conversions (camel_to_kebab) and empty initial
  inline style updates avoiding intermediate GString allocations.
* Optimized dataset property lookups by matching target attribute names directly
  without repeated per-attribute string allocations.
* Bypassed redundant storage allocations and event dispatches when setting
  identical localStorage/sessionStorage values.
* Added HTMLDialogElement.showModal() standards compliance validating open and
  connected document state.
* Aligned structuredClone with specification requirements (argument validation
  and transfer options support).
* Optimized CSS.escape for simple identifiers and bounded selector and form
  ancestor traversals.
* Optimized DOM textContent and innerText get/set paths with zero-allocation
  string returns for empty and single text child nodes.
* Optimized DOMTokenList (classList) add, remove, and toggle with single-token
  fast paths avoiding token array and parser allocations.
* Accelerated DOM hierarchy validation in pre-insert checks and ancestor-or-self
  queries with O(1) leaf child checks and bounded traversals.
* Optimized DOM attribute operations (getAttribute, setAttribute, hasAttribute,
  toggleAttribute, removeAttribute) with zero-allocation lowercase ASCII fast paths
  and single-pass string conversion.
* Fast-path selector matching in Element.matches() and Element.closest() for simple
  class (.cls), tag (tag), and id (#id) selectors, avoiding full CSS selector AST
  allocations on delegated event lookups.
* Subtree getElementById queries leverage document root ID indexes and bloom filters
  prior to falling back to full recursive DOM tree traversal.
* CSS line-height unit calculations now cover all root font relative units
  (rem, rlh, rex, rch, rcap, ric), element font relative units (lh, ex, ch,
  cap, ic), viewport percentage units (vh, vw, vmin, vmax, vi, vb, svh, svw,
  lvh, lvw, dvh, dvw), and container query units (cqw, cqh, cqi, cqb, cqmin,
  cqmax) across text layout and painting.
* DOMTokenList (classList) optimizes add and remove operations to skip
  redundant attribute re-serializations and DOM mutation dispatches when the
  underlying token set is unchanged.
* AbortSignal spec compliance: AbortSignal.abort() and AbortSignal.timeout()
  generate standard DOMException instances (AbortError, TimeoutError),
  AbortSignal.any() accepts any iterable signal collection, and prototype
  chains correctly inherit from EventTarget.
* Norwegian regional Accept-Language configuration adds complete fallbacks
  across Bokmål (nb), Nynorsk (nn), and generic Norwegian (no) locales.
* Parser and layout loop safety improvements: bounded counter formatting
  buffers, guaranteed forward pointer progress in pseudo content resolution,
  unified depth-bounded ns_node_root tree traversals, and cycle-protected
  document order comparisons.
* Selection highlights the text it is actually on. The highlight was
  painted as one flat pass over the finished page, in document
  coordinates, after everything else had been drawn — so inside a
  scrolling box it landed wherever the text would have been unscrolled,
  spilled past the box it belonged to, and ignored the transforms and
  clips the glyphs themselves were drawn under. It is now drawn where the
  text is drawn, from a range table computed once per frame and looked up
  per box, so it inherits that box's scroll offset, transform and clip by
  construction. It also goes down before the glyphs rather than over them,
  which is what lets `::selection` carry an opaque background without
  washing the letters out. Selection hit-testing gained the two things the
  click path already had: it adds a scrolling ancestor's scroll offset as
  it descends, so a click inside a scrolled `<div>` selects the line under
  the pointer instead of the line that would be there at scroll zero, and
  it stops at a box that clips its children, so a point below an
  `overflow: hidden` container no longer reaches the content clipped out
  of it.
* `user-select` and `::selection` are read from where the style is. Both
  were looked up on the inline box's own `style`, which inline boxes do
  not carry — the style lives on an ancestor — so the pointer was always
  null and both properties were silently ignored: `user-select: none` text
  copied anyway, and a page's `::selection` colours never appeared. Both
  now walk to the nearest ancestor that has a style, the same way the text
  painter finds its font.
* Copied text reads like the page. Every inline box ended with a newline,
  so a paragraph broken into runs by a `<b>` or an inline-block came out
  one word per line; a `<br>` — which layout carries as U+2028 — came out
  as nothing at all. A line break is now emitted where a block boundary
  is, U+2028 and U+2029 become newlines, and the zero-width characters
  `<wbr>` leaves behind are dropped. Text under `user-select: none` is no
  longer collected at the ends of a range, only in the middle of one.
* Double-click selects a word, triple-click selects the block. Both
  gestures previously did what a single click did. Word edges come from
  the shaper's own break attributes rather than an ASCII rule, so they
  hold for scripts that do not put spaces between words. Shift-click
  extends the existing selection from its anchor instead of dropping it,
  and a drag that selected text no longer activates the link it ended on —
  releasing the mouse after selecting a sentence containing a link used to
  navigate away.
* A page can see and set the selection it is showing. `getSelection()`
  reported an empty, collapsed selection no matter what was selected on
  screen, because nothing ever told the JavaScript engine what the
  selection was; `document.execCommand` answered false to everything and
  `navigator.clipboard.write` was absent. The page selection now flows
  into the engine on every change, so `toString()`, `type`,
  `isCollapsed`, `rangeCount` and the range's `getBoundingClientRect()`
  describe the real one; `execCommand` performs `copy`, `cut`,
  `selectAll` and `unselect`, with `queryCommandSupported` and
  `queryCommandEnabled` agreeing about them; and `clipboard.writeText`
  and `clipboard.write` reach the system clipboard by way of an
  `X-Clipboard` flag on the render response, which the shell answers with
  a `/clipboard` fetch from the renderer. Reading the clipboard stays
  refused — there is no permission prompt behind which to put it.
* The heading of `about:nordstjernen` names the browser's version and
  nothing else. It carried the JavaScript engine's version beside it, which
  told a reader looking for the browser's own version that there were two
  numbers to choose between; QuickJS is still listed under *Version &
  libraries* further down the same page, next to lexbor, Pango, SQLite and
  the rest, which is where a reader goes looking for it.
* The heading drops its tagline too. *The unique, legendary web browser*
  sat between the version and the sentence that says what the browser is,
  making a reader read past an advertisement to reach the description.
* A custom property can say what it holds. `@property` was parsed for its
  `inherits` and `initial-value` descriptors and nothing else: the `syntax`
  descriptor was read past, so the one thing the rule exists to declare —
  the grammar its value has to match — was never checked, and
  `CSS.registerProperty` was absent entirely, which is how most of the
  libraries that use registered properties reach for them. Both now go
  through one grammar: `src/css_prop_syntax.c` parses a `<syntax>` string
  into its alternatives and multipliers and matches a value against it,
  including the arithmetic, so `calc(7in - 12px)` is a `<length>` and
  `calc(5px + 10%)` is not, and so is the computational-independence rule
  that makes `10em` a legal length in a stylesheet but not as an initial
  value. A rule missing `syntax` or `inherits`, or carrying an
  `initial-value` its own syntax rejects, is now dropped rather than half
  honoured, and a declaration whose value does not match the registered
  syntax falls back to the initial or inherited value instead of being
  taken at face value. `CSS.registerProperty` throws the errors the API is
  specified to throw — `SyntaxError` for a name, syntax or initial value it
  cannot accept, `InvalidModificationError` for a second registration — and
  the CSSOM grew `CSSPropertyRule`, so `name`, `syntax`, `inherits` and
  `initialValue` read back off the rule.
* Viewport units inside a frame measure that frame. `vw`, `vh`, `vmin`,
  `vmax` and their small/large/dynamic spellings resolved against the
  top-level window wherever they appeared, so a 200x100 iframe laid its
  `100vw` box out at the width of the whole browser. The cascade now
  swaps in the frame's own viewport while it walks a nested document,
  the way the media-query evaluation already did, and only when the
  frame's size is actually known — from its `width`/`height` attributes,
  an inline size, or the last layout — so a frame whose size has not been
  measured yet keeps the behaviour it had rather than guessing at
  300x150. `data/fixtures` aside, a 200x100 `<iframe>` whose content asks
  for `100vw` by `50vh` now lays that box out at 200x50.
* A registered custom property computes its value instead of carrying the
  text it was written with. `<length>` arrives in pixels whatever unit it
  was authored in and whatever the element's font size is, a
  `<length-percentage>` that mixes the two serializes as the `calc()` the
  CSSOM specifies, `<angle>` lands in degrees, `<time>` in seconds,
  `<resolution>` in `dppx`, `<integer>` rounded, `<color>` as `rgb()` with
  `currentcolor` resolved against the element's own colour, `<string>`
  requoted, and a `<transform-function>` with its arguments computed the
  same way. The computation runs once the element's font metrics are
  known, so `--x: 14em` on a ten-pixel element is `140px` and an inherited
  value keeps the number its parent computed.
* A property registered through `CSS.registerProperty` now restyles the
  page. Incremental restyle skips a pass when no stylesheet has changed,
  and a registration changes no stylesheet, so a property registered from
  script had no effect until something else happened to dirty the tree.
  The registration is part of the signature that decides whether the pass
  can be skipped.
* `@counter-style` rules with a name no counter style may take — `none`, a
  CSS-wide keyword, or one of the six predefined styles the spec forbids
  overriding — are dropped instead of entering the stylesheet, and
  `CSSCounterStyleRule` reports its `name`.
* The CSS tokenizer decides what starts an identifier the way the Syntax
  specification does. A `-` was treated as the beginning of a name whatever
  followed it, so the subtraction in `calc(7in - 12px)` tokenized as an
  identifier rather than an operator; a hyphen now only starts a name when
  a name character, a second hyphen or an escape follows it, and the same
  rule governs the unit after a number and the name after `@`.
* The page itself snaps. `scroll-snap-type` worked on scroll containers
  only, which left out the arrangement almost every page that asks for
  snapping actually uses: full-height sections down the document, with the
  property on `html` or `body` and nothing overflowing in between. The
  document scroller is the one scroller that is not a box — the shell owns
  its offsets in a `GtkAdjustment`, and the renderer only learns them as the
  coordinates it is asked to paint from — so the snap positions its
  descendants offer were never consulted. The solver no longer derives the
  snapport from the scrolling box: it takes one, so the viewport can supply
  its own, and the renderer resolves the proposed offset against the root
  element's `scroll-snap-type` on the way into a frame and returns the
  snapped one to the shell on the render response, the channel
  `scrollIntoView` and fragment navigation already use to move a tab's
  scroll position. Every source of document scrolling therefore snaps — the
  wheel, the scrollbar, the keyboard — because each ends in a frame rendered
  at a new offset, and it works the same in process-per-tab and
  `--single-process` because both drive the same renderer service.
  `scroll-padding` on the root insets the viewport snapport as it insets a
  box's, `mandatory` and `proximity` keep their meanings, and the horizontal
  axis now rides back beside the vertical one. `html` is the root element
  and `body` is honoured as a source too, matching how the root's `overflow`
  is already read here. Verified on
  `data/render-tests/scroll-snap-viewport.html`, four sections of `100vh` in
  a 953-pixel viewport: proposed offsets of 100, 600 and 1400 resolve to
  953, 2000 to 1906 and anything past the end to 2859, while
  `scroll-snap.html`, whose snapping is all inside boxes, and the ordinary
  layout pages resolve to no snap and scroll exactly as before.
* `Ctrl+P` prints in the default process-per-tab mode. Printing paginates
  in the renderer and drew onto cairo recording surfaces, which cross no
  process boundary, so every window that was not started with
  `--single-process` — which is every window, by default — answered
  *Nothing to print*. The renderer now rasterises each finished sheet and
  writes it into the runtime directory the way the page export already
  hands a file across, and the shell loads the sheets back and feeds them
  to the same `GtkPrintOperation` as before, dividing out the scale they
  were rendered at. Pagination, `@media print`, `@page` and the `break-*`
  properties are the single code path they always were; single-process
  printing still hands the recording surfaces over untouched, so it keeps
  printing vectors.

1.0.23:
======
* The browser prints. `Ctrl+P`, or *Print…* in the menu, lays the page out
  for paper and hands the sheets to the operating system's own print
  dialog through `GtkPrintOperation` — CUPS on Linux, the Win32 printer
  dialog on Windows, the Cocoa panel on macOS — so no printing code is
  written per platform and no dependency is added. The sheets are cairo
  recording surfaces, which cross no process boundary, so the print
  action needs the in-process renderer: it works under
  `--single-process` (or `NS_SINGLE_PROCESS=1`) and reports *Nothing to
  print* otherwise. `--dump=print:FILE` renders the same pagination to a
  multi-page PDF from any mode and needs no printer.
* The engine gained the parts of CSS a printer needs. `@media print` now
  matches — the media type was hardcoded to `screen`, so a page's print
  stylesheet was simply ignored. `@page` sets the sheet size from a name
  (`A4`, `letter`, `legal`, `ledger`, the A/B series), from one or two
  lengths, or from `portrait`/`landscape`, along with its margins.
  `break-before`, `break-after` and `break-inside` — with the legacy
  `page-break-*` spellings mapping onto them and `always` becoming `page`
  — decide where a sheet may end. A sheet is cut at a forced break when
  one falls before the page is full; otherwise the cut is pulled up above
  any box it would split, which is every leaf box, every line of a
  paragraph, and anything asking for `break-inside: avoid`. Printing
  restores the on-screen layout afterwards.
  `data/render-tests/print-pagination.html` comes out as three A4 sheets
  with every card whole, the `@media print` paragraph swapped in for the
  screen one, and the forced break starting sheet three.
* `offsetLeft` and `offsetTop` are measured from the offsetParent again.
  Both returned a document coordinate, built from the margin box rather
  than the border box, so an element inside any positioned ancestor
  reported where it sat on the page instead of where it sat in its
  parent. CSSOM View asks for the distance from the offsetParent's
  padding edge, with a statically positioned `body` or root the exception
  every engine makes. A great many pages measure this way, and so does
  the `checkLayout` harness most of WPT's layout tests are written
  against — in the sibling GPL edition, where this was measured, fixing
  it plus the flex change below took `css/css-flexbox` from 653 to 1437
  of the same 3535 subtests.
* An absolutely positioned child of a flex container is placed where the
  flexbox specification says. It landed at the container's content-box
  origin whatever the container asked for; CSS Flexbox 4.1 gives it a
  static position from `justify-content` and its own `align-self`, as
  though it were the only flex item, and `flex-direction: *-reverse`,
  `flex-wrap: wrap-reverse` and `direction: rtl` each turn around the
  axis they govern. Vertical writing modes are not covered — flex layout
  itself is horizontal-only here.
* `flex-wrap: wrap-reverse` puts the first line last. Lines wrapped, but
  the cross axis was never turned around, so the first line stayed at the
  top and `align-content: flex-start` stayed at the top with it. The
  lines are now mirrored within the container after `align-content` has
  placed them, and each item within its line, which reverses
  `align-items: flex-start`/`flex-end` along with them.
* CSS Scroll Snap. `scroll-snap-type` on a scroll container, with
  `scroll-snap-align` on the things inside it, moves the container onto
  the nearest snap position once a scroll lands — from the wheel, and
  from `scrollTop`/`scrollLeft`. `scroll-padding` on the container and
  `scroll-margin` on an item inset the snapport and outset the snap area,
  both as shorthands and per side; `mandatory` always snaps, `proximity`
  only from within half a page. A wheel tick shorter than the gap between
  two snap positions still moves the reader forward rather than falling
  back to the one behind. `data/render-tests/scroll-snap.html` walks both
  axes. This is scroll containers only: the document scroller belongs to
  the window, not to a box, so `scroll-snap-type` on `html` or `body`
  does nothing yet.
* A regular expression whose `v`-flag class contains the empty string,
  `/[\q{}]/v`, no longer writes outside the string set it is building.
  The JavaScript engine is refreshed onto quickjs-ng 0.16.1, which
  carries that fix along with the iterator proposals — `Iterator.concat`,
  `Iterator.prototype.join`, `includes`, and the chunking proposal's
  `chunks` and `windows`, with `take` and `drop` now rejecting
  out-of-range limits — resizable externally managed ArrayBuffers, and a
  parser that no longer rescans the line to report an identifier's
  column.
* A processing instruction is parsed as one. `<?target data?>` produced a
  comment that the engine then took apart again by hand, guessing where
  the target ended; the HTML parser now implements the specification's
  own rules, so the node carries a real target and data, a target the
  specification disallows stays a comment, and serializing one writes
  `<?target data>` instead of dropping the target on the floor — which
  the XML parser's processing instructions had been doing all along.
  Two URL fixes come with the same refresh: a caret in a path is
  percent-encoded, and a URL that has userinfo but no host is rejected.
* Two paragraphs measuring the same words come out the same width. The
  text shaper cached a piece ending in a space together with the kerning
  the following word had induced on it, so "Type of" was laid out narrow
  after "Type A" had been drawn, and which paragraph came out wrong
  depended on what the process had already done. The shaper now asks
  HarfBuzz which pieces are safe to store.
* The bundled MP3 decoder and the WebGPU headers match their upstreams
  again — the headers move to wgpu-native v29.0.1.1, the release the
  build actually downloads.
* The third-party notices name every library in the binary. pl_mpeg and
  minimp3 are compiled into it and were listed nowhere; the wgpu-native
  headers were missing too; lexbor's `NOTICE` file, which Apache 2.0
  requires be propagated, was recorded as not existing.
* The build instructions install what the build requires. The
  Debian/Ubuntu, Fedora and openSUSE package lines omitted FFmpeg, which
  `meson setup` has refused to proceed without on Linux since inline WebM
  landed, so following them exactly produced a failing configure.
* The documentation stops pointing at files that are not there:
  `src/mobile.c`, `src/tab_worker.c`, `src/env.c`, `src/media.c` and
  `docs/ipc-http-experiment.md` were all cited by name. The mobile-site
  note described a per-host list the browser does not have — the choice
  is made once for the whole build — and the threading model still
  documented a per-tab worker thread that the move to process-per-tab
  removed.
* Every link to the project's own repository points at
  nordstjernen-web/nordstjernen-browser, its new home: the README badges
  and release-tag link, the AppStream metainfo, the Debian, RPM and Alpine
  packaging, the Java POM and Gradle metadata, and the build documentation.
  The Alpine recipe also follows the archive root GitHub names after the
  repository rather than the package, so the tarball it fetches for 1.0.22
  unpacks where the build looks for it, with a checksum to match.
* A distribution package built from a release tarball declares the FFmpeg
  libav\* libraries it needs. meson has required them on Linux and Windows
  since inline WebM landed, but the Debian control file, the OBS and Fedora
  spec files, the Alpine APKBUILD and the source-RPM recipe all still
  described them as optional, so each of those builds failed at configure
  time on a clean machine. The nightly container build no longer treats a
  missing FFmpeg as a reason to carry on either, and the Linux and Windows
  build guides list the packages.
* A package built where the build host has no network reaches the system
  Pango. ns-pango is cloned by meson at setup time, which an OBS worker, an
  sbuild chroot, a mock root and Alpine's build phase all forbid, so those
  recipes now pass -Dns-pango=disabled and build-depend on Pango itself.
* A source RPM carries a version rpm accepts and installs what it built.
  The generated spec spelled a development version with the hyphen rpm
  rejects, and hand-installed two of the four binaries with none of the
  runtime data, so the browser it packaged could not start a renderer or
  find its translations.
* The Debian tree has the changelog dpkg-buildpackage needs, and its rules
  file configures the build the way the packaging documentation says.
* The documentation index lists the architecture, iOS, extensions,
  vendored-engine and wpt-fast documents that were missing from it, and no
  longer points at two documents that are not there. The OBS packaging notes
  no longer describe a _service file the repository does not carry, and the
  HTML compatibility table describes what actually happens when an
  undecodable media element is clicked.
* The Android, iOS and Java hosts compile again. Each of them builds its
  bridge against the engine's headers with nothing on the include path but
  `src/`, and printing put `<glib.h>` and `print.h` into three of those
  headers — `libnordstjernen.h`, which is the one the engine installs,
  `renderer_serve.h` and `rproc_http.h`. `print.h` reaches on to cairo, the
  CSS engine and the layout tree, none of which those builds can see, so
  the Java bridge, the Android bridge and the Swift bridging header all
  stopped finding what they included while the engine itself, which has the
  full include path, kept building. Every print entry point moves to
  `print.h` beside the pagination it drives, and the three headers are
  self-contained again.
* The Android bridge attaches its in-process renderer again: the callback
  that hands one over began returning the connection the print path needs
  rather than a status code, and Android's still returned the status code,
  which its compiler rejects outright.
* The NetBSD build no longer rests on one package mirror. It took whatever
  `pkg_add` defaults to, which is `ftp.netbsd.org` over plain HTTP, and when
  that host refused connections every dependency failed to install and the
  job died before a compiler ran. It now names the CDN the NetBSD sets
  already come from first and that host second, and retries, so one mirror
  being down is no longer the end of the build.

1.0.22:
======
* A mouse or pointer event carries the window it was dispatched in.
  `UIEvent.view` is that window and every event the engine synthesised
  for a click, a drag or a hover reported null, which is a value no
  browser produces.
* A grid item placed by area name is aligned to its row. Items placed
  through `grid-template-areas` went down a layout path that never read
  `align-items` or `align-self`: each was put at the top of its row at its
  own height, where the default is to stretch. On lichess.org the lobby's
  start-button column stayed 179 pixels tall beside a 600-pixel
  neighbour, and the player counts pinned to its bottom edge came to rest
  on top of the buttons.
* A single flex line is as tall as the container says. A row flex
  container with a definite height has a line exactly that tall, and a
  stretched item gets that height whether its content fits or not. The
  line was sized to the taller of the container and its content instead,
  so one over-tall item dragged the whole line past the height the author
  asked for.
* A percentage inside `min()`, `max()` and `clamp()` is measured against
  the box rather than the viewport. These functions were folded to a
  single pixel value during parsing, when the only basis available was
  the viewport width, so the comparison ran against the wrong number: in
  a 400-pixel column `min(300px, 50%)` came out 300 instead of 200.
* A dialog opened from script renders, and a modal one is centred.
  `showModal()` and `show()` set the open attribute without telling the
  style engine, so the element kept the `display: none` it was matched
  with at parse time and had no box at all. The user-agent sheet now also
  carries the modal rule the HTML specification defines, and an
  out-of-flow box asking for an intrinsic height is no longer stretched
  between its top and bottom offsets.
* A grid track can be measured in any length unit. `grid-template-columns`
  understood px, %, fr, em and rem, and quietly dropped every track it
  could not read, which moved each remaining track one place to the left.
  lichess.org asks for five columns with a `1vw` margin at either end;
  three arrived, its `<main>` landed in a column with no room in it, and
  the whole site laid out zero pixels wide down a 26000-pixel page. Track
  lengths now go through the same reader as every other length, and a
  track list that still cannot be read is discarded whole rather than
  closed up, because a missing list leaves the columns to
  `grid-template-areas` while a shifted one leaves nothing standing.
* A positioned box answers the pointer in the layer it paints in. Hit
  testing ranked a box against its own siblings and nothing else, so a
  fixed, high `z-index` overlay never rose above content in another branch
  of the page even though the painter drew it on top: an overlay's button
  was visible and the content behind it took the click. Positioned boxes
  are now collected and tried in the order the painter flushes them, and a
  modal dialog in the top layer is tried before the document.
* An `<svg>` that paints nothing hands the pointer to what is under it.
  SVG hit-tests as `visiblePainted` -- a shape answers where it draws and
  nowhere else -- but the engine lays an `<svg>` out as one replaced box
  and let that box answer for its whole rectangle. chess.com stretches an
  `<svg>` of rank and file labels over the board, so a piece could be
  picked up and never put down: the labels swallowed the pointerup that
  ends the drag.
* An SVG `font-size` attribute survives the cascade. A presentation
  attribute is author style at the very bottom of the cascade, so a real
  declaration beats it but inheritance must not; the renderer read the
  attribute and then overwrote it from the computed style, which always
  has a font-size because font-size is inherited. Every `<text>` drew at
  the page's font size scaled by the viewBox -- chess.com's board
  coordinates came out four times their size and spilled across the board.
* A worker shares the storage of the page that started it. The worker
  runtime was built without a storage partition, and IndexedDB reads that
  partition to find the origin's databases, so every `indexedDB` call
  inside a worker threw "Storage is unavailable" and chess.com reported
  its opening database as unusable.
* `prefers-color-scheme` answers with the scheme the desktop is actually
  using. Nothing set it at all, so every window reported "light" however
  dark the desktop was: a site's dark stylesheet never applied. The shell
  judges the scheme by the luminance of the foreground colour the theme
  resolves for its window -- which holds for any theme, rather than only
  the ones that set GTK 3's `gtk-application-prefer-dark-theme` -- honours
  an explicit `color_scheme` setting over it, hands the answer to each
  renderer it starts, and re-evaluates when the theme changes underneath a
  running window. The internal pages -- start, about, settings, history and
  the error page -- gain the dark half they never had, and stop declaring
  themselves light-only.
* Text is laid out through three new ns-pango caches: the unicode break
  attributes, the items a paragraph was cut into, and shaping keyed on a
  word rather than on a run. Intrinsic sizing means the same paragraph is
  laid out for min-content, for max-content, for the real width and again
  to paint it, and the line breaker cuts a run wherever a line ends and
  shapes the piece again -- so a paragraph shared no cache entry even with
  itself. On this repository's own test page the shape cache now serves
  1512 lookups against 67 misses, the break cache 312 against 24 and the
  item cache 277 against 63. The layout dump is byte-identical to the one
  the previous pin produced.
* The status line behaves like a status line. It held a permanent row under
  the page saying "Done" for the life of every visit, and hovering a link
  wrote the URL there while moving off it wrote nothing -- so the last link
  the pointer touched stayed on screen indefinitely, naming a destination
  the cursor had left. It now floats over the bottom-left corner of the
  page, appears only while it has something to say, and clears when the
  pointer leaves a link or a load finishes. Notices the window raises
  itself -- a bookmark added, a session recovered -- fade after five
  seconds.
* The toolbar menu is grouped into tab, view, page and tool sections and
  gains Zoom In/Out/Reset, Full Screen, History and the two save entries;
  zoom, full screen and history had keyboard shortcuts but no visible
  affordance, and saving a page was reachable only by right-clicking it.
  Items whose action carries more than one accelerator name one explicitly,
  because GTK shows nothing when a shortcut is ambiguous. A popover menu
  also takes the height its items need: GtkPopoverMenu builds a section's
  separator after the popover has negotiated its size, so the last item was
  always clipped.
* The page zoom is shown beside the address bar while the page is scaled,
  and resets when clicked. Zooming said "Zoom 121%" in the status line for a
  moment and then left no trace, so a window could sit at any magnification
  with nothing on screen admitting it -- and 121% is where successive tenths
  land. The steps now follow the usual ladder: 90, 100, 110, 125, 150.
* The bookmark button says whether the page is bookmarked, carrying a hollow
  star that fills once the page is on the list, and the popover's action
  becomes "Remove this bookmark" where it would otherwise do nothing --
  adding a URL already on the list is a no-op, so pressing it a second time
  silently did nothing.
* Escape in the address bar reverts it to the URL the window is showing.
  It restored focus to the page but left whatever had been typed sitting in
  the bar, naming a page that was not on screen. Escape also closes the find
  bar, which its own tooltip already promised, and stops a load in progress.
  The connection indicator moves inside the entry, where the padlock
  belongs, and the title bar no longer reads "Nordstjernen 1.0.22 —
  Nordstjernen 1.0.22" on a page with no title of its own.
* A text field shows as much of its value as it has room for. An `<input>`
  was given a visible window of exactly as many characters as its `size`
  attribute names, and CSS that widened the control -- `flex-grow`,
  `width: 100%` -- only stretched the painted frame, so a field with room
  for sixty characters still scrolled its text away after twenty. The
  window now comes from the used content width: it grows when the box is
  wider than `size` asks for, and shrinks when a definite CSS width is
  narrower, where the value used to be painted straight through the
  control's own border.
* An inline-block, inline-flex or inline-grid sits on the line's baseline.
  Two things put it elsewhere: the shape rect handed to the shaper aligned
  the box's bottom margin edge to the baseline -- only the fallback CSS 2.1
  gives a box with no in-flow line boxes of its own -- and the placement
  pass then ignored the shaper's answer and pinned the box to the top of
  the line. A badge or button written inline with a sentence was drawn with
  its own text floating above the words either side of it, and the line box
  grew to cover the overshoot.
* A `#fragment` stays anchored while the rest of the page loads. The scroll
  position was computed once, from whatever layout existed at navigation
  time, so images decoding above the target pushed it down afterwards and
  the view landed short of the heading it was asked for. The target is held
  and its position re-applied until the document goes quiet or the reader
  scrolls away.
* A navigation that ends with nothing to render gets an error page whatever
  its scheme. Only `https://` failures had one, so a missing `file://` path
  came back 404 with an empty body and rendered as a blank white page --
  no heading, no URL, nothing to act on. The classifier has also stopped
  blaming the network for everything it does not recognise: an unmatched
  transport message falls through to the status code, and a file URL is
  described as a file rather than as an unreachable server.
* Resolving an `ex`, `ch`, `cap` or `ic` length no longer shapes four probe
  glyphs every time. The metrics oracle built a layout and measured `x`,
  `H`, `0` and the water ideograph on each call, and the cascade asks once
  per element a rule matches, so a stylesheet that sizes fields in `ch`
  paid for four layouts on every one of them. The answer depends on nothing
  but the family, size, weight and slant, so it is measured once per font
  and kept until the font map changes under it.
* An IndexedDB write no longer walks the origin's whole storage directory.
  Every `put` recomputed the origin's quota by opening each `.sqlite` file
  beside the current one, asking it for `page_count` and closing it again --
  a directory scan and a fresh SQLite connection per record written, inside
  the write transaction. A page that stores a burst of records stalled the
  browser in the filesystem for as long as the burst lasted: starting a game
  on chess.com left the main thread inside `CreateFile` and it never came
  back. Cache the siblings' total for five seconds; the current database is
  still measured live, so the limit is enforced as before.
* `document.styleSheets` includes the sheets a page links to, with their
  `href` and their rules. Only inline `<style>` blocks had a populated
  `CSSStyleSheet`; a `<link rel=stylesheet>` produced one with a null href
  and an empty `cssRules`, because the sheet was built from the element's
  own text content and a link has none. nrk.no went from 13 reachable rules
  to 1895. The engine keeps a reference to the CSS it already fetched for
  the cascade, so nothing is downloaded or stored twice.
* `getComputedStyle(el).cssFloat` reports the used float. The accessor read
  the declaration block directly rather than going through whichever
  `getPropertyValue` the object carries, so on a computed style -- which has
  its own -- it always came back as the empty string, while the equivalent
  `getPropertyValue('float')` answered correctly.
* Instantiating a module through the `WebAssembly` JS API runs the module's
  start section and nothing else. WAMR, built for a standalone runtime, also
  called `_initialize`, `__wasm_call_ctors` and `__post_instantiate` from
  inside `wasm_runtime_instantiate` -- but on the web those are ordinary
  exports the JS glue calls itself, after it has pointed its heap views at
  the instance's memory. Running them first meant an Emscripten module tore
  down on its own first WASI call: chess.com's analysis engine died in
  `environ_sizes_get` before `new WebAssembly.Instance` had returned.
* A finished keyframe animation keeps the value `animation-fill-mode`
  says it should. The engine sampled the last keyframe correctly, then threw
  the sample away: every getter the painter calls required the animation to
  still be running, so at the moment it ended the box snapped back to its
  specified value. The common `opacity: 0` plus a `fade ... forwards`
  animation therefore faded in and vanished again within one frame, and the
  content stayed invisible for the life of the page -- chess.com's bot
  gallery, which is exactly that pattern, was a set of empty boxes.
* `AbortSignal` is an interface object, not a bare namespace. It was a plain
  object carrying `abort()`, `timeout()` and `any()`, and the signals an
  `AbortController` hands out did not inherit from it, so `signal instanceof
  AbortSignal` -- the guard every fetch wrapper writes -- threw "invalid
  'instanceof' right operand" instead of answering. chess.com's RPC client
  turned that TypeError into a 500 and never issued its first request.
  `MessagePort` gains the same treatment in the window: it existed only in
  workers, so ports came back with no prototype at all.
* A grid container's max-content width is the sum of its columns, not the
  width of its widest item. Anything that shrink-wraps a grid -- a float, a
  table cell, an inline-grid, `width: max-content` -- was sized as if the
  columns were stacked, so the tracks overflowed the box they were given.
  bbc.com's "LIVE" flag is a floated two-column grid, and the headline
  beside it started inside the flag rather than after it.
* Flex and grid items measure their intrinsic sizes in the font they will
  actually be drawn in. The base size of a flex item and the min-content
  floor of a flex or grid item were measured against the item's own style
  rather than the style its text inherits, so text in a web font was sized
  by the fallback face. An item then got a base size a pixel or two under
  what the real font needs and wrapped mid-phrase however much room the
  container had -- dn.no's nav pills broke "DN Helg" and "DN i VM" across
  two lines inside a box wide enough for either.
* An absolutely positioned box with `width: auto` gets the shrink-to-fit
  width CSS 2.1 asks for -- its max-content size clamped to the available
  space and floored at min-content -- measured by shaping the text. It used
  to be guessed from a character count at 0.65em each, so every tooltip,
  dropdown, badge and popover came out at a width unrelated to its
  contents: a seven-character label was sized 81px where the text needs 63.
* Event-listener objects follow the Web IDL callback-interface algorithm.
  `handleEvent` is looked up for every dispatch, non-callable values and
  throwing getters are reported as uncaught listener exceptions, and generic
  `EventTarget` objects no longer discard object listeners. The focused DOM
  event test moves from three passing subtests out of six to all six.
* Checkbox and radio activation keeps the state required by HTML's legacy
  pre-activation and canceled-activation steps. `indeterminate` is a real
  cloned input state, a canceled radio click restores the previously checked
  group member, synthetic `click()` events are untrusted and cannot recurse on
  the same element, and the resulting `input` and `change` events are not
  cancelable. Three focused input tests move from 52/80 to 80/80 subtests.
* `CSSStyleSheet.insertRule()` and `deleteRule()` enforce their required
  arguments, while the deprecated but web-visible `addRule()` and
  `removeRule()` methods mutate both constructed and document sheets. The
  CSSStyleSheet interface test moves from 8/17 to 17/17 subtests.
* A worker scope gets the same JavaScript platform the page does.
  Workers were built from a hand-kept list of C-side globals and never
  ran the polyfill bundle, so `indexedDB`, `Headers`, `Blob`,
  `AbortController`, `AbortSignal`, `ReadableStream`, `WritableStream`,
  `TransformStream` and `caches` were all absent inside one. The bundle
  now runs in the worker too, up to the end of the IndexedDB section and
  no further -- everything past that point is DOM and window surface a
  worker must not have. Of the 27 globals a worker is expected to carry,
  14 were missing and 3 are: `FileReader`, `WebSocket` and nested
  `Worker`. chess.com's play page opened its database inside a worker
  and threw on the first line.
* `min-content` and `max-content` grid tracks size to their content
  instead of stretching like `auto`. A box with a definite width now
  contributes that width to min-content, an intrinsic track is measured
  against the space left once `minmax()` tracks are at their minimums
  rather than their maximums, a `min-content` track is never scaled below
  its content, and a grid container's own min-content is the sum of its
  columns rather than its widest child. Together these stop a nested grid
  -- chess.com's board -- from overflowing the panel beside it.
* An SVG with a `viewBox` but no width or height is sized the way CSS
  says: its ratio fitted inside the 300x150 default object size. It was
  rasterised into a square, so the artwork was letterboxed and then
  stretched into the page's box; Wikipedia's wordmark came out a smear.
* A declaration that uses `var()` no longer overrides the declarations
  that follow it. Such a declaration is held back until custom properties
  are known, and it was then re-inserted after every plain declaration in
  its block rather than at the place it was written, so it won every
  conflict with a later one. `color: var(--c); color: green` computed
  blue, `background: var(--c); background-color: red` computed blue, and
  `margin: var(--w); margin-left: 40px` kept the shorthand's margin. The
  New York Times sets `* { outline: var(--size) solid var(--accent);
  outline-color: #0000 }` -- an outline on every element that is
  transparent until something takes focus -- so the front page was drawn
  as a grid of blue boxes, one around every element on it. A held-back
  declaration now keeps its position in its block.
* A regexp search skips the positions that cannot start a match. A
  pattern without the sticky flag is compiled with a `.*?` prologue, so
  the matcher was re-entered at every index of the subject: `/^zebra/`
  walked all 880KB of a string to fail at the first assertion 880,000
  times. The search now reads what a match must begin with -- a start
  anchor, a single character, or a character class turned into a
  256-bit table -- and skips ahead with `memchr` or a table probe
  instead, the way V8's Irregexp does. A failing literal search over
  880KB drops from 5.6ms to 0.25ms, a leading character class from
  10.8ms to 0.35ms, a case-insensitive literal from 8.5ms to 0.85ms,
  and an anchored pattern from 6.1ms to nothing. Ten thousand
  `test()` calls that miss on a short string fall from 200ms to 2.2ms.
  A pattern that starts with an alternation is not covered and still
  runs as before. Verified by differential fuzzing: 40,000 random
  pattern/subject/flag combinations produce byte-identical `exec`,
  `replace`, `split` and `search` results before and after.
* The local `\p{RGI_Emoji}` tables are gone. Upstream quickjs-ng has
  since grown the general properties-of-strings machinery, which covers
  `RGI_Emoji` along with `Basic_Emoji` and the flag, tag, ZWJ, modifier
  and keycap sequences, and composes with the `v` flag's set operations
  -- so the vendored Emoji 17.0 sequence data, its generator and the
  local emit path were dropped for it.
* Grid items can be placed on named lines. A line named in the track
  list was parsed as a track, rejected, and dropped, so `grid-column:
  main` resolved to nothing and the item was auto placed, which collapses
  the layout of any page that names its lines. Names are now recorded and
  resolved, an area called `foo` also defines `foo-start` and `foo-end`,
  an end line repeating the start's name means the next line with that
  name, and an item with a column but no row keeps its column. chess.com's
  play page draws its board again.
* Headless `--viewport` takes `WIDTHxHEIGHT`. It read an integer and
  insisted the argument ended there, so `--viewport=1280x900` was dropped
  without a word and the page laid out at the default width. Anything it
  cannot read is now an error rather than silence.
* A page on an origin that does not speak QUIC no longer stalls for the
  whole connect timeout. Whenever libcurl was built with HTTP/3, every
  request asked for it, so the first hop to an origin that silently drops
  UDP on 443 waited out the 15-second navigation connect timeout (6 for a
  subresource) and returned a timeout rather than falling back. The
  timeout also counted as a connection failure, which parked the host in
  the unreachable cache for two minutes and failed every subsequent
  request to it -- so acid3.acidtests.org took 15 seconds to answer and
  then lost all of its subresources. Requests now ask for HTTP/2 and are
  upgraded to HTTP/3 by the alt-svc cache, the way an origin advertises
  it; `NS_FORCE_HTTP3=1` still asks for HTTP/3 outright. Acid3 loads in
  2.2 seconds instead of 15.5, and three seconds in it has run 65 of its
  tests rather than 12.
* Table cells centre their content vertically again. A cell with no
  `vertical-align` of its own fell back to the initial `baseline`, so in
  a row taller than the cell's own line the text sat at the top. Every
  browser's user-agent sheet gives cells `middle`, which is what pages
  written as tables expect. Cells now default to `middle`, and an author
  rule or a `valign` attribute still overrides it.
* An image is drawn inside its own borders, padding and margin. The
  painter placed the bitmap at the box's margin-box origin and gave it
  the content size, so a bordered image covered its own top and left
  borders and a margin shifted the picture instead of the box. Replaced
  content now starts where the content box starts, the way inline SVG
  and MathML already did, and the placeholder, alt text and drop shadow
  follow it.
* `OfflineAudioContext` renders audio instead of silence. Every `create*`
  method returned the same generic node, `connect()` recorded no edge,
  `start()` and `stop()` did nothing, `AudioBuffer` could not hold
  samples -- `getChannelData` minted a fresh zeroed array on every call --
  and `startRendering()` resolved a buffer of zeros. Nodes now carry their
  kind, the graph is recorded, buffers keep one array per channel, and
  `src/webaudio.c` renders oscillators, gain, a dynamics compressor, the
  RBJ biquad types, delay, wave shaping, constant sources and buffer
  playback. Rendering is mono, summed into every channel, and `AudioParam`
  automation is not applied. The context, nodes and buffers also brand
  themselves for `Object.prototype.toString`.
* The toolbar reads by colour again: back and forward green, reload blue,
  and a red stop button between reload and home that appears only while a
  page is loading. Stop marks the in-flight frame stale, ends the loading
  state and drops the busy cursor; it does not abort the network request.
  The title bar is shorter, the home button is set off from the address
  bar, and the security shield is drawn smaller than the buttons.
* `about:nordstjernen` lists the user agent, resolved the way a request
  resolves it.
* The start page is titled "Home" rather than "Nordstjernen", so its tab
  and window title say what the page is.
* The embedded ns-pango build no longer asks for link-time optimization.
  The rest of the tree links without LTO, so a clang build on Windows
  archived the fork as LLVM bitcode that the mingw linker could not read
  ("archive has no index" / "file format not recognized"). The subproject
  keeps `-O3` and the release `NDEBUG`.
* The CSSOM rule interfaces carry their real names and classes. Every
  interface the polyfill synthesises reported `name: "ctor"`, because the
  constructor was an anonymous function expression, and `@import` and
  `@keyframes` were plain `CSSRule` objects even though their `type` said
  3 and 7, so `instanceof` and `Object.prototype.toString` disagreed with
  `type`. They now get `CSSImportRule` and `CSSKeyframesRule`, `@namespace`
  and `@counter-style` get theirs, and the grouping at-rules that were all
  lumped under `CSSGroupingRule` get `CSSContainerRule`,
  `CSSLayerBlockRule` and `CSSScopeRule`.

Java
----
* The URL bar warned "Not encrypted" on every HTTPS page. Both the Java and
  the Android shell numbered the engine's transport-security states
  themselves and got them backwards -- 1 is a validated chain, not plain
  HTTP -- so a valid certificate showed the warning and an untrusted one
  showed the lock. They now follow `ns_security` and tell an untrusted
  certificate apart from an unencrypted connection.
* `java/pom.xml` builds the library with Maven: the same sources, the same
  manifest, and the jar, sources and javadoc artifacts, plus the metadata a
  public repository needs and a `release` profile that signs them and
  publishes to the Maven Central portal. `build.gradle` grows the matching
  `maven-publish` block, so `gradle publishToMavenLocal` and `mvn install`
  produce interchangeable artifacts, and it reads its version back out of
  `pom.xml` so the number lives in one place.
* `RemoteBrowser` spoke about a third of the renderer's control protocol. It
  now covers transport security and the server address, the live page size
  the render headers carry, the scroll position a page asks for (anchors,
  `scrollTo`, focus), camera prompts, window actions, overflow scrolling,
  in-page scrollbar dragging, `contextmenu` delivery, file drops, page dumps,
  the focused editable, idle ticks, caret blinking, and back/forward-cache
  traversal. `RemotePage` grows the `text`, `links`, `linkAt`, `dump`, `eval`
  and `renderToFile` it always claimed to mirror from `Page`, and `links`
  becomes a `/dump` kind so it has an endpoint to reach.
* Both clients had their own copy of a JSON reader that found a key anywhere
  in the document, including inside a string value. They now share one that
  only matches a quoted token immediately followed by a colon. Frames convert
  the renderer's BGRA to the raster's ARGB in one bulk copy rather than a
  per-pixel loop.
* The Swing browser uses all of it: a lock or warning beside the URL, wheel
  notches offered to the scroller under the pointer before the page,
  draggable in-page scrollbars, pages that draw their own context menu,
  camera prompts, page-source and layout/network/performance inspectors,
  History and Settings entries, files dropped onto the page, a blinking
  caret, and several windows (`Ctrl+N`, or `Ctrl+Shift+N` for a private one
  whose renderer keeps no cookies, cache or history) each with its own
  renderer process.

Android
-------
* The app had a back stack but no forward, no find-in-page, and no way to
  select page text -- and it silently dropped the WebGL and camera
  permission requests the engine raised, so a page asking for either got
  neither a prompt nor an answer. The JNI bridge now carries find, selection,
  favicons, transport security, both permission prompts and their
  resolutions, media resolution, PDF export, `contextmenu` delivery, `eval`,
  the scroll position a page asks for, and viewport changes; it also stops
  leaking the camera, audio and window-action strings on every rendered
  frame.
* The shell grows a forward button and a real history list that survives
  process death, a find bar, long-press-to-select with a copy/share action
  bar, a lock or warning at the head of the URL bar, and back/forward that
  reuses the renderer's back/forward cache instead of refetching.
* Rotation no longer refetches the page: the open document is re-laid out at
  the new viewport, so scripts, form state and the reading position survive
  turning the device.
* Platform integration: sharing a page or a selection, pull-to-refresh,
  printing through the system print service (Android's Save as PDF), pinning
  a page to the launcher, static app shortcuts, handling shared text,
  `WEB_SEARCH` and `PROCESS_TEXT` intents, and handing media the engine
  cannot play inline to another app.

CSS
---
* `prefers-color-scheme` and `prefers-reduced-motion` were hardcoded to
  `light` and `no-preference` with no way to change them.
  `ns_browser_set_color_scheme` and `ns_browser_set_reduced_motion` let an
  embedder mirror the platform's theme and animation settings into the
  cascade; the Android shell follows the system dark theme and the "remove
  animations" accessibility switch through them.

Text layout
-----------
* Desktop builds shape text through ns-pango, a fork of Pango carried as a
  meson subproject, instead of the system Pango. Pango keeps no cache that
  outlives a `PangoLayout`, so the same bytes were shaped by HarfBuzz once to
  measure an inline run and again to paint it, and a table cell was shaped
  for `min-content`, for `max-content` and once more to lay out. The fork
  caches finished glyph strings process-wide -- keyed on the font, bidi
  level, gravity, script, language, analysis and show flags, text transform,
  OpenType features and the item bytes -- and caches
  `pango_context_get_metrics` per font description, which resolving
  `line-height: normal` asks for on every inline run. On a table-heavy page
  the cache serves 92% of shaping requests and cuts layout time 24%; a
  text-heavy page falls 13%. Every symbol in the fork is renamed, because
  GTK loads the system Pango into the same process and GObject aborts when
  two libraries register the same type name. Android and iOS keep the system
  Pango, which has the backends they need, and `src/ns_pango_names.h` maps
  the renamed API back for them. Rendering is unchanged: the fixture smoke
  set matches its baselines and a corpus covering RTL and bidi, CJK, the
  white-space modes, intrinsic sizing, spacing, tabs, ellipsis, columns,
  inline atomics, decorations and font features renders byte-identically on
  both paths.

1.0.21:
======

Media and images
* The vendored pl_mpeg no longer reads past a frame plane. Half-pel motion
  compensation samples `s[si + 1]`, `s[si + dw]` and `s[si + dw + 1]`, but
  `plm_video_process_macroblock` bounds only `s[si]`, so a macroblock on
  the bottom row reads up to one row plus one byte beyond the plane it
  samples -- absorbed by the next plane for interior planes, and off the
  end of the allocation for the last one. This is reachable from page
  content: `ns_video_player_new` hands an MPEG-1 `<video>` body to
  `plm_create_with_memory`, and `ns_video_backend_next` decodes it. Fuzzing
  the decoder under AddressSanitizer with mutated streams reported it as a
  heap-buffer overflow read. The three frames are allocated as one chunk,
  which is now padded by that overshoot and zeroed, so the read stays
  inside the allocation and a corrupt stream decodes deterministically.
  Valid video is unaffected: no bound is tightened, so no macroblock that
  decoded before is rejected now.
* Animated images decode as animations on the engine's own fetch path.
  `ns_image_decode_body` routed GIF, APNG and animated WebP to the
  animation decoder, but the two fetch handlers in `engine.c` -- the ones
  headless rendering and the browser's own image pass use -- called
  `ns_image_decode_bytes` instead, which only ever returns a still frame.
  An animated image fetched through those paths therefore froze on frame
  one. Both now go through `ns_image_cache_insert_encoded`, and the
  still-versus-animated decision lives in one function rather than three
  copies that had already drifted.

Media capture and WebRTC
* `MediaStream` and `MediaStreamTrack` are constructors, and the streams
  and tracks `getUserMedia` hands back are instances of them, so
  `stream instanceof MediaStream` holds and `new MediaStream([track])`
  works. They were plain object literals with the right methods, which
  passes a duck-typing check and fails everything else.
* `RTCSessionDescription` and `RTCIceCandidate` exist. Signalling code
  wraps the objects it receives before handing them to the peer
  connection, so their absence stopped a session at the first offer.
  `RTCIceCandidate` rejects an initialiser carrying neither `sdpMid` nor
  `sdpMLineIndex`, as the specification requires.
* `RTCRtpSender`, `RTCRtpReceiver` and `RTCRtpTransceiver` exist, with
  `getCapabilities` on the two that define it.
* `RTCPeerConnection` gains `addTrack`, `removeTrack`, `addTransceiver`,
  `getConfiguration`, `setConfiguration`, `restartIce` and the
  `generateCertificate` static, and `getSenders`, `getReceivers` and
  `getTransceivers` return what was added to the connection instead of
  always returning an empty array.
  This is API surface: there is still no ICE agent, no DTLS and no SRTP,
  so a connection never leaves the `new` state. What changes is that
  feature detection and object construction no longer throw partway
  through a page's setup code.

Adaptive streaming
* HLS and DASH play. `data/js/streaming.js` adopts any `<video>` or
  `<audio>` whose source is an `.m3u8` or `.mpd` -- by extension or by
  `type` -- parses the manifest, picks a rendition, and feeds segments
  through Media Source Extensions, which is how the sites that use these
  formats already expect to be served. HLS covers master and media
  playlists, `EXT-X-MAP` initialisation segments, `EXT-X-BYTERANGE`,
  separate `EXT-X-MEDIA` audio renditions, and live playlists, which are
  re-fetched on the target-duration cadence and merged by media sequence.
  DASH covers `SegmentTemplate` with either `SegmentTimeline` or a fixed
  segment duration, `$Number$`/`$Time$`/`$RepresentationID$`/`$Bandwidth$`
  substitution with `%0Nd` padding, `BaseURL`, and separate audio and
  video adaptation sets. Rendition choice prefers the highest bandwidth at
  1080p or below among the codecs the build can actually decode. The
  player keeps roughly thirty seconds buffered ahead of the playhead and,
  on `QuotaExceededError`, evicts everything more than ten seconds behind
  it and retries rather than giving up.
* `video/mp2t` is an accepted Media Source type. Browsers reject it
  because their Media Source pipelines take fragmented MP4 and WebM only,
  which is why HLS players written in JavaScript transmux MPEG-TS before
  appending. Appended bytes here go to libavformat, which demuxes
  transport streams natively, so the transmuxing step is wasted work and
  segments can be handed over as they arrive.

Media Source Extensions
* `navigator.mediaCapabilities.decodingInfo()` answered from a hardcoded
  substring list -- WebM, VP8, VP9, Opus and WAV -- so it reported
  `supported: false` for every MP4 and AAC configuration even though
  `canPlayType` reported `probably` for the same string. Adaptive players
  ask `decodingInfo` which rendition to fetch, so a browser that denies
  H.264 there selects nothing and never starts. Container and codec
  support now resolve through one shared table that `canPlayType`,
  `decodingInfo` and `MediaSource.isTypeSupported` all consult, and a
  configuration is supported only when every stream in it is -- audio and
  video both, not whichever one was inspected first.
* `MediaSource.isTypeSupported` is a native call rather than a
  round-trip through `document.createElement('video').canPlayType`, and
  answers are memoised. Adaptive players probe it hundreds of times while
  building the format ladder; each probe used to allocate an element.
  It also answers for the segmented containers only, as the specification
  requires, instead of inheriting `canPlayType`'s whole-file container
  list.
* A single failed `appendBuffer` no longer wedges a `SourceBuffer` for
  the rest of the page's life. Any native rejection set a `_quotaFull`
  latch that made every later append throw `QuotaExceededError`, and the
  latch cleared only on a successful `remove()`. Quota is now checked
  against the buffer's real byte count before the append is queued, so it
  throws `QuotaExceededError` synchronously the way the specification
  says and the way players expect when they run their eviction path; a
  genuine decode failure runs the append-error steps instead, ending the
  media source. A zero-length append is a no-op rather than an error.
* `SourceBuffer` reports `audioTracks`, `videoTracks` and `textTracks`,
  and `AudioTrackList`, `VideoTrackList` and `TextTrackList` exist as
  constructors.
* `MediaSource.readyState`, `sourceBuffers` and `activeSourceBuffers`,
  and `SourceBuffer.updating`, moved from per-instance properties to
  prototype accessors, where feature detection looks for them.
* `MediaSourceHandle`, `MediaSource.prototype.handle`,
  `MediaSource.canConstructInDedicatedWorker`, `ManagedMediaSource` and
  `ManagedSourceBuffer` are present.
* AC-3, E-AC-3, FLAC, ALAC, MP3-in-MP4 (`mp4a.69`, `mp4a.6b`) and the
  AAC object types beyond `mp4a.40` resolve to their decoders, and
  `video/quicktime`, `audio/aac`, `audio/flac` and `audio/wav` are
  recognised containers.
* The headless renderer builds a video cache, wires the Media Source
  callbacks, ticks the cache from the settle loop and forwards media
  events back to the document, so appended segments reach the demuxer
  there instead of every `appendBuffer` failing for want of a callback,
  and `video.buffered` reports the real demuxed range. Media Source
  behaviour is now reproducible from `--headless`.

Images and graphics
* Animated PNG plays. Wuffs already decoded APNG frames and the
  animation loop is format-agnostic, but the callers only routed GIF
  magic to it and the animation decoder itself hardcoded the GIF
  signature check and the GIF decoder, so a PNG was rejected inside the
  function meant to decode it. Both now use the same format detection
  the still path uses. An APNG is recognised as the spec defines it, by
  an `acTL` chunk before the first `IDAT`, so a still PNG never pays for
  the animation decoder. The decode-pipeline documentation had listed
  APNG as supported already; it is now accurate.
* The vendored Wuffs moves to v0.4.0-alpha.10, nine months newer than
  the alpha.9 the tree carried. The release adds the VP8 decoder, so
  lossy WebP -- the common case on the web -- now decodes through the
  memory-safe path instead of libwebp. `MODULE__VP8` was already set in
  the subproject's build flags, where it had been a no-op because the
  module did not exist in alpha.9. libwebp and libwebpdemux are left
  serving animated WebP and nothing else.
* gdk-pixbuf no longer decodes page images. Every format the web
  actually uses is already handled in-tree -- ICO, then Wuffs for PNG,
  GIF, BMP and JPEG, then libwebp, then libavif, then the in-engine SVG
  renderer -- so the pixbuf fallback had been reduced to TIFF, TGA, PPM
  and ICNS, none of which Chrome or Firefox render either. What it cost
  was the ability to know what parses untrusted bytes:
  `gdk_pixbuf_get_formats` enumerates loader plugins installed on the
  user's machine, so the set of decoders reachable from a web page was
  decided at runtime, varied per system, and could not be audited from
  the build. The decode chain now ends after SVG: an unsupported format
  fails to decode instead of falling through to a plugin. GTK 4 still
  depends on gdk-pixbuf for its icon theme, so a desktop build links it
  either way -- what goes away is the browser feeding it. The mobile
  builds, which never had it, are unaffected.
  `ns_image_pixbuf_supports_mime` is renamed `ns_image_supports_mime`.
* libavif is optional on the desktop builds too. It was a hard
  `dependency()` off the mobile path, so a desktop tree without it would
  not configure at all, even though every AVIF call site already sat
  behind `NS_HAVE_AVIF` and `image_avif.c` was already compiled
  conditionally. The new `avif` meson feature defaults to `auto`, so a
  host that has libavif is unchanged; `-Davif=disabled` drops it and
  AVIF images fail to decode like any other unsupported format. libavif
  pulls in a complete AV1 decoder for a format that is rare on the web.
  The README listed libavif as both required and optional; it is now
  listed once, as optional.
* `var()` resolves inside SVG presentation attributes. A custom property
  set by a stylesheet rule now reaches `r="var(--radii)"` or
  `fill="var(--tint)"`, so a class can retheme an inline icon's colour
  and geometry the way it does for ordinary CSS properties.
* `mask` is honoured on SVG elements. The referenced `<mask>` renders to
  an offscreen surface whose sRGB luminance becomes the alpha the
  element is composited through, so a white mask shows the element,
  black hides it, and a gradient fades it. Group opacity and masking
  combine.
* `marker-start`, `marker-mid` and `marker-end` draw their `<marker>` on
  path, line, polyline and polygon vertices. Vertices and their tangents
  come from the built Cairo path, so arcs and curves orient the same way
  straight segments do, and a mid vertex uses the bisector of its two
  tangents. `markerUnits="strokeWidth"` scales the marker with the
  stroke, `orient="auto"` and `auto-start-reverse` rotate it, and
  `refX`/`refY` are mapped through the marker's own `viewBox` before
  positioning.
* `vector-effect: non-scaling-stroke` keeps a stroke's width in device
  space instead of scaling it with the current transform.
* SVG is rendered by the engine instead of librsvg. `src/svg.c` walks
  the SVG DOM and paints it through the same Cairo surface, cascade and
  font stack that HTML uses, and `librsvg` is gone from the dependency
  list, the packaging manifests and the CI images. Inline `<svg>` was
  previously re-serialised to XML and handed to librsvg as an opaque
  raster, so the document's own stylesheet could never reach inside it:
  `fill: currentColor`, `svg .icon { fill: … }` and script-driven
  geometry changes were invisible. SVG elements now take part in the
  normal cascade, so `fill`, `stroke`, `stroke-width`,
  `stroke-dasharray`, `fill-rule`, `stop-color`, `text-anchor`,
  `paint-order` and the SVG geometry properties `x`, `y`, `cx`, `cy`,
  `r`, `rx`, `ry` are real CSS properties that inherit like the rest.
  Covered: paths including elliptical arcs and smooth-curve
  continuation, rect/circle/ellipse/line/polyline/polygon, `viewBox`
  and `preserveAspectRatio`, nested `<svg>`, `<g>`, `<use>`,
  `<symbol>`, `<switch>`, `<defs>`, linear and radial gradients with
  `href` inheritance, `spreadMethod`, `gradientUnits` and
  `gradientTransform`, `clipPath`, group opacity, dashing, and `<text>`
  shaped through Pango. A standalone `.svg` document sizes to the
  viewport rather than to a 300x150 default. Android and iOS, which
  dropped librsvg with the rest of the desktop stack, gain SVG for the
  first time.

CSS
* `text-decoration-color` reaches the painted line. The colour was only
  read from the *block's* style, never from the inline run that carries
  the decoration, so an underline set on an `<a>` was always drawn in
  the text colour -- and a fully transparent one, the idiom behind every
  "underline grows in on hover" teaser, was drawn as a solid line. On
  Tidens Krav and the other Amedia fronts that put an underline under
  every headline and nav link. The decoration attributes now carry the
  style of the element that turned them on, so
  `text-decoration-color: #e00` paints red, and a decoration whose
  resolved colour is fully transparent is not emitted at all. A
  decoration propagated from an ancestor still paints in the ancestor's
  colour, as the spec requires.
* A flex item that is itself a flex or grid container re-aligns its own
  children after the cross-axis stretch resizes it. The item laid its
  children out at its content height, and the stretch then overwrote
  that height in place without a second pass, so anything the item
  centred or bottom-aligned stayed where the pre-stretch height had put
  it. VG's masthead is the shape that shows it: a 56px-tall `header`
  flex row, a logo link inside it that is a flex container with
  `align-items: center`, and a 24px logo that rendered flush against the
  top of the bar instead of centred on it. The column-flex path already
  re-ran layout for a resized item; the row and wrapped-row paths now do
  the same, and only when the stretch actually changed the height.
* A `container-type: inline-size` (or `size`) element no longer sizes
  itself from its own contents. CSS Contain 3 gives such an element
  inline-size containment, so its intrinsic inline sizes are computed as
  if it had no children; the engine measured the children anyway. On a
  page whose container queries feed back into the container -- headlines
  sized in `cqw`, the pattern VG, Aftenposten and the other Schibsted
  fronts use -- that closed a loop: wide contents made the container
  measure wide, `cqw` then resolved against the inflated width and made
  the contents wider still. VG's lead teaser laid out 1245px wide inside
  a 734px column and its headline computed to 276px where the site asks
  for 157px. The three intrinsic-width paths (`measure_natural_width`,
  `measure_min_width`, `estimate_natural_width`) now return zero content
  contribution for such a box, so an explicit `width` still wins and a
  flex or grid item shrinks to the space its parent gives it.
* A square border is painted inside its border box rather than centred
  on the edge. Each side was stroked along the border-box boundary with
  the line width set to the border width, and Cairo centres a stroke on
  its path, so every bordered element rendered half a border wider than
  it laid out on each side -- a 4px border occupied 6..9 and 60..63
  where the box model puts it at 8..11 and 58..61. Layout was always
  right; only the paint was wrong, so borders overlapped whatever sat
  next to them. Rounded borders and border-image already inset
  correctly and are unchanged.
* An `<iframe>` becomes visible as soon as its document loads, on a
  quiet page as well as a busy one. The UA sheet hides frames until the
  engine stamps `data-nd-frame-loaded` on them, but that stamp is
  written by the loader rather than through the scripted attribute
  path, so it never invalidated style. The frame kept the cached
  `display: none` and produced no box at all — its document parsed and
  its scripts ran, entirely unpainted — until some unrelated mutation
  happened to force a restyle. Pages with continuous script activity
  masked it; a page whose only content was a frame never showed it. The
  three places that add or remove the attribute now mark it dirty.
* Inline atomic boxes contribute their full height to the individual
  wrapped line that contains them. Multi-line form controls and table
  cells now reserve the correct vertical space instead of allowing later
  lines to overlap following content, fixing the Google footer position.
* Inherited properties set on the root element reach the rest of the
  page. The UA stylesheet declared `color`, `font-family`, `font-size`
  and `line-height` on `html, body` together, and a UA declaration on
  `body` outranks inheritance from `html` — so a page styling only
  `html` (`html{font-family:"Helvetica Neue","Segoe UI",Arial,
  sans-serif}` on lite.duckduckgo.com) had its font, colour and size
  dropped at `body` and rendered in the UA serif default. The
  declarations now sit on `html` alone and `body` inherits them.
* A concrete font family is used when the system actually has it.
  `Arial`, `Helvetica`, `Segoe UI`, `Roboto` and the SF Pro names were
  rewritten to generic `sans-serif` unconditionally, which resolved
  through fontconfig to whatever the default sans happened to be —
  Noto Sans rather than the requested Segoe UI or Arial. Each name is
  now resolved against the installed families first, and substituted
  by `sans-serif` only when it is missing.
* `calc()` serializes per CSS Values 4 instead of being echoed back as
  authored. A typed math sum — one coefficient per unit, sitting beside
  the px/pct/em/rem value layout uses — sums terms of the same type,
  folds absolute lengths, angles, times, frequencies and resolutions to
  their canonical unit, and distributes products and quotients by a
  number. A sum that cannot reduce to a single term serializes sorted:
  number, then percentage, then dimensions in ASCII-alphabetical unit
  order. `calc(1px + 1%)` is `calc(1% + 1px)`,
  `calc(1px + 2em + 3rem + 4%)` is `calc(4% + 2em + 1px + 3rem)`,
  `calc(2 * (1px + 1em))` is `calc(2em + 2px)`, and a single-argument
  `min()`/`max()` reduces to `calc()`. The quad shorthands serialize the
  same sum rather than dropping every term but px, so
  `margin: calc(1px + 1em) 2px` no longer reads back as `1px 2px`.
  Comparisons that need layout, such as `min(20px, 10%)`, still stay as
  authored.
* `border-image` is implemented (CSS Backgrounds 3): the five longhands
  (`border-image-source`/`-slice`/`-width`/`-outset`/`-repeat`), the
  `border-image` shorthand and its `-webkit-` alias parse, cascade,
  serialize canonically and reach `getComputedStyle`; the `border`
  shorthand resets them. The painter nine-slices the source — raster
  `url()` images and gradients alike — honouring `fill`, percentage and
  number slices, `auto`/length/percentage/number widths, outsets and all
  four `stretch`/`repeat`/`round`/`space` tiling modes, and replaces the
  element's border style while it renders.
* Media Queries Level 4: the heuristic matcher is replaced by a real
  evaluation engine (`src/css_media.c`) with grammar-complete parsing
  (range syntax, boolean context, nested conditions, `and`/`or`/`not`,
  general-enclosed), Kleene three-valued logic and CSSOM media-list
  serialization (`not all` for unparseable queries). Iframe documents
  evaluate against their own viewport, `matchMedia` and
  `CSSMediaRule.media` expose the serialized form, `CSSMediaRule.media`
  is a real `MediaList`, and changing a `media` attribute restyles.
* The native `sheet` / `document.styleSheets` stubs that shadowed the
  real CSSOM are gone. `style.sheet.cssRules` now returns the parsed
  rule tree and `style.sheet === document.styleSheets[i]` holds.
* A script read of a resolved value flushes every pending mutation, not
  just the first one in the task. `getComputedStyle`,
  `getBoundingClientRect`, `offsetWidth`, `scrollIntoView` and the rest
  force a synchronous reflow whenever the document is dirty; the
  wall-clock interval and the oscillation dampener now apply only to the
  rendering tick, where they belong. Mutating a style and reading it
  back in the same task returns the new value, and `:has()`
  invalidation, inset resolution and stylesheet insertion are observable
  immediately.
  Two gaps this makes visible, which the frozen styles had been hiding:
  `scrollWidth`/`scrollHeight` are wrong on inline-level boxes
  (`inline-block`, `inline-flex`, `inline-grid`), and `attr()` is
  substituted when generated content is rendered but not when
  `getComputedStyle().content` is serialized.
* Cascade layers are ordered as a tree rather than by first-declaration
  order across the whole document: sublayers sort inside their parent,
  a layer's own declarations act as its implicit final sublayer, and
  nested anonymous layers stay nested instead of escaping to the top
  level.
* The incremental restyle pass identifies stylesheets by a parse-time
  serial instead of by address. A reparsed `<style>` reusing the freed
  block of the sheet it replaced used to look unchanged, which froze the
  page at stale styles.
* `@scope` preludes are parsed against the grammar and invalid ones drop
  the rule; the prelude is serialized canonically.
* `StyleSheet.media` is a live `MediaList` that writes back to the
  owner node's `media` attribute, and `ShadowRoot.styleSheets` is empty
  for a disconnected tree.
* CSS Display Level 3: `display` is a structured computed value — outer
  type, inner type, list-item flag and layout-internal kind — resolved
  once in the cascade instead of a keyword string that layout, paint and
  the CSSOM each re-read with `strcmp`. Multi-word canonical forms now
  reach layout, so `display: flow-root list-item` keeps its box instead
  of losing it; blockification of floated and absolutely positioned
  boxes has one implementation rather than three; `-webkit-box` and
  `-webkit-inline-box` map to flex and inline-flex.
* Anonymous table boxes are generated around any run of table-internal
  siblings, per CSS 2.1 17.2.1, so `display: table-row` and
  `display: table-row-group` outside a table lay out as tables instead
  of collapsing into the surrounding inline content.
* CSSOM: declaration blocks are canonicalized, rule mutations apply
  synchronously, constructed stylesheets are backed by live rules,
  at-rules are exposed on declarations, and shorthand serialization
  covers the quad shorthands, `all` and the complete shorthand
  families.
* `getComputedStyle` resolved values: insets absolutize against the
  correct containing block, static insets follow the writing mode,
  automatic minimum sizes resolve, and pseudo-element styles compute.
* Declaration grammar is enforced: values with unbalanced brackets or
  quotes, stray `!` or `;`, out-of-place `auto`/`normal`, negative
  values on non-negative properties, or transform functions with bad
  units are dropped instead of being half-parsed.
* `content-visibility: hidden` applies size containment, and
  `writing-mode: vertical-rl/lr` with `text-orientation`
  `upright`/`mixed`/`sideways` measures and paints vertical inline runs.
* Flexbox honours the automatic (content-based) minimum size, and
  column stretch no longer double-counts item margins.
* Media queries inside a frame evaluate against the frame's own size,
  not a 300x150 guess. The viewport pushed while collecting a frame's
  stylesheets came from the frame's inline `style` attribute or its
  `width`/`height` content attributes, so a frame sized by a stylesheet
  rule -- `iframe { width: 100% }`, the common responsive-embed pattern --
  was measured as 300x150 and its `@media (min-width: ...)` blocks
  resolved against a size the frame never had. Layout now records each
  frame's content box, collection prefers it over the default, and when
  the recorded size disagrees with the one a viewport-dependent frame
  sheet was collected under, style and layout run once more so the frame
  settles on its real size. Frames whose CSS carries no width, height,
  aspect-ratio or orientation query never trigger the extra pass. Acid3
  goes from 98/100 to 99/100.
* A frame document's own stylesheet can style its root element. Sheets
  inside an iframe are rewritten to be scoped to the frame's root, and
  every selector whose subject was not literally `html` or `:root` got a
  descendant combinator — so `* { … }` or `.cls { … }` in a framed
  document matched everything inside the frame except the frame's own
  `<html>`, and `getComputedStyle` on that element reported no value for
  any property. The scope marker now also attaches directly to the
  subject compound, and lands before a pseudo-element rather than after
  it. Shadow scopes are unchanged: a shadow host is still not styled by
  its own shadow tree. Acid3 goes from 97/100 to 98/100.
* `getComputedStyle(el).someUnknownName` is `undefined` rather than the
  empty string. The proxy in front of a computed declaration answered
  every string key through `getPropertyValue`; its `has` trap already
  distinguished supported properties from unknown ones, and `get` now
  draws the same line. jQuery's `css()` returns
  `computed.getPropertyValue(name) || computed[name]` and expects
  `undefined` for a property the engine does not know.

Scripting
* Removed the IE-only `attachEvent` and `detachEvent`. They were exposed
  on Element, Document and Window as no-op stubs that returned true and
  registered nothing. Libraries still feature-detect them to select a
  legacy path: RequireJS, finding a native-looking `attachEvent`, bound
  its script-load callback to `onreadystatechange` instead of
  `addEventListener`, the stub swallowed it, and every module load ended
  in "Load timeout for modules". jQuery's test suite could not get past
  its RequireJS bootstrap before this.
* `DOMParser` reports the line and column of an XML parse error. The
  synthesized `parsererror` document carried the bare text "XML parsing
  error"; it now names the position the parser stopped at.

Scripting
* `Intl.DateTimeFormat` names months and weekdays in the requested
  language, and picks the clock the locale actually uses. The month and
  weekday tables held English names only and the hour cycle defaulted to
  12-hour whatever the locale, so `new Date().toLocaleTimeString()` on a
  Norwegian desktop read "2:47:00 PM" instead of "14:47:00", and
  `toLocaleDateString('nb-NO', {weekday: 'long', month: 'long'})` read
  "Tuesday, July 28" instead of "tirsdag 28. juli". Every Nordic news
  front page shows a formatted date, so this was visible on all of them
  -- Aftonbladet's masthead read "TUESDAY, JULY 28, 2026". Month and
  weekday names are now carried for the fourteen languages whose date
  *patterns* the formatter already knew (the Nordic five plus German,
  Dutch, French, Spanish, Italian, Portuguese, Polish and Russian);
  `short` and `narrow` are derived from the long name by UTF-8-safe
  truncation rather than byte truncation, which previously cut a
  multi-byte name mid-character. The 12-hour default is now restricted
  to the locales that use one, `en` (outside GB/IE/ZA) and a dozen
  others; everything else formats h23. Swedish and Lithuanian numeric
  dates serialize in ISO order (`2026-07-28`), and the day-month-year
  languages get their own literals -- the ordinal period in Norwegian,
  Danish, German, Finnish and Icelandic, ` de ` in Spanish and
  Portuguese -- instead of the English comma layout. An explicit
  `hour12`/`hourCycle` option still wins, and `en-US` output is
  unchanged.

Networking
* A top-level navigation follows a redirect that leaves HTTPS. Any
  redirect off `https://` was refused outright, which is the right rule
  for a subresource -- that is mixed content -- but not for a document
  the user asked for. Sunnmørsposten is the common shape: `smp.no`
  answers 302 to `http://www.smp.no/`, whose server immediately sends
  302 back to `https://www.smp.no/`, so the whole site was unreachable
  and rendered as "That address looks malformed". Navigations now follow
  the hop and report the resulting scheme in the security indicator;
  subresource fetches are still blocked exactly as before.
* HTTP/3 can receive a response larger than a megabyte. nghttp3's
  `nghttp3_conn_read_stream()` returns the bytes it consumed *excluding* the
  DATA frame payload — the application is required to extend QUIC's stream
  and connection flow-control credit for the body itself, from the
  `recv_data` callback. The backend extended only for what nghttp3 reported,
  so credit for body bytes was never returned: every HTTP/3 transfer
  deadlocked the moment it reached the 1 MB
  `initial_max_stream_data_bidi_local` advertised at connection setup, and
  sat there until the request timeout expired 30 seconds later. A 10.7 MB
  script that HTTP/2 fetched in 140 ms failed outright over HTTP/3; it now
  completes.
* HTTP/3 resolves the origin over IPv6 as well as IPv4. The QUIC socket
  asked `getaddrinfo` for `AF_INET` only and used the first result, so on an
  IPv6-only network every HTTP/3 hop failed to connect and fell back to
  HTTP/2. It now asks for `AF_UNSPEC` and tries each address in turn, the
  way the TCP path does.
* A UDP socket that reports `EAGAIN` no longer fails the HTTP/3 request. The
  QUIC socket is non-blocking, so a full send buffer is an ordinary
  condition under load; it was treated as a fatal write error and abandoned
  the connection. The datagram is now dropped and left to QUIC loss
  recovery, which is what it is for.
* HTTP/3 loss-recovery and idle timers fire while packets are arriving.
  `ngtcp2_conn_handle_expiry()` was called only when the poll timed out, so
  a connection with steady inbound traffic never processed an expired PTO or
  ACK timer. It is now called every iteration, which is a no-op when nothing
  is due.
* The nghttp2 backend reads the final response of a request that begins
  with an informational one. A `103 Early Hints` — what Cloudflare, Fastly
  and Shopify send ahead of the real response — arrives as a first HEADERS
  block, and libnghttp2 categorises the *final* HEADERS that follows as
  `NGHTTP2_HCAT_HEADERS` rather than `NGHTTP2_HCAT_RESPONSE`, the same
  category it gives trailers. The header callback accepted only
  `HCAT_RESPONSE`, so the page kept the interim status and every real
  header was discarded: no `Content-Type` (an HTML document rendered as
  plain text, its source visible), no `Content-Encoding` (a gzip body
  handed to the sink still compressed), no `Set-Cookie`. The callback now
  admits the block that follows an informational response and drops the
  interim headers instead of the final ones; trailers are still ignored.
  The HTTP/1.1 fallback had the same defect and worse — it treated the
  blank line ending the interim response as the end of all headers, so the
  entire second response, status line included, became the body. It now
  skips interim blocks and parses the response after them.
* A timed-out or cancelled HTTP/2 stream is detached from its session.
  `ns_h2_io_scan_timeouts` sent RST_STREAM and released the request, which
  lives on the requesting thread's stack, but left the session's
  `stream_user_data` pointing at it. DATA or HEADERS already in flight for
  that stream — the ordinary case, since RST_STREAM races a response — then
  drove the header and body callbacks through a dangling pointer and wrote
  into a returned stack frame. Streams are now detached with
  `nghttp2_session_set_stream_user_data()` before the request is released.
* HTTP/2 downloads are no longer capped by the default connection-level
  flow-control window. The session advertised an 8 MB
  `SETTINGS_INITIAL_WINDOW_SIZE`, but per RFC 9113 §6.9.2 that setting
  governs streams only: the connection window stayed at the protocol
  default of 65535 bytes, which throttles *aggregate* throughput on a
  connection to one window per round trip — about 640 KB/s at 100 ms RTT no
  matter how many streams are multiplexed over it. The connection window is
  now raised to match with `nghttp2_session_set_local_window_size()`.
* A request the server refused is retried on a fresh connection. When a
  pooled connection goes away, libnghttp2 closes the streams the server
  never processed with `NGHTTP2_REFUSED_STREAM` — the code exists precisely
  so the request can be sent again — but the retry only covered streams
  that had not been submitted, so a subresource lost this race and failed
  outright instead of being refetched.
* Idle HTTP/2 connections are closed. The pool defined an idle timeout, a
  reuse ceiling and a per-origin cap and enforced none of them: every
  origin visited kept a connection, its TLS state, three file descriptors
  and a live I/O thread polling four times a second until the browser
  exited. A connection with no streams for a minute now stops its I/O
  thread, and the pool drops connections that are dead, idle-expired, over
  the reuse ceiling or beyond the per-origin cap.
* The nghttp2 backend uses the `nghttp2_ssize` API on the versions that
  have it. Upstream deprecated the `ssize_t`-based entry points in favour
  of `…2` variants in 1.60.0 and lets an application compile the old ones
  out entirely with `NGHTTP2_NO_SSIZE_T`; the backend now defines that
  macro and calls `nghttp2_submit_request2()`,
  `nghttp2_session_mem_recv2()` and
  `nghttp2_session_callbacks_set_send_callback2()` when the headers are new
  enough, keeping the deprecated names only as the fallback for older
  libnghttp2. This is what a toolchain without `ssize_t` needs, and it
  makes a future upstream removal a non-event.
* An informational response no longer contributes headers to the HTTP/3
  response that follows it, matching the HTTP/2 and HTTP/1.1 paths.
* The request identity a fetch coalesces and preloads on no longer depends
  on the order its `Accept`-style headers happen to be listed in; the header
  lines are sorted into the key.
* `Vary: Origin` no longer defeats the HTTP cache. `Origin` is now one of
  the headers the cache can resolve at lookup time: `net.c` computes the
  value it will send once and uses that same string both as the request
  header and as the cache selector, so the two can never disagree, and
  the absence of an `Origin` selects distinctly from any present one.
  Google serves its stylesheets `public, immutable, max-age=31536000`
  with `Vary: Origin`; those were being refetched on every load and are
  now cached.
* ES module fetches join the same request identity as every other
  subresource. The module loader passed no top-level URL, so a module was
  partitioned in the HTTP cache under its own site rather than the
  document's — two unrelated sites importing the same module shared one
  cache entry — and it neither coalesced with nor consumed the preload
  issued for the same `<script type=module src>`, since that preload
  carries the JavaScript `Accept` and the module fetch did not. It now
  passes the document URL and the script `Accept`.
* Shutting down no longer hangs a caller waiting on a coalesced fetch.
  `ns_net_drain` discarded queued fetch tasks without telling the
  coalescer, so a task that led a group left the group behind: blocking
  joiners waited on a condition nobody would signal again, and
  asynchronous joiners never had their callback run. A blocking joiner
  now also gives up when the network layer starts aborting, and in any
  case five seconds past the longest transfer timeout a leader can have,
  instead of waiting without a bound. These waits happen on worker
  threads that teardown joins, so one that never returned took the
  joining thread down with it.
* The HTTP cache selects the right variant of a negotiated response.
  `cache.c` keyed entries on URL and partition and stored nothing about
  `Vary`, so a resource served `Vary: Accept` and referenced both as a
  stylesheet and as a script was fetched once and that single variant
  handed to both — a `<script>` element could receive CSS. Entries now
  carry the response's `Vary` and are keyed on a selector built from the
  request headers it names, with an indexed base key so a lookup can walk
  the variants stored for a URL and match the right one. `Accept`,
  `Accept-Language` and `User-Agent` are resolved; `Accept-Encoding` is
  ignored because bodies are stored decoded, which keeps the web's most
  common `Vary` from fragmenting the cache; anything else, including
  `Vary: *`, is not stored rather than stored wrongly. The preload scan
  deduplicates candidates on (URL, destination) instead of URL alone, so
  both variants are preloaded. The cache schema is versioned through
  `PRAGMA user_version` and an upgrade discards the old cache.
* The speculative preloader hands its bytes to the loader that needs
  them through a single deduplication point keyed on the request's
  identity. Preload responses used to be parked in a private store
  keyed on the bare URL and consulted ahead of the HTTP cache. That
  store ignored the cache partition, so within its 20-second window one
  site could be served bytes another site had fetched with that site's
  cookies; it ignored `no-store`; it recorded a placeholder for every
  fetch it started but only removed entries when a loader consumed one,
  so failed preloads and preloaded images — which nothing consumed —
  permanently occupied its 32 slots until the preloader silently
  stopped preloading anything. Deduplication now happens in one place.
  The in-flight coalescer keys on method, URL, cache partition and
  request headers rather than URL plus referrer, and every entry point
  joins it — `ns_net_request_async` and the blocking fetchers as well
  as `ns_net_fetch_async` — so a loader that arrives while a preload is
  still in flight waits for it instead of issuing a second request. A
  preload that finishes first is held in a preload map under that same
  key, handed over by the fetch layer itself so there is no window in
  which a resource is in neither place, and dropped when the next
  navigation begins. The preloader now sends the `Accept` header its
  consumer will send, so content-negotiated resources match. The
  separate external-script prefetcher, a third path over the same URLs,
  is gone. A page with six scripts and five stylesheets issues exactly
  one request per resource, counted at the origin.

Layout and rendering
* Box `x`/`y` uniformly means the margin-box origin, which fixes flex
  and grid items with margins rendering and measuring double-shifted;
  `getBoundingClientRect` derives the border box the same way the
  painter does. Grid row placement was still adding the item's top
  margin on top of that origin, so a negative margin moved the item the
  wrong way by twice the amount.
* Flex items are sized by the flex algorithm rather than by their own
  `width`. `layout_block` used to read `width` back out of the style and
  ignore the main size the container had assigned, so nothing ever
  shrank — `flex-shrink: 1` is the initial value, so every
  over-constrained flex row overflowed instead of fitting.
* The flex main axis is reversed when exactly one of
  `flex-direction: row-reverse` and `direction: rtl` applies, and items
  are then packed from the opposite edge. `row-reverse` used to reverse
  the item order but still pack against the left edge, and `rtl` was
  ignored for the main axis entirely.
* `scrollWidth`/`scrollHeight` measure the real scrollable overflow
  region from descendant border boxes, including overflow from
  negative margins on non-scrolling boxes.
* Escaping floats and compact line boxes lay out correctly, the
  non-rendering elements (`area`, `base`, `link`, `meta`, `param`,
  `source`, `track`, …) are excluded from inline layout, anonymous
  table cells lay out as blocks, and malformed legacy declarations are
  skipped rather than derailing the rest of the block.

HTML, DOM and JavaScript
* Core content-attribute reflection is complete, and the text-control
  selection APIs (`selectionStart`/`End`/`Direction`,
  `setSelectionRange`, `textLength`) match the spec including per-type
  applicability and the `IndexSizeError`/`InvalidStateError` cases.
* Mutation observers and shadow trees align with the spec: old-value
  records for attributes and character data, `attachShadow` options,
  `assignedSlot`, and `ShadowRoot.styleSheets`/`activeElement`/
  `elementFromPoint`.
* Frames are isolated per document: events, event handlers and the
  `Performance` objects belong to the frame's own realm, so scripts
  inside an iframe see their own `window` and `document`.
* Speedometer 3.1 fixes: nested custom-element upgrades during
  construction, unhandled rejections queued to the microtask
  checkpoint, module scripts in iframes seeing the frame realm,
  `ownerDocument` returning the realm wrapper, frame windows in the
  event propagation path, images in frames resolving relative URLs
  against the frame document, and the always-rejecting
  `navigator.wakeLock` stub removed so feature detection falls back
  cleanly.
* Promise rejection events: cancelable `unhandledrejection` carrying
  `promise`/`reason`, with `rejectionhandled` for rejections handled
  later.
* `XMLHttpRequest` gains the upload object, the full progress event
  set, `responseXML` and method/state validation; `MessageEvent` and
  `ExtendableMessageEvent` follow the messaging spec.
* `Navigator` and friends (`MimeTypeArray`, `PluginArray`,
  `NetworkInformation`, `StorageManager`, `UserActivation`,
  `NavigatorUAData`, `MediaCapabilities`, `MediaDevices`) are real
  interfaces with non-constructible prototypes, so brand and
  `instanceof` checks agree.
* Cookie Store API: promise-based `cookieStore.get`/`getAll`/`set`/
  `delete` over the document cookie jar.
* Legacy media and timing surfaces: the `HTMLMediaElement`/
  `MediaError` constants, `PerformanceTiming` and
  `PerformanceNavigation`; `blob:` URLs work as module script sources.
* `<input type=email>` validation follows the HTML email grammar, and
  Trusted Types plus void-element serialization are tightened.
* Reading an `<iframe>`'s `contentDocument` or `contentWindow` more than
  once no longer aborts the process. The realm document's API was
  installed onto the per-node wrapper every time it was requested, and
  the second install hit QuickJS's "property already exists" abort in
  `JS_DefineAutoInitProperty`. The install now runs once per wrapper, so
  repeat reads return the same document, as the DOM requires.

Identity and privacy
* `Sec-CH-UA` and `navigator.userAgentData` report `"Nordstjernen"`
  instead of impersonating Chromium and Google Chrome;
  `getHighEntropyValues` fills in `formFactors`, `platformVersion`,
  `architecture`, `bitness`, `wow64`, `model`, `uaFullVersion` and
  `fullVersionList`.
* New `--private` command-line flag starts the browser in private
  browsing mode.
* The Chrome compatibility token in the user agent moves to 150.

Media
* MSE segments are tracked with their byte offset and probed time
  range. `SourceBuffer.remove()` rebuilds the helper input from the
  initialization segment plus the retained segments, which keeps
  long-running adaptive playback (YouTube, Vimeo) inside its byte
  quota, and `SourceBuffer.buffered` reports the retained demux range
  instead of a synthetic zero-based one. `remove()` no longer refuses
  ranges that are not a clean prefix.
* `@font-face` sources are only fetched when their `unicode-range`
  covers a codepoint the page actually uses, so font-heavy pages stop
  competing with streaming playback for bandwidth.
* `<video>`/`<audio>` expose `seeking` and `played`, and fire
  `ratechange` and the seek events.

Layout
* A flex item with padding or a border is no longer sized smaller than
  its content. The automatic flex base size came from
  measure_natural_width(), which already reports a content width, and
  then subtracted the item's own padding and border a second time — the
  surrounding code tracks those separately. Items came out exactly one
  padding-and-border narrower than they should be, so buttons and labels
  in a flex row wrapped mid-phrase for no reason. A row of consent
  buttons that Chrome lays out as two single-line pills was wrapping to
  two lines each; it now matches. Items without padding were unaffected,
  which is why this survived so long.

Headless
* `--dump=png` no longer crashes on pages that keep scripting busy while
  media is fetched. The video prefetch held box pointers across a
  blocking fetch, and the nested main loop that fetch runs can relayout
  the page and free them underneath it. It now resolves the URLs, then
  re-finds the box before attaching, so no box outlives a fetch.

Performance
* A page using container units settles in two container passes instead
  of three. Container queries are resolved by iterating cascade and
  layout until the styles stop changing, up to three times. The loop
  compared the two style tables to decide, which meant the third pass
  always ran a full cascade before discovering it had nothing to do.
  It now compares the container geometry the cascade actually reads --
  and only the axis a query can observe, so the block size of a
  `container-type: inline-size` element, which no query and no `cqh`
  unit can ever see, no longer counts as a change. VG's front page is
  the shape this was costing: seventeen inline-size containers whose
  heights kept moving while their widths had already converged, so
  every relayout paid for three cascades and three layouts. A relayout
  there drops from ~1.6 s to ~0.6 s, and the page, which previously
  never finished rendering at all, now settles in 23 s.
* Nested flex rows no longer lay out in exponential time. A flex item
  that stretches to the line's cross size was laid out once against its
  natural height and then, because its own children had been aligned
  against the wrong height, laid out a second time. `align-items:
  stretch` is the default, so this doubled the work at every level of
  flex nesting: layout cost 2^depth. A synthetic page of nested
  stretched rows took 6.4 s at depth 14, 71 s at depth 16, and killed
  the renderer at depth 18. The stretched cross size is known before the
  item is laid out, so it is now handed down as the item's definite
  height on the first pass and the second pass is skipped. The same page
  takes 39 ms at depth 14, 89 ms at depth 16, and 1.3 s at depth 20.
  Real pages are shallower but wide: this is layout work removed from
  every flex row on every page, not only deep ones.
* Container queries no longer defeat incremental restyle. The second
  cascade pass — the one that runs with container sizes known — took the
  branch that throws the previous pass's computed styles away, so every
  page using `@container` re-cascaded every element from scratch on
  every relayout, forever. The cache now survives that pass, and rules
  carrying a container condition no longer force conservative
  invalidation keys either: those rules are inert in the first pass,
  which is the only one incremental restyle runs in. On a 1610-element
  container-query page churning through 13 relayouts, cascade time drops
  from 47ms to 12ms and style reuse goes from 0 to 1609 of 1610
  elements per pass.
* A `:has()` selector whose subject is matched by an attribute — say
  `[data-state]:has(...)` — keys invalidation on that attribute instead
  of switching incremental restyle off for the whole page. `class`, `id`
  and `style` are excluded, since keying on those matches nearly every
  element and floods the document anyway.
* `:nth-child`/`:nth-last-child` sibling indices are computed once per
  selector-matching batch instead of per element.
* Live DOM collections use the QuickJS array-index atom fast path, and
  childlist invalidation is narrowed to the affected parent.

User interface
* The `about:start` splash is redesigned as a 1997 Netscape release
  screen — beveled chrome, dithered sky, receding cyberspace grid —
  then reworked into a daytime scene whose ground is a procedurally
  generated planet surface sampled through the real pinhole
  projection, with an ocean-to-snow terrain ramp, clouds, a specular
  sun column and atmospheric haze into the limb. The loading bar is
  gone and the animation is 322 KB, down from 1.8 MB.
* Android: the kebab icon is readable on the toolbar, nested consent
  dialogs scroll, and the renderer thread no longer frees the
  shell-owned framebuffer.

Documentation, build and CI
* A whole-system architecture poster (`docs/Software-Architecture.png`)
  maps the process tree, IPC boundaries, engine pipeline, module
  dependencies and information flows; the generators live in
  `scripts/arch-diagram/`.
* The CSS and HTML compatibility documents are refreshed, and
  `docs/media.md` describes the MSE eviction model.
* CI hardens the V8 artifact download with retries and integrity
  checks, and the V8 smoke test now covers microtasks and timers.
* The readme links the openSUSE RPM directly.
