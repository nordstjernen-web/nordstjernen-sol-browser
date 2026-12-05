# QuickJS and quickjs-ng: a measured comparison

Nordstjernen's JavaScript engine is a fork of Fabrice Bellard's
[QuickJS](https://github.com/bellard/quickjs) ([quickjs.md](quickjs.md)).
[quickjs-ng](https://github.com/quickjs-ng/quickjs) is the community fork of
the same engine. This report compares the two **upstream** projects, built
without any browser patches, on 5 December 2026.

| | QuickJS | quickjs-ng |
|---|---|---|
| Version | 2026-06-04 | 0.18.0 |
| Commit | `1febd3c` (28 November 2026) | `19e32e1` (29 November 2026) |

## Verdict

**QuickJS is the better base for a browser engine today.** It ran the
benchmark suite 1.6 times faster, used 30 % less memory, and is the only one
of the two with `Intl` and `Temporal`. quickjs-ng's advantages are in the
project around the code: far more contributors, tagged releases, CI on many
more platforms and compilers, and a wider C API. Its one language-level
advantage is V8's stack trace API, which Nordstjernen's fork has added itself.

## Summary

| Metric | QuickJS | quickjs-ng | Better |
|---|---|---|---|
| Benchmarks, 23 ranked kernels, geometric mean | 1.00 | 1.59 times slower | QuickJS |
| Peak memory, 500,000-object script | 117 MB | 166 MB | QuickJS |
| Runtime + context + small eval | 58–84 µs | 105–121 µs | QuickJS |
| Core library size (code + data) | 972 KB | 1,203 KB | QuickJS |
| Feature probes passed, of 55 | 38 (40 with `--experimental`) | 43 | see below |
| `Intl` and `Temporal` | yes, behind a flag | no, not planned | QuickJS |
| V8 stack trace API | no | yes | quickjs-ng |
| test262 files run / unexpected failures | about 52,000 / 14 | about 43,000 / 7 | see below |
| Commits, last 12 months | 217 | 402 | quickjs-ng |
| Commit authors, last 12 months | 6 | 83 | quickjs-ng |
| Tagged releases | none (dated tarballs) | 25 | quickjs-ng |
| CI platforms | Linux, macOS, FreeBSD, MinGW, MSYS2, Cosmopolitan | those plus MSVC, clang-cl, Cygwin, OpenBSD, Android, iOS, WASI, Emscripten, RISC-V | quickjs-ng |
| Public C functions in `quickjs.h` | 233 | 283 | quickjs-ng |

## Method

- **Sources.** `git archive` of the two commits above, as pinned by the
  Northstar browser's wraps. No patch from any browser is applied.
- **Build.** GCC 16.2.0 (MSYS2 UCRT64) on Windows 11, `-O2`, no link-time
  optimisation, each project's own defines. The same flags for both; neither
  project's own build system was used, so their default optimisation levels
  may differ from this.
- **Machine.** AMD Ryzen 5 9600X, 6 cores / 12 threads. Other processes were
  running; timings are the best of five runs per kernel, and the whole suite
  was run five times.
- **Scripts.** [`quickjs-comparison/bench.js`](quickjs-comparison/bench.js),
  [`features.js`](quickjs-comparison/features.js) and
  [`startup.c`](quickjs-comparison/startup.c).
- **test262.** `main` as of 5 December 2026, each engine's own runner and
  `test262.conf`, with `built-ins/Atomics/` excluded for both (see
  [Windows](#windows)).

One platform, one compiler, one optimisation level. Ratios on Linux or with
Clang may differ.

## Performance

Milliseconds, lower is better. "Min" is the fastest of five suite runs.

| Kernel | QuickJS | quickjs-ng | ng / QuickJS |
|---|---|---|---|
| Calls: `fib(30)` | 33.9 | 50.7 | 1.50 |
| Integer loop | 116.7 | 197.9 | 1.70 |
| Float math | 126.6 | 208.7 | 1.65 |
| Objects: allocate, read properties | 176.3 | 306.1 | 1.74 |
| Arrays: push, index, sort | 93.9 | 134.5 | 1.43 |
| Array methods: map, filter, reduce | 98.6 | 154.4 | 1.57 |
| Strings: concat, slice, indexOf | 27.7 | 51.2 | 1.85 |
| String methods: split, join, replace | 48.8 | 79.8 | 1.64 |
| RegExp: `exec` over 1 MB | 12.8 | 20.3 | 1.59 |
| RegExp: literal scan of 2 MB, 20 times | 167.6 | 167.1 | 1.00 |
| JSON: stringify and parse | 134.0 | 271.7 | 2.03 |
| Map/Set, integer keys | 55.2 | 164.7 | 2.98 |
| Map/Set, string keys | 36.8 | 58.8 | 1.60 |
| Object as dictionary | 22.1 | 65.0 | 2.94 |
| Typed arrays: sieve | 118.9 | 246.3 | 2.07 |
| BigInt: 2000! | 0.5 | 1.0 | too short to rank |
| Exceptions: throw and catch | 94.7 | 102.6 | 1.08 |
| Closures | 15.5 | 27.4 | 1.77 |
| Generators and `for-of` | 21.6 | 41.9 | 1.94 |
| Destructuring and spread | 168.5 | 262.9 | 1.56 |
| Date and `toISOString` | 32.8 | 43.2 | 1.32 |
| Parse: `eval` of 500 KB of source | 18.4 | 14.9 | 0.81 |
| Async: `await` loop | 78.5 | 89.0 | 1.13 |
| Promises: `then` and `Promise.all` | 142.1 | 182.0 | 1.28 |
| **Geometric mean, without BigInt** | | | **1.59** (1.62 on medians) |

- QuickJS is faster in 21 of the 23 ranked kernels. Its 2026-06-04 release
  notes credit a custom small-block allocator and interpreter
  micro-optimisations.
- quickjs-ng wins parsing by 19 % and ties the literal regexp scan. The
  BigInt kernel finished in under a millisecond on both and is not ranked.
- The largest gaps are hash-keyed containers: integer-key `Map`/`Set` and
  objects used as dictionaries are about three times slower in quickjs-ng.
- Both engines returned identical results for every kernel.

These are micro-benchmarks of the bare interpreter. In a browser most of a
page's time is spent in DOM, style and layout code that both engines would
share, so the gap on real pages is smaller. An earlier in-browser comparison
on Northstar measured 11 % on Octane and under 2 % on Speedometer for older
versions of both engines.

## Memory and start-up

| | QuickJS | quickjs-ng |
|---|---|---|
| Peak working set, script holding 500,000 objects | 117.4 MB | 166.2 MB |
| Engine's own count of memory allocated, same script | 113.5 MB | 161.6 MB |
| Bytes per object, engine's own count | 64 | 72 |
| `malloc` blocks, same script | 25,817 | 2,601,255 |
| Runtime + context + small eval, in-process | 58–84 µs | 105–121 µs |

QuickJS groups small objects into its own arenas, which is why it makes a
hundred times fewer `malloc` calls. The start-up figures are the range of two
runs of 2,000 iterations each and were noisy; the direction was the same in
both.

## Size

| | QuickJS | quickjs-ng |
|---|---|---|
| Core library, code + data (`quickjs`, `libregexp`, `libunicode`, `dtoa`, `cutils`) | 972 KB | 1,203 KB |
| `Intl` + `Temporal`, code + data | 1,209 KB | none |
| `qjs` executable, stripped | 2.35 MB (with `Intl` and `Temporal`) | 1.36 MB |
| Core source lines | 76,706 | 77,596 |
| `Intl` source lines | 51,515 (33,393 generated locale data) | none |
| `Temporal` source lines | 26,566 (4,091 generated zone data) | none |

The core engines are the same size in source and QuickJS compiles 19 %
smaller. `Intl` and `Temporal` more than double QuickJS's binary; they are
optional at build time (`CONFIG_TEMPORAL_INTL`).

## Language features

55 probes; the full list is in `features.js`. Both engines agree on 47.

| Feature | QuickJS | quickjs-ng |
|---|---|---|
| `Intl` (ECMA-402) | with `--experimental` | no |
| `Temporal` | with `--experimental` | no |
| `Atomics.waitAsync` | yes | no |
| `Error.captureStackTrace` | no | yes |
| `Error.prepareStackTrace` | no | yes |
| `Error.stackTraceLimit` | no | yes |
| `queueMicrotask`, `navigator`, `DOMException` on the bare global | no | yes |

Present in both: everything probed from ES2023 to ES2026, including
`Array.fromAsync`, `using` and `await using` with `DisposableStack`,
`Iterator.zip`, `Iterator.concat`, iterator helpers, `Promise.try`,
`RegExp.escape`, `Float16Array`, `Math.sumPrecise`, `Uint8Array.fromBase64`,
`Map.prototype.getOrInsert`, `JSON.rawJSON`, resizable and immutable
`ArrayBuffer`, `WeakRef` and `FinalizationRegistry`.

Absent from both: `ShadowRealm`, decorators, `import defer`, proper tail
calls, the legacy `RegExp.$1` statics, `Function.prototype.caller`, and a
`stack` that starts with `Name: message`. The RegExp `v` flag is partial in
both: `/a/v` and `[\w&&[^\d]]` compile, while `[\p{L}--[a-z]]`, `\q{abc}` and
`\p{RGI_Emoji}` are rejected.

quickjs-ng's documentation says it is unlikely ever to support `Intl`, for
size reasons. Error messages differ only slightly: QuickJS quotes the name in
`'x' is not defined`, quickjs-ng does not.

## test262

Each engine with its own runner and configuration, against the same test262
checkout (53,828 test files).

| | QuickJS | quickjs-ng |
|---|---|---|
| Features marked `skip` in the shipped configuration | 8 | 29 |
| Skips `Temporal` (4,626 files) | no | yes |
| Skips `Intl` features and excludes `intl402/` (3,409 files) | no | yes |
| Excludes `staging/` (1,487 files) | no | yes, except explicit resource management |
| Tests skipped + excluded in this run | 680 + 436 | 5,375 + 5,247 |
| Known failures listed in the shipped `test262_errors.txt` | 19 files | 42 files |
| Failures not in that list, this run | 14 files | 7 files |
| Wall time, 12 threads | 109 s | 101 s |

The runners count differently (quickjs-ng reported 82,554 runs because it
counts strict and sloppy runs separately; QuickJS reported 52,709), so totals
are not comparable. Counted by file, QuickJS runs about 10,000 more tests
than quickjs-ng, almost all of them `Temporal`, `Intl` and `staging`.

The unexpected failures:

- **Seven are shared.** Six are TypedArray tests over an immutable
  `ArrayBuffer` and one is `ArrayIteratorPrototype.next` reading the index
  before the length. test262 `main` is newer than either project's pinned
  copy.
- **Seven are QuickJS only.** Three are in `Temporal` and one in
  `Intl.Locale`, areas quickjs-ng does not run. Three are `Date` tests whose
  messages match the Windows defect in the next section; they were not rerun
  on Linux.

The seven shared failures and the four `Temporal`/`Intl` ones are the same
eleven that Nordstjernen's fork showed on Windows in its own full run, so
they come from upstream and newer tests, not from the fork or from Windows.

## Windows

Two upstream QuickJS defects showed up on Windows; quickjs-ng has neither.

- **`Date` ignores daylight saving time and treats dates before 1970 as
  UTC.** This is the likely cause of the three `Date` failures above.
  Nordstjernen's fork fixed it on 5 December 2026.
- **The test262 runner hangs in the `Atomics` agent tests.** The first run
  sat at 22,433 tests for seven minutes with two cores busy and had to be
  stopped. `built-ins/Atomics/` (389 files) is therefore excluded from both
  runs. Nordstjernen's copy of the runner does not hang.

quickjs-ng treats Windows as a primary platform: it builds with MSVC for x64,
x86 and ARM64 and with clang-cl, and tests all of them in CI. QuickJS's CI
covers Windows through MinGW and MSYS2 only.

## Embedding API

| | QuickJS | quickjs-ng |
|---|---|---|
| `JS_*` functions declared in `quickjs.h` | 233 | 283 |
| Only in this engine | 36 | 86 |
| Build system | Makefile | CMake and Meson |
| Symbol export macro for shared libraries | no | `JS_EXTERN` |

- **Only in quickjs-ng:** class tests (`JS_IsMap`, `JS_IsPromise`,
  `JS_IsProxy`, `JS_IsRegExp`, …), typed error constructors
  (`JS_NewTypeError`, …), `JS_NewProxy`, `JS_PromiseThen`,
  `JS_SetPromiseHook`, `JS_NewObjectFrom`, `JS_NewArrayFrom`, UTF-16 string
  access, `JS_AddIntrinsicDOMException`, `JS_AddPerformance`,
  `JS_FreezeObject`, `JS_SealObject`.
- **Only in QuickJS:** `JS_AddIntrinsicIntl`, `JS_AddIntrinsicTemporal`,
  `JS_SetLocaleCallbacks`, `JS_PrintValue`, the iterator protocol
  (`JS_GetIterator`, `JS_IteratorNext`, `JS_IteratorClose`), `JS_SameValue`,
  `JS_StrictEq`, `JS_NewCConstructor`, 128-bit BigInt conversion, the
  asynchronous `Atomics` waker hooks.

Code written for one engine needs an adapter for the other. Nordstjernen
writes its binding against the quickjs-ng-style names and supplies the
missing ones in `src/ns_quickjs.c`.

## Project health

GitHub figures on 5 December 2026.

| | QuickJS | quickjs-ng |
|---|---|---|
| Repository created | September 2020 | November 2023 |
| Stars | 11,169 | 4,265 |
| Commits, last 12 months | 217 | 402 |
| Commit authors, last 12 months | 6 (209 commits by the maintainer) | 83 (two maintainers wrote 248) |
| Merged pull requests, all time | 33 | 1,042 |
| Open issues / open pull requests | 54 / 44 | 122 / 118 |
| Releases | dated tarballs: 2026-06-04, 2025-09-13, 2025-04-26 | 25 tagged, latest v0.18.0 on 1 November 2026 |
| Licence | MIT | MIT |
| CI workflows | 1 | 8 |
| Sanitizer CI | ASan, MSan, UBSan | ASan, MSan, UBSan, TSan, Valgrind, GC stress |
| Fuzz targets in tree | 7 (`fuzz/`) | 1 (`fuzz.c`) |
| Security policy | none published | public issues only; no private reports, no CVEs |

QuickJS has one principal author and a high rate of change; quickjs-ng
spreads a larger volume of work over many contributors and reviews every
change in a pull request. The two projects are not isolated: QuickJS's
pinned head commit was contributed by a quickjs-ng maintainer.

## What this means for Nordstjernen

- **The fork is on the faster and smaller base**, and the only one where
  `Intl` and `Temporal` come from upstream.
- **What quickjs-ng has that upstream QuickJS lacks is small**, and the fork
  already carries it: the V8 stack trace API, legacy RegExp statics,
  `Function.prototype.caller`, and the quickjs-ng-style C API through the
  adapter.
- **The costs of the choice are real.** There are no tagged releases to pin,
  Windows is less tested upstream (both defects above were found here), and
  upstream fixes arrive as one author's commits to merge by hand.
- **quickjs-ng's parser is faster.** That is the one measured advantage worth
  a closer look.

## Limits of this report

- One machine, one operating system, one compiler, `-O2` without LTO.
- Micro-benchmarks only; no Octane, Speedometer or page-load measurement was
  rerun for these versions.
- The machine was not idle. The mean ratio is 1.59 on minimum times and
  1.62 on medians.
- test262 was run without each project's own harness patch and against
  `main`, not each project's pinned commit.
- `Atomics` was excluded from test262 for both engines.
- The start-up timing is from two runs.
