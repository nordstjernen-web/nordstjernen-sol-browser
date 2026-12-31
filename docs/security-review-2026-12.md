# Nordstjernen Sol security review

Review date: 31 December 2026. See also [security-model.md](security-model.md)
and [SECURITY.md](../SECURITY.md).

## Summary

The review found five security issues: one high, one medium and three low. None of them gives a web page code execution or access to local files.

The two most serious issues have the same cause. When a cross-site frame starts a request, the browser often records the embedding page as the one that asked:

- **High:** a cross-site frame can submit a form to the site that embeds it. The request carries that site's `SameSite=Strict` cookies and that site's own `Origin`, so the usual defences against cross-site request forgery do not work.
- **Medium:** a cross-site frame's stylesheets and most of its images are requested the same way. Under some conditions the frame can then read text from a logged-in page.

Both were reproduced in the windowed browser with separate renderer processes. Both also work from a sandboxed frame. They affect sites that embed content they do not control, such as adverts, widgets or user-chosen embeds.

Fix these two first. The three low issues were found by reading the code and were not reproduced.

The review does not cover every file. The areas most exposed to hostile input were read first, and large parts of the DOM, CSS, layout and script code were not read. The last section lists what was left out.

The findings describe unfixed vulnerabilities as of commit `742945c7`. Findings 1 and 2 have been fixed since; their sections say how.

## Findings at a glance

| No. | Severity | Finding | Where | Evidence |
| --- | --- | --- | --- | --- |
| 1 | High | Navigations and form posts from a cross-site frame are sent as the embedding page | `src/js.c`, iframe loading near line 81981; `src/renderer_serve.c`, `/open` near line 988 | Reproduced |
| 2 | Medium | Stylesheets and images in a cross-site frame are requested as the embedding page, and text can be read back | `src/engine.c`, `fetch_css_bytes` and `engine_request_image`; `src/video.c:2830` | Reproduced |
| 3 | Low | A compromised renderer can forge the sender of a popup message | `src/gtk/procwindow.c:2933` | Code reading |
| 4 | Low | A small fragmented MP4 can use over 1 GB of memory | `src/mp4.c`, `parse_trun` and `track_push` | Code reading |
| 5 | Low | The macOS `pip` installer takes its checksum from the same place as the download | `pip/src/nordstjernen_browser/install.py:136` | Code reading |

Severity weighs what an attacker gains against what they need first. High means that embedded third-party content can act as the logged-in user. Medium means real exposure that needs extra conditions. Low means limited gain, unusual conditions, or loss of a secondary defence.

## Detailed findings

### 1. Navigations and form posts from a cross-site frame are sent as the embedding page (high)

**Problem.** Two code paths lose track of who started a navigation.

- **The frame navigates itself.** The iframe loader in `src/js.c` uses the address of the frame's parent as the requester for every load. That is right for the first load, but wrong when the frame's own document submits a form, follows a link or sets `location`. `ns_js_post_frame` receives the initiator and checks it, but does not store it for the request.
- **The frame navigates the whole tab or opens a new one.** `/open` in `src/renderer_serve.c` takes the initiator from `ns_browser_url(s->cur)`, which is always the top page. If the target has the same origin as the top page, the navigation is treated as the site's own.

**Impact.** Cross-site request forgery against any site that embeds untrusted content. The forged request carries `SameSite=Strict` cookies, the victim site's own `Origin`, a same-site `Referer` and `Sec-Fetch-Site: same-origin`. A server that checks any or all of these accepts it. Only a secret token in the form still protects the site. No click is needed.

**Evidence.** A page on `a.localhost` set three cookies (no `SameSite`, `Lax` and `Strict`) and embedded a frame from `b.localhost`. The frame's script called `form.submit()` with a POST to `a.localhost`. The server received:

```
POST /api/form-post
Cookie: none=1; lax=1; strict=1
Origin: http://a.localhost:8082
Sec-Fetch-Site: same-origin
```

| How the frame starts the request | Plain frame | Sandboxed frame |
| --- | --- | --- |
| Form POST, in the frame itself | All cookies | All cookies |
| Form POST, `target="_top"` | All cookies | All cookies |
| Form POST, `target="_blank"` | All cookies | Blocked by the sandbox |
| Form GET, link click or `location` | All cookies | All cookies |
| Form POST into a frame nested inside it | No cookies (correct) | No cookies (correct) |
| `fetch`, `XMLHttpRequest`, `sendBeacon` | No cookies (correct) | No cookies (correct) |

The sandboxed frame had `allow-scripts allow-forms allow-top-navigation allow-popups`. A sandbox without `allow-forms` blocked the POST. The POST in the frame was also reproduced in the windowed browser from the plain frame, and the `target="_top"` POST from the sandboxed one.

**Fix.** Carry the initiator's origin with the navigation. Store it when the frame navigation is scheduled and use it for the request's origin, cookies and `Referer`. For navigations of the whole tab, record the frame's origin next to `pending_nav` and pass it to `ns_browser_set_next_initiator`. An opaque origin should be passed as `null` and treated as cross-site.

**Fixed.** Frame navigations keep the document that started them (`ns_js_set_frame_initiator` in `src/js.c`), and navigations of the tab carry a frame of another origin as their initiator to `/open`, also when the tab changes renderer. A link opened in a new tab with a modifier key or the middle button still counts as opened by the user, from a page as from a frame.

### 2. Stylesheets and images in a cross-site frame are requested as the embedding page (medium)

**Problem.** The CSS, font and image loaders in `src/engine.c` pass the top page's address as the requester for content inside frames. `fetch_css_bytes` does add an `X-ND-Initiator` header for a frame, but `src/net.c` only reads that header for navigations, so it has no effect.

The same mistake weakens a second check. A stylesheet from another origin must have the type `text/css`. For a frame, "another origin" is judged against the top page. A frame in quirks mode can therefore load an HTML page of the embedding site as a stylesheet.

**Impact.**

- The frame can send GET requests to the embedding site with all its cookies, labelled `Sec-Fetch-Site: same-origin`.
- The frame can read text from a logged-in page on that site, if the attacker can place some text of their own before the secret on the page. This is a known technique: the attacker's text opens a CSS rule and the secret becomes part of its value.

**Evidence.** The server received cookies for linked and imported stylesheets, fonts, backgrounds, masks, generated content, `srcset` images, SVG images and video posters. Plain `<img src>`, `new Image()`, scripts and nested frames were handled correctly.

For the read, `a.localhost` served an HTML page containing `{}*{font-family:'...'}` around a value that echoed the request's cookies. A quirks-mode frame from `b.localhost` linked the page as a stylesheet and read this back with `getComputedStyle`:

```
SECRET-CSRF-TOKEN none=1; lax=1; strict=1
```

It worked from a plain and a sandboxed frame. When the `b.localhost` page was opened on its own, the stylesheet was rejected and no cookies were sent. The credentialed request was also seen in the windowed browser. The frame could not read the image pixels or the stylesheet rules directly.

**Fix.** Pass the frame's own document address as the requester for all of these loads, with the top page as the top-level site, as the script loaders already do. Judge the stylesheet type check against the frame's origin.

**Fixed.** All of these loads, media, posters and detached images included, take their requester from `ns_js_node_request_headers` in `src/js.c`: the document they stand in, with the page as the top-level site, or an opaque origin for a sandboxed one. The stylesheet type is judged against that document, and always for an opaque one.

### 3. A compromised renderer can forge the sender of a popup message (low)

**Problem.** The shell checks the origin a renderer claims for a message between a page and its popup. `pw_popup_sender_may_claim` also accepts any origin that matches `opener_origin`. That value came from the same renderer when it opened the popup, and it was not checked then. Messages of kind `port` carry no origin check.

**Impact.** An attacker who already controls a renderer can open a popup to another site and send it messages that appear to come from an origin that site trusts. This crosses the boundary between renderer processes. It needs another vulnerability first. It is partly a result of frames sharing their parent's process, which the security model accepts.

**Fix.** When the popup is opened, check the claimed origin against the tab's address and the frames the shell knows about, and mark any other claim as opaque.

### 4. A small fragmented MP4 can use over 1 GB of memory (low)

**Problem.** The normal sample table shares one budget of 2 million samples across the file. The fragmented path only has a limit per track. A `trun` box with no per-sample fields can add 65,536 samples from about 20 bytes, and a file can have 16 tracks.

**Impact.** At 40 bytes per sample, a file of a few kilobytes can ask for about 1.3 GB and end the tab. Only builds without FFmpeg use this parser. The effect stays inside the renderer process.

**Fix.** Share one sample budget across all tracks and fragments.

### 5. The macOS pip installer takes its checksum from the same place as the download (low)

**Problem.** The installer downloads `SHA256SUMS` from the same GitHub release as the disk image. The npm package instead carries its checksums inside the package.

**Impact.** The check finds damaged downloads but not a replaced release. Someone who can change the release files can change both. The download still uses HTTPS.

**Fix.** Put the expected checksum in the package when it is built, as the npm package does.

## Smaller observations

These are not counted as findings:

- The WebDriver server has no time limit or connection limit for a local client. It checks `Host`, `Origin` and content type, so web pages cannot use this.
- The agent panel checks that the focused field is not a password field and then types. A page could move the focus between the two steps.
- UndefinedBehaviorSanitizer reports unaligned pointer access in the bundled WebAssembly runtime (`wasm_loader_emit_ptr`). This is harmless on x86-64 and ARM64, but could matter on stricter processors.

## Issues from the Northstar review

The Northstar browser shares much of this code. Its December 2026 review listed nine issues, and each was checked here:

| Northstar issue | Status in Sol |
| --- | --- |
| Sandboxed frame sends the embedder's cookies through `fetch` | Fixed, tested |
| `Authorization` survives a cross-origin redirect | Fixed, tested |
| IP addresses treated as domains | Fixed, tested |
| Frame stylesheets and images requested as the page | **Present**, see finding 2 |
| Inherited CSP loses `script-src-attr` | Fixed, tested |
| `Cache-Control` matched case-sensitively | Fixed, by reading |
| MP4 memory use | Fixed for normal files, not for fragmented ones, see finding 4 |
| WebGL buffer name reuse | Appears fixed, by reading |
| Shared-request key ignores the embedding site | Fixed, by reading |

## What holds up well

These areas were checked and no problem was found:

- **Script isolation between frames.** A script walked about 8,700 objects reachable from a cross-origin frame, and the same from the embedding page. It found no data belonging to the other side. The engine's internal attributes and properties cannot be set or read by a page.
- **Storage.** Cross-site and sandboxed frames could not read the page's cookies, local storage, session storage or broadcast messages.
- **Local files and internal pages.** Twenty-eight pages that tried to reach `file:` or `about:` addresses in different spellings were run. None showed the test file.
- **Process boundary.** Message framing, frame sizes, tile bounds, navigation, downloads, permissions and passkey requests from a renderer are checked in the shell.
- **Operating system sandbox.** The Linux rules deny by default, limit new memory mappings, and stop the renderer if the system call filter cannot be loaded.
- **Extensions and plugins.** Archives are unpacked with path and size checks, and a plugin is shown with its checksum before it is installed.
- **Remote control and agent panel.** Both use a random 256-bit token on the local interface. The agent needs permission for each site.
- **Decoders.** About 1,440 mutated images and fonts were loaded under AddressSanitizer without an error. The WOFF2, WebP and JPEG XL wrappers check lengths and cap output sizes.
- **Build and supply chain.** Bundled sources have SHA-256 checksums and every CI workflow limits its permissions.

## Scope, method and limits

**Version.** Commit `742945c7`, version 1.0.61-dev.

**Method.** One reviewer read the code by hand, starting with the parts that handle hostile input. Findings marked as reproduced were run against a local test server, using a Linux build with AddressSanitizer and UndefinedBehaviorSanitizer. Most tests used `--headless`; the main cases of findings 1 and 2 were repeated in the windowed browser. The operating system sandbox was switched off for these runs and there was no GPU, so the sandbox and WebGL were reviewed only by reading. The project's own tests were not run.

**Read in full or in large part.** Sandbox setup, IPC, renderer request handling, cookies, plugin and extension packages, remote control, agent sessions, passkeys, permissions, downloads, connection allow-list, WebGL validation, MP4, WOFF2, WebP, JPEG XL and the audio helper.

**Read in part.** `net.c`, `engine.c`, `js.c`, `ext.c`, `webgl.c`, `ws.c`, the shell windows, WebDriver, the Rust parsers, Safe Browsing, the installers and the CI workflows.

**Not read.** These areas could still hold serious bugs:

- Most of `js.c`, and most of the DOM, CSS, layout, painting, font and SVG code
- WebGPU, WebRTC and most video code
- Most of IndexedDB and the declarative blocking rules
- The changes to QuickJS and its heap cage
- The Android, Windows and macOS parts, apart from the sandbox setup
- The third-party libraries themselves

**Known limits not counted as findings.** The security model already documents that frames share their parent's process, that every renderer can open all cookies and storage, that the shell has no system call filter, that the agent program is not confined, and that Windows has no file system sandbox.

**Suggested next steps**

1. Fix findings 1 and 2 together, since they share a cause, and add the cases in the table to the test suite.
2. Look for other places that use the top page's address for something a frame started.
3. Fix findings 3 to 5.
4. Fuzz the HTML, CSS, SVG and media code under AddressSanitizer for longer than this review could.
