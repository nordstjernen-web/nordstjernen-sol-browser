# Testing Nordstjernen with the web-platform-tests (WPT)

Nordstjernen can run [web-platform-tests](https://github.com/web-platform-tests/wpt)
testharness.js tests headlessly and report per-subtest results. This is
the cross-browser conformance suite shared by Chromium, Gecko, and
WebKit; running slices of it against Nordstjernen is a fast way to find
and track engine gaps.

## Scope

Supported: **testharness.js tests** — plain `.html` tests and the
server-generated `.any.html` / `.window.html` wrappers for `.any.js`
and `.window.js` files.

Reftests run through a separate runner, `scripts/wpt-reftest.py`; see
[Reftests](#reftests) below.

Not supported by `wpt-run.sh`: reftests, crashtests, `.worker.js` /
service-worker tests, wdspec tests, manual tests, and print tests.
During enumeration
the runner only picks up `.html`/`.htm`, `.any.js`, and `.window.js`
files that reference `testharness.js`, and skips `resources/`,
`support/`, `tools/`, and `crashtests/` directories plus `*-ref.html`
and `*-manual.html` files. A test that declares
`<meta name="variant">` entries is run once per variant.

## One-time setup

Clone WPT and install its hosts entries (the WPT server expects
`web-platform.test` and friends to resolve to 127.0.0.1):

```sh
git clone --depth 1 https://github.com/web-platform-tests/wpt.git ~/wpt
cd ~/wpt && ./wpt make-hosts-file | sudo tee -a /etc/hosts
```

WPT's server only needs Python 3; everything else is vendored in its
checkout.

## Running tests

Build the browser first (`scripts/dev.sh build`), then:

```sh
# A directory of tests
scripts/wpt-run.sh --wpt-root=~/wpt dom/events

# Individual tests (paths relative to the WPT checkout)
scripts/wpt-run.sh --wpt-root=~/wpt url/url-tojson.any.js dom/nodes/Element-tagName.html

# Just enumerate, don't run
scripts/wpt-run.sh --wpt-root=~/wpt --list dom/events
```

The runner starts `./wpt serve` itself (and stops it on exit) unless a
server is already reachable; pass `--no-serve` to require an external
server. Other options: `--base=URL` (default
`http://web-platform.test:8000`; with a `localhost`/`127.0.0.1` base the
auto-started server is configured for `localhost`, which suits
origin-insensitive tests without hosts entries), `--timeout-ms=N` per
test (default 15000), `--jobs=N` for how many tests run at once (default:
the number of CPUs; each test still gets a fresh private browser
process, so results do not depend on it), and `--results=FILE` to append
one JSON line per test, in enumeration order whatever order the tests
finish in:

```json
{"test":"/url/url-tojson.any.html","exit":0,"result":{"harness":"OK","message":null,"subtests":[...]}}
```

The runner exits 0 only when every test file ran without failures.
`NS_BIN` overrides the browser binary (default
`builddir/src/gtk/nordstjernen`) and `NS_WPT_ROOT` supplies a default
for `--wpt-root`.

## Reftests

Most CSS layout tests in WPT are reftests: a test page and a reference
page that must look the same (`<link rel="match">`) or different
(`<link rel="mismatch">`). `scripts/wpt-reftest.py` renders both with
`--dump=png` at 800x600 and compares them the way wptrunner does:
pixel for pixel, or within the ranges of a `<meta name="fuzzy">`. A
test passes when it matches at least one `match` reference and differs
from every `mismatch` reference. It needs Python 3 with Pillow.

```sh
scripts/wpt-reftest.py --wpt-root=~/wpt css/CSS2/floats css/css-flexbox
scripts/wpt-reftest.py --wpt-root=~/wpt --results=before.tsv css/css-grid
scripts/wpt-reftest.py --wpt-root=~/wpt --baseline=before.tsv css/css-grid
```

`--results` writes one tab-separated line per test (path, status,
largest channel difference, differing pixels, reference, note) as the
tests finish, and `--resume` continues a run that stopped. With
`--baseline` the run lists the tests that changed against an earlier
results file and exits 1 when a test that passed there fails now, so
it can gate a change. `--diffs=DIR` saves a test | reference |
difference strip for every failure. `--chrome=PATH` renders with
Chrome instead, which tells the tests Nordstjernen fails apart from
the ones Chrome fails too.

The pages are served by a static HTTP server rooted at the checkout,
so `.sub.` tests, print tests and paged reftests are skipped, and the
references of a reference are not followed. Nordstjernen's PNG is as
tall as the document; both images are padded to 800x600 with the
page's own background colour before they are compared.

## Running the whole suite

`scripts/wpt-full.py` runs every testharness.js URL listed in the
checkout's `MANIFEST.json` — about 40,000, including `.worker`,
`.sharedworker` and `.serviceworker` variants, `?variant` URLs, and the
`.https.`/`.h2.` tests, which go to the HTTPS and HTTP/2 ports. Generate
the manifest once with `./wpt manifest`, start `./wpt serve`, then:

```sh
scripts/wpt-full.py --wpt-root=~/wpt --jobs=8 --results=full.jsonl
scripts/wpt-full.py --wpt-root=~/wpt --results=dom.jsonl dom url
scripts/wpt-full.py --summary-only --wpt-root=~/wpt --results=full.jsonl --tsv=full.tsv
```

Each job keeps one browser running in `--wpt-batch` mode and feeds it
URLs, restarting it every `--batch-size` tests (default 200), after a
crash, or when a test overruns its deadline; `--no-batch` starts a
fresh process per test instead. Tests marked `<meta name=timeout
content=long>` get `--long-timeout-ms` (default 30000), the others
`--timeout-ms` (default 10000, testharness.js's own default). The
results file gets one JSON line per URL as it finishes, and a rerun
with the same `--results` skips the URLs already in it, so an
interrupted run resumes. The default bases are
`http://localhost:8000`, `https://localhost:8443` and
`https://localhost:9000`, which work without hosts entries, since libcurl
resolves `*.localhost` itself; serve with
`{"browser_host": "localhost", "check_subdomains": false}` and, for
HTTPS, point `CURL_CA_BUNDLE` at a bundle that includes the server's CA.
The latest whole-suite result with this driver, with its caveats and the
ranked gaps, is [wpt-full-report-2026-12-05.md](wpt-full-report-2026-12-05.md).
The latest full run through wptrunner, every test type with memory
tracking, is [wpt-full-report-2026-12-10.md](wpt-full-report-2026-12-10.md).

## wptrunner and wpt.fyi

WPT's own runner drives Nordstjernen through its WebDriver server
([webdriver.md](webdriver.md)) as the `nordstjernen` product
(`tools/wptrunner/wptrunner/browsers/nordstjernen.py`, proposed upstream
in web-platform-tests/wpt#66268; until it lands, apply that commit from
the `nordstjernen-product` branch of a WPT fork):

```sh
cd ~/wpt
./wpt make-hosts-file | sudo tee -a /etc/hosts
./wpt run --binary=/path/to/nordstjernen --log-wptreport=report.json \
    nordstjernen dom/
```

The browser is its own driver, so no `--webdriver-binary` is needed, and
the product passes WPT's CA to it as `CURL_CA_BUNDLE` for the HTTPS tests.

`.github/workflows/wpt-nightly.yml` runs the whole suite this way every
night: it builds an AppImage, checks out WPT's `epochs/daily` branch, runs
it in 20 chunks with no expectation files or skipped directories, and
keeps the gzipped `wptreport` of each chunk as the run's `wptreport-all`
artifact for 30 days. The score is shown in the run summary. A manual run
can take a smaller chunk count, or test paths instead of the whole suite
(such a run uploads nothing to wpt.fyi).
Once the `WPT_FYI_USER` and `WPT_FYI_PASSWORD` repository secrets hold
the uploader credentials that wpt.fyi issues
(web-platform-tests/wpt.fyi#5400), the reports are also uploaded to
`staging.wpt.fyi` with the labels `experimental,master`. Once staging
looks right, set the repository variable `WPT_FYI_UPLOAD` to
`production` to send the nightly runs to wpt.fyi itself.

## Related scripts

- `scripts/wpt-score.sh --wpt-root=DIR [PATH...]` — runs the tracked
  slice (or part of it) through `wpt-run.sh` and updates
  [wpt-scores.md](wpt-scores.md), `wpt-subtests.tsv`, and a snapshot in
  `wpt-runs/`.
- `scripts/wpt-fast.sh [--fast-root=DIR] [--jobs=N] [PATH...]` — runs
  the [wpt-fast](https://github.com/nordstjernen-web/wpt-fast) checkout
  in parallel, writes a `wptreport.json` (`--out=FILE`) and prints the
  per-standard scores through the checkout's `./wpt-score`.
- `scripts/wpt-local.sh PATH...` — quick iteration against a plain
  static HTTP server instead of `./wpt serve` (no multi-origin or
  server-side tests).
- `scripts/wpt-estimate.sh --wpt-root=DIR [--sample=N]` — extrapolates
  a whole-suite pass count from a random sample; needs a running WPT
  server.

## Running a single test by hand

The runner is a thin loop around the browser's headless WPT mode,
which is also usable directly against any URL serving a testharness.js
test:

```sh
./builddir/src/gtk/nordstjernen --wpt http://web-platform.test:8000/dom/events/CustomEvent.html
./builddir/src/gtk/nordstjernen --wpt --wpt-timeout-ms=30000 http://localhost:8000/some/test.html
```

Output on stdout, one line per subtest:

```
WPT HARNESS OK
WPT PASS sync pass
WPT FAIL sync fail | assert_equals: math expected 3 but got 2
WPT SUMMARY total=2 pass=1 fail=1 timeout=0 notrun=0 precondition_failed=0
WPT JSON {"harness":"OK","message":null,"subtests":[...]}
```

Exit codes: `0` — harness OK (or `PRECONDITION_FAILED`) and every
subtest passed; `1` — at least one subtest failed, timed out, or did
not run (or the harness errored); `2` — the page never produced results
before the timeout (testharness.js missing, or tests hung).

`--wpt` runs in private mode, so cookies, localStorage and IndexedDB
written by tests stay in memory and never reach the profile, and it
does not settle before polling for results (pass `--settle-ms=N` to
restore a fixed wait).

`--wpt-batch` keeps the browser running and reads one test per line
from stdin, optionally prefixed with a timeout in milliseconds
(`10000 http://localhost:8000/dom/nodes/Node-cloneNode.html`). It
prints `WPT BATCH READY` once, then `WPT BEGIN URL`, the usual report,
and `WPT END rc=N` for each test, and clears cookies, the HTTP cache
and preloads between tests.

## How it works

`--wpt` makes the headless driver inject a hook script
(`data/js/wpt-hook.js`, embedded into the binary at build time) into
the fresh JS context before any document script runs. The hook places
an accessor trap on `globalThis.add_completion_callback`; when
testharness.js defines that function the trap restores the plain
function and registers a completion callback with the harness —
immediately if possible, otherwise from a microtask, since
testharness.js creates its internal `Tests` object after exposing the
API. The driver's poll also registers the callback as a last resort if
neither attempt succeeded. On completion the callback serializes the
harness status and every subtest result into globals that the driver
polls from C (`src/headless.c`), prints, and turns into the exit code.
Because registration happens before the test script executes, even
tests that complete synchronously during parsing are captured. No
modification of the WPT checkout (e.g. replacing
`testharnessreport.js`) is needed.

Once registered, the hook calls `setup({explicit_timeout: true})`, as
wptrunner does, so the harness's own 10 s / 60 s timer is off and the
driver's `--wpt-timeout-ms` is the only deadline. When it passes, the
driver calls testharness.js's `timeout()`: the harness marks the
unfinished subtests TIMEOUT and reports, so a stuck file still yields
the results of the subtests that did finish. Only a page whose harness
never loaded ends with the bare `WPT HARNESS TIMEOUT` line.
