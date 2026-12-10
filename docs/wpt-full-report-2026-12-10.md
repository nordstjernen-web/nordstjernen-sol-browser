# Full WPT run through wptrunner — 2026-12-10

The second full run of web-platform-tests through WPT's own runner,
`./wpt run nordstjernen`, on the same WPT checkout as the
[2026-12-08 report](wpt-full-report-2026-12-08.md), so the two compare test
for test. This run also watched the renderer's memory throughout and
swept the QuickJS heap for leaks; the fixes that came out of that are
listed below.

| | |
|---|---|
| Browser | `wpt/full-run-2026-12-09` @ `40cce546e` (installed snapshot), 1.0.56-dev, Windows 11 / MSYS2 UCRT64 build |
| WPT checkout | `web-platform-tests/wpt` master @ `7291071b8` (2026-12-07) plus the product commit `759cc8eb1` |
| Command | `wpt run --no-manifest-update --no-manifest-download --processes=10 --no-restart-on-unexpected --no-pause-after-test --no-fail-on-unexpected nordstjernen` |
| Expectations | none: every test runs, crashes and timeouts are kept |
| Wall-clock time | 7 h 29 min with 10 browsers, then 37 min for the 3,810 tests three workers dropped (see below) |
| Tests run | 73,879 (81 skipped by the harness) |

The snapshot includes the WebDriver window-size and element-screenshot
fixes and the NodeIterator leak fix. The IndexedDB, body-stream and
SourceBuffer fixes landed after it and are not in these numbers.

## Headline

wpt.fyi-style score: each test counts once, as the fraction of its subtests
that pass (a reftest or crashtest is 0 or 1).

| Metric | 2026-12-08 | This run |
|---|---|---|
| **Score over all tests** | 36,494 / 73,879 (49.4 %) | **36,508 / 73,879 (49.4 %)** |
| testharness subtests | 1,660,722 / 2,176,146 (76.3 %) | 1,661,183 / 2,176,288 (76.3 %) |
| testharness subtests, excluding `encoding/` | 562,902 / 1,023,752 (55.0 %) | 563,363 / 1,023,894 (55.0 %) |
| testharness files fully passing | 15,129 / 41,040 | 15,146 / 41,040 |
| reftests passing | 15,005 / 29,932 (50.1 %) | 14,996 / 29,932 (50.1 %) |
| crashtests passing | 2,144 / 2,204 (97.3 %) | 2,144 / 2,204 (97.3 %) |
| wdspec subtests | 2,096 / 9,509 (22.0 %) | 2,099 / 9,787 (21.4 %) |

134 tests improved and 100 regressed. The score barely moves, which is
expected: only two days of engine work separate the runs. What changed is
how the run behaves: crashes fell from 66 to 25, and every reftest now
renders in the 800 × 600 viewport it was written for.

### Reftests at the right size

The 2026-12-08 run logged "Unexpected viewport size (816,695)" 44,673
times: wptrunner sizes the window to `800 + (outerWidth − innerWidth)`, and
the WebDriver window rect reported the viewport, not the window, so every
reftest rendered 16 × 95 pixels too large. The window rect is now the outer
window, and the warning is gone. The reftest total hardly moved (51 PASS →
FAIL, 42 FAIL → PASS). Of the losses, the `css-fonts` ones pass when rerun
alone, with either build, so they are web-font timing under load;
`css/CSS2/tables/table-anonymous-objects-081` to `-084` fail
reproducibly and are worth a look.

## Harness status

| Status | testharness | reftest | crashtest | wdspec |
|---|---|---|---|---|
| OK / PASS | 35,042 (+31) | 14,996 (−9) | 2,144 | 695 (+4) |
| FAIL | — | 14,511 (+12) | — | — |
| TIMEOUT | 3,386 (−1) | 421 (+1) | 57 | 8 (−4) |
| ERROR | 2,508 (+9) | 4 (−2) | 1 | — |
| CRASH | 23 (−39) | 0 (−2) | 2 | — |
| SKIP | 81 | — | — | — |

## Areas by tests lost

The tests not passed (`tests − score`) are what each area costs the headline.

| Area | Tests | Score | % | Lost | Change |
|---|---|---|---|---|---|
| css | 36,218 | 19,525.5 | 53.9 | 16,692 | −18.2 |
| html | 11,065 | 6,442.2 | 58.2 | 4,623 | +18.7 |
| svg | 1,601 | 558.0 | 34.9 | 1,043 | +3.0 |
| webnn | 622 | 2.3 | 0.4 | 620 | 0 |
| editing | 895 | 292.8 | 32.7 | 602 | 0 |
| webdriver | 703 | 128.3 | 18.2 | 575 | 0 |
| websockets | 800 | 247.3 | 30.9 | 553 | 0 |
| speculation-rules | 551 | 12.2 | 2.2 | 539 | 0 |
| navigation-api | 537 | 30.7 | 5.7 | 506 | 0 |
| content-security-policy | 982 | 476.2 | 48.5 | 506 | +11.5 |
| fetch | 969 | 482.8 | 49.8 | 486 | −3.6 |
| wasm | 628 | 209.2 | 33.3 | 419 | 0 |
| referrer-policy | 1,483 | 1,112.1 | 75.0 | 371 | +0.2 |
| webcodecs | 365 | 5.1 | 1.4 | 360 | 0 |
| mathml | 635 | 279.3 | 44.0 | 356 | 0 |

`webnn` is an AI-style API Nordstjernen deliberately does not ship; it
stays at zero. The `html` gain is media-element seeking and text tracks
that no longer time out, speculative-parsing stylesheet tests and
cross-site MessageChannel transfers. The `content-security-policy` gain is
the crashes that are gone.

## Problems the run found

- **25 crashes**, down from 66. All but one of the CSP crashes are gone;
  what is left clusters in `document.open()` during navigation
  (`html/webappapis/dynamic-markup-insertion/opening-the-input-stream/`,
  5), sandboxed frames and popups (4) and form submission (3). One is new:
  `html/browsers/browsing-the-web/navigating-across-documents/anchor-fragment-form-submit-withpath.html`.
  `streams/readable-streams/crashtests/exception-during-size-while-pulling.html`
  was the memory runaway fixed below.
- **2,513 ERRORs**, led by `css` (327), `speculation-rules` (295), `svg`
  (243, standalone `.svg` testharness documents) and `html` (238).
- **3,872 TIMEOUTs**, led by `html/` (1,096), `css/` (369), `webvtt/` (254)
  and `content-security-policy/` (252).

## Memory

A sampler recorded every Nordstjernen process every few seconds during
the run. Of the renderers, 26 went over 400 MB and 10 over 1 GB, all
short-lived: each was gone within a minute. Most renderers stayed between
40 and 150 MB. The run log's test start times and the report's durations
give the tests in flight while each large renderer lived; rerunning those
tests one at a time found these:

| Test | Peak before | Peak after | Cause |
|---|---|---|---|
| `streams/readable-streams/crashtests/exception-during-size-while-pulling.html` | 1,779 MB | 43 MB | a body stream of non-`Uint8Array` chunks was read forever |
| `IndexedDB/interleaved-cursors-small.any.html` (and `-large`) | 908 MB | 251 MB | each cursor read and decoded its whole range when it opened |
| `media-source/mediasource-appendbuffer-quota-exceeded.html` | 367 MB | 65 MB | one 256 MB cap for every SourceBuffer |
| `webdriver/tests/classic/take_element_screenshot/screenshot.py` | 3.5 GB | normal | a 32768 × 32768 element was rasterised unclipped |

The other big renderers were alive during cross-origin popup, COOP/COEP
and mixed-content tests. Rerun alone, each of those stays near 65 MB, so
what grew there depends on several windows being open at once and is not
pinned down yet. The remaining 251 MB of the IndexedDB test is
testharness itself: each assert keeps formatted copies of its 180 KB
string arguments.

### Leak sweep

A build with QuickJS's `DUMP_LEAKS` ran 8,618 testharness files, sampled
across every area, and reported any object, atom, string or heap block
still alive when the page's JS runtime was freed. It found one leak:
`NodeIterator` did not show its root and reference node to the garbage
collector, so an iterator kept on `window` pinned the whole page heap
after it closed (`dom/idlharness.window.html`). With that fixed, the
whole sweep frees cleanly.

## Fixes made during the run

- WebDriver Get/Set Window Rect and Maximize use the outer window size, so
  reftests render at 800 × 600; one more wdspec window-rect subtest
  passes.
- Take Element Screenshot clips the element to the viewport
  (`test_clip_huge_element_to_viewport` passes).
- `NodeIterator` marks its root and reference node for the GC.
- IndexedDB cursors list keys only and read each value when they reach
  it; `count()`, `getKey()`, `getAllKeys()`, `delete()` and unique-index
  checks never read values. `IndexedDB/`: 3,517 → 3,529 subtests.
- Body readers reject a non-`Uint8Array` stream chunk with a TypeError and
  cancel the stream (+24 subtests in
  `fetch/api/response/response-stream-bad-chunk.any.*`).
- SourceBuffers hold at most 12 MB of audio or 150 MB of video and throw
  the `QuotaExceededError` interface.

Each was checked against the run's snapshot on its WPT directory, and no
subtest was lost.

## How the run went

Three of the ten workers stopped two hours in. Windows ran short of
loopback ports (`WinError 10048`) while other jobs on the machine opened
connections too, the browser could not bind its WebDriver port five times
in a row, and wptrunner gave up on 3,810 queued tests. Those tests were
rerun on their own afterwards with the same snapshot and command, and the
two reports were merged. Everything else ran without a restart.
