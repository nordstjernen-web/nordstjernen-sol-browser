# Full WPT run — 2026-11-29

The third full run, a week after
[the second](wpt-full-report-2026-11-22.md). The test set and driver are
unchanged: every testharness.js URL in the WPT `MANIFEST.json` (40,472 URLs,
all variants), run through the headless `--wpt-batch` driver with
`scripts/wpt-full.py`.

| | |
|---|---|
| Browser | `main` @ `e1879f61` (last run `4f38d6c3`), Windows 11 / MSYS2 UCRT64 build |
| WPT checkout | `web-platform-tests/wpt` @ `9544d3086` (2026-11-19), same as both earlier runs |
| Server | `./wpt serve`, `browser_host: localhost`, OpenSSL-generated certs for `localhost` |
| Timeouts | 10 s per test, 30 s for `timeout=long` |
| Parallelism | 24 batch browsers for the whole run |
| Wall-clock time | 56 minutes |
| Sum of per-test time | 22.2 h (last run 26.8 h) |

The run was not interrupted. The checkout, manifest and certificates were
made fresh for it, because the earlier ones were no longer on the machine;
the earlier runs' raw results were gone too, so this report compares totals
and areas with the last report and cannot list per-file changes.

## Headline

| Metric | 2026-11-22 | 2026-11-29 | Change |
|---|---|---|---|
| Files fully passing | 14,149 | **14,596** | +447 |
| File-weighted score (mean per-file pass fraction) | 44.4 % | **45.9 %** | +1.5 pts |
| File-weighted score over measured files | 46.6 % (38,583) | **47.7 %** (38,888) | +1.1 pts |
| Subtests passing | 1,638,986 / 2,157,874 (76.0 %) | **1,653,664 / 2,170,980 (76.2 %)** | +14,678 |
| Subtests passing, excluding `encoding/` | 541,177 / 1,005,505 (53.8 %) | 555,855 / 1,018,611 (54.6 %) | +14,678 |

Harness outcome per file:

| Harness | 2026-11-22 | 2026-11-29 |
|---|---|---|
| OK | 33,886 | 34,412 |
| TIMEOUT | 4,398 | 4,177 |
| ERROR | 2,140 | 1,862 |
| NORESULT | 43 | 21 |
| CRASH | 5 | 0 |

## The numbers are stable

To see how much of this is noise, `IndexedDB`, `service-workers` and
`webaudio` (1,501 files) were run again afterwards with 8 jobs instead of 24.
One file changed, by one subtest
(`service-workers/cache-storage/cache-add.https.any.serviceworker.html`,
19 → 20 of 24). The area scores were identical to one decimal. Running the
whole suite with 24 jobs, as the last report suggested, removed the noise
that the memory-starved half of that run had.

## What changed since 2026-11-22

Per-file comparison is not possible, so this is by area. Areas not listed
moved by less than half a point.

| Area | Files | Score then → now | Note |
|---|---|---|---|
| css | 8,291 | 52.2 → **57.1 %** | harness errors 402 → 126: the `css-typed-om` errors are gone |
| referrer-policy | 1,482 | 57.0 → **67.2 %** | timeouts 219 → 10 in the generated tests |
| html | 9,211 | 58.4 → 58.5 % | flat; 1,156 timeouts (1,158 last time) |
| service-workers | 332 | 26.2 → 26.6 % | |
| fetch | 948 | 47.8 → 47.9 % | |
| IndexedDB | 820 | 56.6 → 56.6 % | unchanged: 3,218 of 5,816 subtests both times |
| editing | 734 | 15.7 → 15.7 % | unchanged: 28,169 of 115,050 subtests both times |
| wasm | 538 | 38.2 → 38.2 % | unchanged: 34,367 of 192,109 subtests both times |

Almost all of the gain is in `css` and `referrer-policy`.

## Crashes: fixed

No file crashed the browser. The six module-script files that died with an
access violation last time now run:

| File | Now |
|---|---|
| `/fetch/metadata/generated/script-module-import-static.sub.html` | 5 / 18 |
| `/fetch/metadata/generated/script-module-import-dynamic.sub.html` | 5 / 18 |
| `/import-maps/acquiring/dynamic-import.html` | 2 / 2 |
| `/resource-timing/render-blocking-status-script.html` | 0 / 1 |

## Hangs: 19 files stop the browser

21 files ended without a result. Run again alone, two of them report
normally (`fetch/api/basic/response-null-body.any.{worker,serviceworker}.html`,
1 / 11 each). The other 19 hang every time: the browser stops answering, the
harness timeout never fires, and the runner kills the process 15 s after the
deadline.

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
- `/webcodecs/videoFrame-createImageBitmap.any.html`
- `/webmessaging/with-ports/011.html`
- `/webmessaging/without-ports/011.html`
- `/webrtc/rtp-stats-lifetime.https.html`
- `/workers/interfaces/DedicatedWorkerGlobalScope/postMessage/imagedata-cloned-canvas-in-array.html`
- `/xhr/abort-during-done.window.html`

A page that can make the browser stop responding is a denial of service, so
these matter more than their count. I have not looked for the cause of any
of them.

## Regressions from the last report that are still open

The last report listed regressions that reproduced. These are still at the
regressed value:

| File | Now | Before the regression |
|---|---|---|
| `text-module/ignore-content-type.any.html` (and worker variants) | 92 / 106 | 102 / 106 |
| `dom/events/Event-dispatch-single-activation-behavior.html` | 111 / 132 | 132 / 132 |
| `css/selectors/invalidation/not-pseudo-containing-complex-in-has.html` | 419 / 460 | 428 |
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
| html | 9,211 | 58.5 % | 3,825 | 1,156 timeouts: 361 in `html/browsers`, 350 in `html/semantics`, 155 in `cross-origin-opener-policy` |
| css | 8,291 | 57.1 % | 3,559 | 409 timeouts (193 in `css/selectors`, 60 in `css-view-transitions`), 78 errors in `css-conditional` |
| svg | 800 | 20.1 % | 639 | 240 timeouts, mostly `svg/painting` and `svg/geometry` |
| editing | 734 | 15.7 % | 619 | 28,169 / 115,050 subtests: `execCommand` behaviour |
| websockets | 800 | 30.3 % | 558 | 135 harness errors |
| speculation-rules | 551 | 2.4 % | 538 | 394 errors: not implemented |
| content-security-policy | 949 | 45.0 % | 522 | 214 timeouts |
| fetch | 948 | 47.9 % | 493 | 109 timeouts |
| navigation-api | 522 | 5.5 % | 493 | 177 timeouts, 58 errors: API largely missing |
| referrer-policy | 1,482 | 67.2 % | 486 | failing subtests, no longer timeouts |
| IndexedDB | 820 | 56.6 % | 356 | 139 files are one subtest short |
| wasm | 538 | 38.2 % | 332 | 34,367 / 192,109 subtests |
| webaudio | 349 | 23.0 % | 269 | |
| WebCryptoAPI | 340 | 22.5 % | 264 | 62 errors, 45 of them in `generateKey` |
| webrtc | 270 | 7.9 % | 249 | 134 timeouts |
| service-workers | 332 | 26.6 % | 244 | 109 timeouts |
| pointerevents | 262 | 20.6 % | 208 | 79 timeouts |

Out of scope or device-bound, as before: `webnn`, `ai`, `webmcp`, `webxr`,
`webcodecs`, `bluetooth`, `webtransport`, `fedcm`, `webauthn`, payment and
sensor APIs, and the accessibility-tree suites.

## Files one subtest short

8,729 files ran to the end and failed exactly one subtest. They are the
cheapest gains in files fully passing:

| Area | Files one subtest short |
|---|---|
| html | 2,079 |
| css | 1,418 |
| websockets | 309 |
| svg | 287 |
| referrer-policy | 265 |
| navigation-api | 234 |
| fetch | 159 |
| IndexedDB | 139 |
| webaudio | 139 |
| content-security-policy | 136 |

In `IndexedDB` these fall into a few causes that each cover several files,
because every `.any.js` test runs in four globals: a store or index that
was deleted does not throw `InvalidStateError`, exceptions are thrown in the
wrong order, `count` is not range-checked, `success` events skip the capture
phase on the transaction and the database, and a cursor does not see records
deleted while it iterates.

## Suggested next steps

1. **The 19 hangs.** Find why the harness timeout does not fire; one cause
   may cover several.
2. **IndexedDB one-subtest files.** A few causes, four files each.
3. **The open regressions above.** Text modules and Event activation are
   each one cause across several files.
4. **html timeouts.** `html/browsers`, `html/semantics` and
   `cross-origin-opener-policy` hold 866 of them.
5. **`css/selectors` timeouts.** 193 files.

## Fixed after this run

The IndexedDB causes listed under *Files one subtest short* were fixed on
the same branch as this report. Rerunning the `IndexedDB` directory against
the fixed build, compared with the full run:

| | Full run | After the fixes |
|---|---|---|
| Files fully passing | 340 / 820 | **466 / 820** |
| Subtests passing | 3,218 / 5,816 | **3,552 / 5,816** |

126 files pass that did not, which is 34 distinct tests across the window,
worker, shared worker and service worker globals. 48 more files gained
subtests without passing fully, and no file lost any. The rest of the suite
was not rerun: the change is confined to the IndexedDB script.

Two things seen along the way are still open:

- **Aborted transactions are not rolled back.** The storage backend has no
  rollback, so `idbfactory_open` ("error in upgradeneeded resets db") and
  the `transaction-abort-*-metadata-revert` tests cannot pass yet.
- **Cursors are slow.** Each step is a `setTimeout(0)` task, about 4 ms
  apart: walking 3,000 records while updating them takes 23 s. This was
  the same before the fixes.

## Reproducing

```sh
cd ~/wpt && ./wpt manifest && ./wpt serve --config wpt-config.json   # browser_host=localhost, ssl type=openssl
CURL_CA_BUNDLE=<openssl base_path>/cacert.pem \
  scripts/wpt-full.py --wpt-root=~/wpt --jobs=24 --results=full.jsonl
```

On Windows, put `C:/msys64/ucrt64/bin` on `PATH` for the runner and the
server, and pass individual tests to the runner with `--paths-from`, as the
last report describes. `./wpt serve` ran under Python 3.15 without changes.
