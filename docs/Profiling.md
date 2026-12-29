# Profiling

This page is for performance investigations run by a coding agent on a
developer's own, single-user machine, and for adding the trace spans those
investigations read. It holds what applies on every platform; how to
record and read a profile with one operating system's tools is on that
platform's page:

| Platform | Page | Tools |
| --- | --- | --- |
| Linux | [Profiling-Linux.md](Profiling-Linux.md) | perf, USDT probes |
| Windows | [Profiling-Windows.md](Profiling-Windows.md) | logman, TraceLogging events; WPR for samples |

## What a profile holds

A profile holds two kinds of data, which answer different questions:

- **Trace spans locate and measure.** A span marks where a piece of engine
  work starts and ends, and carries a few named integers, such as the
  number of styles a cascade produced. Spans say which phase is slow, how
  often it runs, how much work it did, and which single instances stand
  out; they also show time spent waiting, which samples do not. They are
  compiled into the browser through `src/ns_trace.h`, cost next to nothing
  until a tracer listens, and a recording of them is small and quick to
  read. They see only the code that has spans.
- **CPU samples explain.** Samples with call stacks say where inside a
  phase the time goes and who called it, in any code, spans or not. A
  recording of them is large, may need administrator rights, and needs
  symbols to read.

Where the platform's tools can probe a function by name, its arguments and
locals can be recorded too, strings included, without changing the code.
That fills in what a span does not carry, at a cost per call that keeps it
to functions that run rarely; the platform page says how.

So an investigation goes in two steps, which [Analysis](#analysis)
describes:

1. **Spans alone**, to find the slow phase and measure it.
2. **Spans with samples**, recorded together on one clock, once the
   question is why that phase is slow, or when the spans do not account
   for the time.

On a platform without a backend the spans compile to nothing, and the
investigation starts at the second step.

## Who does what

A person prepares the machine once, with administrator rights: installs the
tools and lets the agent record without them. After that the agent
builds, records, reads the recordings and finds the cause without needing
anyone; the agent never holds administrator rights. Every agent step runs
from a shell, needs no display, and produces text. Where a platform keeps
part of the recording behind administrator rights, as Windows does with
CPU samples, its page says what the person runs for it.

If a recording fails for lack of permission, the person's step is missing
or was undone: the agent asks the person to run it rather than working
around it.

## Build

Profile an optimised tree with symbols and frame pointers, so that samples
resolve to functions and complete call stacks:

```sh
meson setup builddir-prof --buildtype=debugoptimized -Dlto=false
meson compile -C builddir-prof
```

If `builddir-prof` already exists, skip the setup line; `meson configure
builddir-prof` shows its options. A platform page names anything else its
tools need from the build.

## Workload

- Run the browser `--headless`: it needs no display, and exits on its own
  when the page has loaded, which ends the recording.
- A headless run lays the page out but never paints it, so the painting
  spans (`paint`, `tiles`) appear only when the browser runs in a window.
  The platform page shows how to end such a recording.
- Point the browser's profile at scratch directories, so the user's own
  profile is untouched, and write recordings there too, not into the
  repository.
- A headless run prints the page text to standard output; redirect it to
  a file, which also shows whether a run got the real page.
- A fresh profile has empty caches, and its first run spends much of its
  time filling them: make one warm-up run and discard it.
- Real sites vary from load to load, with consent or challenge pages and
  different content: record several runs and compare them before trusting
  a number.
- Most page work happens in the `nordstjernen-renderer` process, one per
  page; the profiler has to follow the browser into it.

## Analysis

### Spans

Turn the recording into one line per span edge, as the platform page
shows, and pair each end with the most recent unpaired start of the same
span on the same thread, so that a span which runs inside itself pairs
correctly; the difference of their times is the span's duration. Then
look at, per span:

- the total and the count, to find the phase that costs the most;
- the slowest instances, and what their fields say about the work they
  did, which tells a slow phase from one that was given a lot to do;
- the time between spans, and the time from the first span to the last
  against the sum of the spans. Do not use the run's wall-clock time under
  the profiler: the profiler's own start and shutdown lengthen it.

Spans nest: a span can contain others, as a relayout contains its cascade
and its layout. Add up spans of one level only, or the sum counts the inner
ones twice.

Points (`NS_TRACE_<CATEGORY>_MARK`) are single events with no start or end.
Their fields record a state or a count at one moment, such as how much work
a phase reused, and they often explain why a span took as long as it did:
read them next to the spans around them. `incremental_style`, for one, says
how many elements a cascade reused and recomputed; `reused=0` after the
first cascade means that a change to the page restyled all of it.

When the spans account for the time, the slow phase is found; measure a
fix with spans alone too. When the time lies outside every span, or the
question is why a phase is slow, the spans have done their part: record
samples. Script is the usual case: `eval` and `module` cover the evaluation
of a script, not the timers, events, messages and promises it sets up,
which have no span of their own.

### Spans with samples

Start from the renderer's samples, by self time and then by inclusive
time, which shows the engine phase a hot leaf function belongs to. Then
turn the spans and samples into text and join them on their common clock:

1. Pair the spans as above.
2. The samples on a span's thread between its two times are what the span
   spent its time on. Count innermost frames for self time and all frames
   for inclusive time, per span or for the slowest spans. A short script
   written for the investigation does this; none is kept in the repository.
3. A span much longer than the samples inside it spent the difference
   waiting, off the CPU.

Time in a GPU driver shows as kernel frames of the driver module under
call stacks the profiler cannot walk, since driver libraries usually carry
no frame pointers; it counts towards the renderer, but cannot be attributed
to engine code.

Other libraries built without frame pointers break stacks more quietly:
a sample in one of their functions loses its immediate caller. A function
the compiler inlined is never a frame of its own either. When the missing
caller matters, the platform page says how to recover it.

Hot code with no span around it is where a new span pays off: add one, as
below, so the next investigation finds that phase in the first step.

## The spans

The spans are declared with `NS_TRACE_SPAN_` in `src/ns_trace.h`. The fields of a
span are the `"name", value` pairs of its `NS_TRACE_<CATEGORY>_END` call,
which `grep -rn 'NS_TRACE_[A-Z]*_\(END\|MARK\)' src` finds. A platform page
says how to list the spans a build carries.

## Adding a span

Declare it with the others in `src/ns_trace.h`, then wrap the
work:

```c
NS_TRACE_SPAN_(render, restyle);
```

```c
NS_TRACE_RENDER_BEGIN(restyle);
...
GHashTable *styles = ns_render_restyle(&rc);
engine_pass_end(sheets, sheet_docs);
NS_TRACE_RENDER_END(restyle, "viewport_px", viewport_width, "styles",
                    styles ? g_hash_table_size(styles) : 0u);
```

That is `ns_engine_restyle` in `src/engine.c`. The spans and points the
engine carries are the `NS_TRACE_SPAN_` and `NS_TRACE_POINT_` declarations
in `src/ns_trace.h`.

The rules are the same whichever backend a build uses:

- `BEGIN(span)` declares a handle that `END` uses, so both sit in the same
  scope.
- `END` takes one to three fields as `"name", value` pairs. Names are string
  literals; values are integers, passed as 64-bit.
- An untraced span costs about one test of a flag that is set while a
  tracer listens. Arguments are evaluated only behind that test, so they
  may cost something (a hash-table size, a count). Work done outside the
  macro is not guarded: compute a value in the argument expression, or in a
  helper function called there, never into a local variable before the
  macro.
- Spans mark engine phases or operations, not iterations of a hot loop
  over elements, where even the untraced test adds up.
- `NS_TRACE_<CATEGORY>_MARK(probe, "name", value, ...)` records a single
  point, declared with `NS_TRACE_POINT_`.
- The categories are the `NS_TRACE_<CATEGORY>_*` macros at the end of
  `src/ns_trace.h`.
- Fields are integers: counts, sizes, flags.

Spans added to investigate a performance problem stay in the code: commit
them with the change and send them upstream with it, so the next
investigation starts with them in place. Do not add temporary timing code
(clock reads and prints) instead of spans, or remove spans before
committing.

## Backends

A backend is one header, `src/ns_trace_<backend>.h`, that defines the
macros `src/ns_trace.h` uses; `src/ns_trace.h` picks the one for the
platform, and the call sites are left alone. Without a backend the spans
compile to nothing.

| | Linux | Windows |
| --- | --- | --- |
| Header | `src/ns_trace_usdt.h` | `src/ns_trace_tracelogging.h` |
| Events | a USDT probe per span edge and mark | TraceLogging events from the `Nordstjernen` provider |
| Category | the probe provider, `ns_<category>` | an ETW keyword |
| Span edges | `<span>__start`, `<span>__done` | start and stop opcodes |
| Fields | probe arguments, names in `ns_trace_args` | named 64-bit integers in the event |
| Listening check | the probe's semaphore | the keyword mask the enable callback keeps |
| Capture | `perf record` | `logman` for spans, WPR for samples |

A backend should collect from every process of the system, sandboxed
renderers included, so nothing is passed to child processes, and pair a
span's edges by thread, so the call sites need no handle beyond the one
`BEGIN` declares.

## Writing a platform page

A platform page, `Profiling-<Platform>.md`, is operational: commands to
copy, in the order they run, tested on a real machine. It covers the two
recordings an investigation needs and what is particular to this browser,
and links to the tools' own documentation for everything else rather than
repeating it. Give it these sections, as
[Profiling-Linux.md](Profiling-Linux.md) does:

1. **Who does what**: which steps need administrator rights, once or per
   recording, and which the agent runs as the user; how the agent checks
   that the setup is in place.
2. **Once per machine**: packages, and the one-time step that lets the
   agent record without administrator rights, with its security trade-off
   and how to undo it.
3. **Build**: what the platform adds to the build above, and how to list
   the spans a build carries.
4. **Record**: the commands that record a headless run following the
   browser into the renderers, in two subsections, *Spans* and *Spans with
   samples*, and the platform's scratch-profile directories.
5. **Analyse**: the same two subsections: the commands that turn the
   recording into text, what a span line and a sample look like, and how
   to filter to the renderer.
6. **Going further**: a short table of the variants an investigation may
   need, each with its command and a link to the tool's documentation:
   recording a run in a window, for painting; recovering the callers that
   stacks lose; and probing a function, where the tools can.
