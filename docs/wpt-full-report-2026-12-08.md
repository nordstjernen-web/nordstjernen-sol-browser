# Full WPT run through wptrunner — 2026-12-08

The first full run of web-platform-tests through WPT's own runner,
`./wpt run nordstjernen`, with the `nordstjernen` product from
[web-platform-tests/wpt#66268](https://github.com/web-platform-tests/wpt/pull/66268).
This is the harness wpt.fyi results come from, and the same command the
nightly CI workflow (`.github/workflows/wpt-nightly.yml`) runs on Linux.
Unlike the earlier reports, which used the in-tree headless driver and ran
testharness tests only, it runs every test type Nordstjernen supports:
testharness, reftest, crashtest and the WebDriver spec tests (wdspec).

| | |
|---|---|
| Browser | `main` @ `e2dbb5998`, 1.0.56-dev, Windows 11 / MSYS2 UCRT64 build |
| WPT checkout | `web-platform-tests/wpt` master @ `7291071b8` (2026-12-07) plus the product commit |
| Command | `wpt run --test-types testharness reftest crashtest wdspec --processes=12 --no-restart-on-unexpected nordstjernen` |
| Expectations | none: every test runs, crashes and timeouts are kept |
| Wall-clock time | 3 h 40 min with 12 browsers |
| Tests run | 73,879 (81 skipped by the harness) |

## Headline

wpt.fyi-style score: each test counts once, as the fraction of its subtests
that pass (a reftest or crashtest is 0 or 1).

| Metric | Result |
|---|---|
| **Score over all 73,879 tests** | **36,494 (49.4 %)** |
| testharness, file-weighted | 46.8 % of 41,040 files; 15,129 files fully pass |
| testharness subtests | 1,660,722 / 2,176,146 (76.3 %) |
| testharness subtests, excluding `encoding/` | 562,902 / 1,023,752 (55.0 %) |
| reftests | 15,005 / 29,932 pass (50.1 %) |
| crashtests | 2,144 / 2,204 pass (97.3 %) |
| wdspec subtests | 2,096 / 9,521 (22.0 %) |

### Compared with the 2026-12-05 run

On the testharness tests both harnesses run, the numbers line up: 46.8 %
file-weighted against 46.1 % then, and 76.3 % of subtests against 76.2 %.
The small gain comes from a newer WPT checkout and the engine changes since,
so the in-tree driver remains a fair proxy for the testharness share of
wpt.fyi. The reftests, crashtests and wdspec tests are new in this run and
bring the all-tests score to 49.4 %.

## Harness status

| Status | testharness | reftest | crashtest | wdspec |
|---|---|---|---|---|
| OK / PASS | 35,011 | 15,005 | 2,144 | 691 |
| FAIL | — | 14,499 | — | — |
| TIMEOUT | 3,387 | 420 | 57 | 12 |
| ERROR | 2,499 | 6 | 1 | — |
| CRASH | 62 | 2 | 2 | — |
| SKIP | 81 | — | — | — |

## Areas by tests lost

The tests not passed (`tests − score`) are what each area costs the headline.

| Area | Tests | Score | % | Lost |
|---|---|---|---|---|
| css | 36,218 | 19,543.7 | 54.0 | 16,674 |
| html | 11,065 | 6,423.5 | 58.1 | 4,642 |
| svg | 1,601 | 555.0 | 34.7 | 1,046 |
| webnn | 622 | 2.3 | 0.4 | 620 |
| editing | 895 | 292.8 | 32.7 | 602 |
| webdriver | 703 | 128.2 | 18.2 | 575 |
| websockets | 800 | 247.3 | 30.9 | 553 |
| speculation-rules | 551 | 12.2 | 2.2 | 539 |
| content-security-policy | 982 | 464.7 | 47.3 | 517 |
| navigation-api | 537 | 30.7 | 5.7 | 506 |
| fetch | 969 | 486.4 | 50.2 | 483 |
| wasm | 628 | 209.2 | 33.3 | 419 |
| referrer-policy | 1,483 | 1,111.9 | 75.0 | 371 |
| webcodecs | 365 | 5.1 | 1.4 | 360 |
| mathml | 635 | 279.3 | 44.0 | 356 |

`webnn` and `ai` are AI-style APIs Nordstjernen deliberately does not ship;
they stay at zero.

## Problems the run found

- **66 crashes, 35 of them in `content-security-policy/`.** The browser
  stopped responding on CSP reporting and `img-src` tests, on
  `document.open()` during navigation (`html/webappapis/dynamic-markup-insertion/opening-the-input-stream/`),
  and on a few others such as `xhr/abort-during-done.window.html` and
  `css/selectors/invalidation/has-complexity.html`. Every one is a renderer
  hang or crash worth fixing before the numbers are published.
- **2,506 ERRORs.** 435 are standalone `.svg` and `.xml` testharness
  documents whose scripts do not run; the rest cluster in
  `speculation-rules`, `bluetooth`, `websockets`, `webcodecs` and
  `navigation-api`, mostly APIs that are missing and throw at load.
- **3,876 TIMEOUTs**, led by `html/` (1,103), `css/` (370), `webvtt/` (254)
  and `content-security-policy/` (230).
- **wdspec** reaches only 22 % of subtests: the WebDriver server implements
  the commands wptrunner needs but not the full classic and BiDi surface.

## Harness fixes this run needed

The first attempt stopped one worker for good: tests that use a proxy
auto-config file asked for a PAC proxy in the WebDriver session, Nordstjernen
refused the session, and after five failed restarts wptrunner dropped 3,323
queued tests. The product now declares `supports_pac=False`, as Safari and
Servo do, so those tests run without the proxy.
