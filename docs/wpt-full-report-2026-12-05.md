# Full WPT run — 2026-12-05

The fourth full run, six days after
the third (2026-11-29; its report is in the git history). The test set and driver are
unchanged: every testharness.js URL in the WPT `MANIFEST.json` (40,472 URLs,
all variants), run through the headless `--wpt-batch` driver with
`scripts/wpt-full.py`.

| | |
|---|---|
| Browser | `main` @ `d90380dd2` (last run `e1879f61`, about 150 commits earlier), Windows 11 / MSYS2 UCRT64 build |
| WPT checkout | `web-platform-tests/wpt` @ `9544d3086` (2026-11-19), same as the earlier runs |
| Server | `./wpt serve`, `browser_host: localhost`, OpenSSL-generated certs for `localhost` |
| Timeouts | 10 s per test, 30 s for `timeout=long` |
| Parallelism | 24 batch browsers for the first 23,499 files, 12 for the remaining 16,973 |
| Wall-clock time | 85 minutes in two parts (30 + 55) |
| Sum of per-test time | 23.0 h (last run 22.2 h) |

The run was interrupted once. With 24 jobs the machine ran out of memory
after 23,499 files and the runner and server were stopped; the run was
resumed from the saved results with 12 jobs, while a compiler and a second
browser were also using the machine. Both halves are therefore noisier than
last time. To separate noise from real change, every file that scored worse
than on 2026-11-29 was run again alone afterwards; see
[Regressions](#regressions-confirmed-by-a-rerun).

The raw results of the last run were kept this time, so this report compares
file by file.

## Headline

| Metric | 2026-11-29 | 2026-12-05 | Change |
|---|---|---|---|
| Files fully passing | 14,596 | **14,721** | +125 |
| File-weighted score (mean per-file pass fraction) | 45.9 % | **46.1 %** | +0.2 pts |
| File-weighted score over measured files | 47.7 % (38,888) | **48.0 %** (38,879) | +0.2 pts |
| Subtests passing | 1,653,664 / 2,170,980 (76.2 %) | **1,654,006 / 2,170,906 (76.2 %)** | +342 |
| Subtests passing, excluding `encoding/` | 555,855 / 1,018,611 (54.6 %) | 556,197 / 1,018,537 (54.6 %) | +342 |

Harness outcome per file:

| Harness | 2026-11-29 | 2026-12-05 |
|---|---|---|
| OK | 34,412 | 34,416 |
| TIMEOUT | 4,177 | 4,172 |
| ERROR | 1,862 | 1,864 |
| NORESULT | 21 | 19 |
| CRASH | 0 | 1 |

## What changed since 2026-11-29

343 files changed their result:

| Change | Files |
|---|---|
| Now fully passing | 160 |
| Better, not yet fully passing | 89 |
| Same pass fraction, different counts | 32 |
| Worse | 27 |
| No longer fully passing | 35 |

Nearly all of the gain is `IndexedDB`: 126 files newly pass and 48 more
improved, none got worse. Its score went from 56.6 % to **67.3 %** (466 of
820 files, 3,552 of 5,816 subtests). These are the fixes the last report
listed under "Fixed after this run", and the numbers match its directory
rerun exactly.

Outside `IndexedDB` the week is flat: 34 files newly pass and 35 no longer
do. These are the areas with 20 or more files that moved by half a point or
more:

| Area | Files | Score then → now | Note |
|---|---|---|---|
| IndexedDB | 820 | 56.6 → **67.3 %** | +126 files fully passing |
| webmessaging | 167 | 70.4 → 71.6 % | two of last week's hangs now pass |
| navigation-timing | 60 | 46.6 → 48.3 % | |
| fetch | 948 | 47.9 → 47.4 % | `compression-dictionary` regression, below |
| resource-timing | 172 | 27.2 → 26.0 % | one confirmed regression, one noise |
| media-source | 98 | 30.6 → 28.1 % | three confirmed regressions |
| hr-time | 20 | 69.3 → 62.7 % | one file now hangs, one noise |
| compression | 78 | 67.1 → 66.3 % | `decompression-bad-chunks`, below |
| intersection-observer | 159 | 39.8 → 39.2 % | noise: both files pass again alone |
| preload | 88 | 53.1 → 52.6 % | noise |

`html` (58.5 %), `css` (57.1 %), `editing` (15.7 %), `svg` (20.1 %) and
`wasm` (38.0 %) are unchanged to within 0.2 points. Timeouts per directory
are the same as last week almost to the file.

## Regressions, confirmed by a rerun

80 files scored worse than last week or ended without a result. Run again
alone, with 4 jobs on an otherwise idle machine:

| Verdict | Files |
|---|---|
| Worse again: a real regression | 39 |
| Back to last week's result: noise from the loaded run | 23 |
| Hangs, as it did last week | 17 |
| Ended without a result in the run, reports alone | 1 |

The 39 confirmed regressions, grouped by what they share:

| Files | Last week → now | |
|---|---|---|
| `css/cssom/CSSStyleSheet-constructable.html` | 22 / 32 → **crash** | the browser process dies |
| `hr-time/timing-attack.html` | 1 / 1 → **hang** | no result, runner kills the process |
| `fetch/compression-dictionary/` (10 files) | 40 of 63 subtests → 1 | 6 files went from fully passing to 0; `dictionary-registration` now times out |
| `compression/decompression-bad-chunks.any` (4 globals) | 14 / 36 → 8 / 36 | |
| `html/semantics/interactive-elements/the-dialog-element/centering.html` | 23 / 23 → 0 / 23 | |
| `xhr/send-redirect-to-cors.htm` | 23 / 23 → 16 / 23 | redirects |
| `cors/redirect-preflight-2.htm` | 2 / 2 → 1 / 2 | redirects |
| `resource-timing/sizes-redirect.any.html` | 1 / 1 → 0 / 1 | redirects |
| `media-source/mediasource-config-change-mp4-{av-video,v}-bitrate.html` | 1 / 1 → timeout | |
| `media-source/mediasource-appendbuffer-sharedarraybuffer.window.html` | 1 / 2 → harness error | |
| `wasm/jsapi/memory/constructor-shared.tentative.any` (2 globals) | 2 / 3 → 1 / 3 | shared memory |
| `wasm/serialization/memory/no-transferring.tentative.html` | 6 / 6 → 3 / 6 | shared memory |
| `web-animations/timing-model/timelines/{document-timelines,timelines}.html` | 1 / 3 → 0 / 3, 2 / 5 → 1 / 5 | |
| `css/css-animations/{CSSAnimation-startTime,event-dispatch}.tentative.html` | 3 / 3 → 2 / 3, 21 / 32 → 20 / 32 | |
| `html/webappapis/timers/zero-settimeout.any.html` | 1 / 1 → 0 / 1 | |
| `css/css-break/relpos-inline-hit-testing.html` | 5 / 7 → 2 / 7 | hit testing of inline boxes |
| `css/selectors/invalidation/has-with-nesting-parent-containing-complex.html` | 37 / 37 → 31 / 37 (19 alone) | varies between runs |
| `html/rendering/.../content-aspect-ratio.html` | 1 / 1 → 0 / 1 | |
| `html/syntax/speculative-parsing/.../link-rel-stylesheet-integrity.tentative.html` | 1 / 1 → 0 / 1 | |
| `html/webappapis/.../requires-failure.https.any` (window, service worker) | 1 / 1 → 0 / 1 | |
| `navigation-api/precommit-handler/precommitHandler-redirect-throws.html` | 6 / 8 → 5 / 8 | |
| `service-workers/cache-storage/cache-add.https.any.sharedworker.html` | 20 / 24 → 19 / 24 | the last report saw this file vary too |

I have not looked for the cause of any of these. Two guesses, unverified:
`relpos-inline-hit-testing` tests the code that
[#1421](https://github.com/nordstjernen-web/nordstjernen-sol-browser/pull/1421)
changed on the day of the run, so that change is the first suspect; and the
timeline, animation start-time, `zero-settimeout` and `hr-time` files all
depend on timers and clocks, so they may share one cause.

## Crashes: one new

`css/cssom/CSSStyleSheet-constructable.html` kills the browser process, in
the full run and alone. Last week it ran and passed 22 of 32 subtests. It
is the only crash in the suite.

## Hangs: 18 files stop the browser

Three of last week's 19 hangs are gone:
`webmessaging/with-ports/011.html` and `without-ports/011.html` now pass
(1 / 1 each), and `webcodecs/videoFrame-createImageBitmap.any.html` now
reports (0 / 3).

One is new: `hr-time/timing-attack.html`, which passed last week.

`fetch/api/basic/response-null-body.any.worker.html` ended without a result
in the run and again alone; last week it reported when run alone. Its
service-worker variant reported alone both times (1 / 11).

These 16 hang as before: the browser stops answering, the harness timeout
never fires, and the runner kills the process 15 s after the deadline.

- `/IndexedDB/idbindex-multientry.any.html`
- `/encoding/encodeInto-tail-unmodified.any.html`
- `/hr-time/cross-origin-isolated-timing-attack.https.html`
- `/html/browsers/sandboxing/sandbox-inherited-from-required-csp.html`
- `/html/browsers/the-window-object/window-indexed-properties-delete-no-cache.html`
- `/html/dom/render-blocking/expect-parser-associated-form.html`
- `/html/semantics/scripting-1/the-script-element/script-text-modifications.html`
- `/html/semantics/scripting-1/the-script-element/script-text-modifications-csp.html`
- `/media-source/mediasource-appendbuffer-quota-exceeded.html`
- `/preload/modulepreload-fires-before-dependencies.html`
- `/service-workers/service-worker/onactivate-script-error.https.html`
- `/service-workers/service-worker/oninstall-script-error.https.html`
- `/web-animations/responsive/to-color-change.html`
- `/webrtc/rtp-stats-lifetime.https.html`
- `/workers/interfaces/DedicatedWorkerGlobalScope/postMessage/imagedata-cloned-canvas-in-array.html`
- `/xhr/abort-during-done.window.html`

A page that can make the browser stop responding is a denial of service, so
these matter more than their count.

## Regressions from the earlier reports that are still open

None of the regressions the last report carried over has been fixed:

| File | Now | Before the regression |
|---|---|---|
| `text-module/ignore-content-type.any.html` (and worker variants) | 92 / 106 | 102 / 106 |
| `dom/events/Event-dispatch-single-activation-behavior.html` | 111 / 132 | 132 / 132 |
| `css/selectors/invalidation/not-pseudo-containing-complex-in-has.html` | 420 / 460 | 428 |
| `fetch/metadata/generated/script-text-module-import-static.sub.html` | 4 / 18 | 5 / 18 |
| `html/syntax/charset/meta-commented-out.html` | 0 / 1 | 1 / 1 |
| `query-encoding/location.sub.html?encoding=windows-1252` | timeout, 0 / 5 | 4 / 5 |
| `opening-the-input-stream/abort-while-navigating.window.html` | timeout, 0 / 9 | 2 / 9 |
| `zstd/big-window-zstd-body.tentative.https.any.html` (4 variants) | 0 / 1 | 1 / 1 |
| `2d.filter.layers.blur.exceptions.tentative` (3 variants) | 0 / 1 | 1 / 1 |
| `intersection-observer/root-margin-in-same-origin-iframe.html` | 0 / 1 | 1 / 1 |
| `cookiestore/cookieStore_get_set_creation_url.https.any.html` | 0 / 1 | 1 / 1 |

## Largest gaps (ranked by files lost)

"Files lost" is the file count times one minus the score.

| Area | Files | Score | Files lost | Main failure mode |
|---|---|---|---|---|
| html | 9,211 | 58.5 % | 3,827 | 1,158 timeouts: 361 in `html/browsers`, 350 in `html/semantics`, 155 in `cross-origin-opener-policy` |
| css | 8,291 | 57.1 % | 3,556 | 409 timeouts (193 in `css/selectors`, 60 in `css-view-transitions`), 125 errors |
| svg | 800 | 20.1 % | 639 | 240 timeouts, mostly `svg/painting` and `svg/geometry` |
| editing | 734 | 15.7 % | 619 | 28,169 / 115,050 subtests: `execCommand` behaviour |
| websockets | 800 | 30.3 % | 558 | 135 harness errors |
| speculation-rules | 551 | 2.4 % | 538 | 394 errors: not implemented |
| content-security-policy | 949 | 45.2 % | 520 | 213 timeouts |
| fetch | 948 | 47.4 % | 498 | 108 timeouts; the `compression-dictionary` regression |
| navigation-api | 522 | 5.5 % | 493 | 177 timeouts, 58 errors: API largely missing |
| referrer-policy | 1,482 | 67.4 % | 483 | failing subtests, 10 timeouts |
| wasm | 538 | 38.0 % | 333 | 34,362 / 192,109 subtests |
| webaudio | 349 | 23.0 % | 269 | |
| IndexedDB | 820 | 67.3 % | 268 | 80 files are one subtest short (139 last week) |
| WebCryptoAPI | 340 | 22.5 % | 264 | 64 errors |
| webrtc | 270 | 7.9 % | 249 | 134 timeouts |
| service-workers | 332 | 26.4 % | 244 | 110 timeouts |
| pointerevents | 262 | 20.6 % | 208 | 79 timeouts |

Out of scope or device-bound, as before: `webnn`, `ai`, `webmcp`, `webxr`,
`webcodecs`, `bluetooth`, `webtransport`, `fedcm`, `webauthn`, payment and
sensor APIs, and the accessibility-tree suites.

## Files one subtest short

8,682 files ran to the end and failed exactly one subtest (8,729 last week):

| Area | Files one subtest short |
|---|---|
| html | 2,080 |
| css | 1,422 |
| websockets | 309 |
| svg | 287 |
| referrer-policy | 263 |
| navigation-api | 234 |
| fetch | 160 |
| webaudio | 139 |
| content-security-policy | 136 |
| IndexedDB | 80 |

## Suggested next steps

1. **The new crash and the new hang.** `CSSStyleSheet-constructable.html`
   and `hr-time/timing-attack.html` both worked a week ago, so the cause is
   in the last 150 commits.
2. **`fetch/compression-dictionary`.** Ten files, six of them from fully
   passing to zero: most likely one cause.
3. **The other confirmed regressions**, starting with `dialog` centering
   (23 subtests), `xhr/send-redirect-to-cors` and
   `relpos-inline-hit-testing`.
4. **The 16 old hangs.** Find why the harness timeout does not fire; one
   cause may cover several.
5. **html timeouts.** `html/browsers`, `html/semantics` and
   `cross-origin-opener-policy` hold 866 of them, unchanged for two weeks.

## Reproducing

```sh
cd ~/wpt && ./wpt manifest && ./wpt serve --config wpt-config.json   # browser_host=localhost, ssl type=openssl
CURL_CA_BUNDLE=<openssl base_path>/cacert.pem \
  scripts/wpt-full.py --wpt-root=~/wpt --jobs=24 --results=full.jsonl
```

A rerun with the same `--results` file skips the URLs already in it, which
is how this run was resumed. On Windows, put `C:/msys64/ucrt64/bin` on
`PATH` for the runner and the server, and pass individual tests to the
runner with `--paths-from`. On a 32 GB machine 24 jobs ran out of memory
this time; 12 finished.
