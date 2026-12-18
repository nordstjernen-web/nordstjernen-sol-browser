# Profiling on Linux

How to record and read a profile on Linux with **perf**, the profiler that
ships with the kernel and is packaged by the major distributions. Read
[Profiling.md](Profiling.md) first: it covers what a profile holds, the
workload, the analysis method, the spans and how to add one. The trace
spans are USDT probes here, and one `perf record` captures them alone or
together with the CPU samples on one clock.

## Who does what

| Step | Who | Root |
| --- | --- | --- |
| Install the tools and give perf its capabilities | person | yes, once per machine and after perf upgrades |
| Build, record, analyse | agent | no |

Agents: if a perf command fails with a permission or `perf_event_paranoid`
error, the one-time setup is missing or was undone by a perf upgrade: ask
the person to run it rather than working around it.
`/usr/sbin/getcap /usr/bin/perf` shows whether it is in place (`getcap` is
usually not on a user's `PATH`).

## Once per machine (person, as root)

Install perf, and `setcap` for the next step:

| Distribution | Packages |
| --- | --- |
| Debian | `linux-perf libcap2-bin` |
| Ubuntu | `linux-tools-generic libcap2-bin` |
| Fedora | `perf libcap` |
| Arch | `perf libcap` |

Then let perf record trace spans and samples without root, by giving the
perf binary the capabilities the kernel's perf-security documentation lists
for unprivileged profiling, write access to the kernel's tracing directory,
where perf registers the span probes, and `CAP_SYS_ADMIN`, which Debian and
Ubuntu kernels require for any profiling (they ship
`kernel.perf_event_paranoid` at 3 or 4, levels upstream kernels lack, and
check only that capability there):

```sh
setcap cap_perfmon,cap_sys_admin,cap_sys_ptrace,cap_syslog,cap_dac_override+ep /usr/bin/perf
```

On Ubuntu `/usr/bin/perf` is a script; give the capabilities to the binary
it runs instead, `/usr/lib/linux-tools/$(uname -r)/perf`. A perf package
upgrade drops the capabilities, so run the command again after one.

This makes perf as powerful as root for anyone who can run it: it can
observe every process and write any file. That is the intended trade-off on
a single-user developer machine; do not do it on a shared one. To undo it,
as root:

```sh
setcap -r /usr/bin/perf
```

## Build (agent)

Build `builddir-prof` as [Profiling.md](Profiling.md#build) describes. Its
configure summary must say `USDT trace probes (sys/sdt.h): YES`. NO means
the optional build dependency `sys/sdt.h` is missing (see
[Dependencies.md](Dependencies.md)), which the person installs; a tree
configured before it was installed keeps saying NO until
`meson setup --reconfigure --clearcache builddir-prof`.

List the spans of the build and the names of their fields:

```sh
readelf -n builddir-prof/src/nordstjernen-renderer | grep -A1 'Provider: ns_'
readelf -p ns_trace_args builddir-prof/src/nordstjernen-renderer
```

A span becomes the probes `ns_<category>:<span>__start` and `__done`, each
behind a semaphore the kernel raises while a tracer is attached. The field
names go into the binary's `ns_trace_args` section, so the second command
lists the fields each `__done` probe carries, in the order perf prints them
as `arg1`, `arg2`, ...

## Record (agent)

`$SCRATCH` is a scratch directory outside the repository, and the
analysis commands read the recordings from it. For the scratch profile,
point `XDG_CONFIG_HOME`, `XDG_DATA_HOME` and `XDG_CACHE_HOME` at scratch
directories. The first run on them rebuilds GStreamer's plugin registry,
which is why the warm-up run matters.

Register the span probes of the current build before recording, and
remove them again afterwards:

```sh
R=builddir-prof/src/nordstjernen-renderer
perf probe -q -d 'sdt_ns_*'
perf buildid-cache --add $R
perf probe -x $R -a 'sdt_ns_render:*'
```

- Rebuilding changes the binary, so register the probes again after every
  build. The second line clears probes a previous build left behind, and
  fails harmlessly when there are none.
- `-x $R` limits registration to this build. Without it perf matches every
  binary in its build-ID cache that carries the provider, such as an
  older build or `builddir`, and fails with `File exists` when two of them
  name the same event.
- perf names the events `sdt_ns_<category>:<span>_start` and
  `..._done`, with one underscore where the binary has two.
- These commands take the `render` spans of `nordstjernen-renderer`. The
  `readelf -n` listing above shows the providers a binary carries;
  register and record `sdt_ns_<category>:*` from each binary that
  carries the spans an investigation needs.

When the investigation is over, `perf probe -d 'sdt_ns_*'` removes them.

### Spans

```sh
perf record -e 'sdt_ns_render:*' -o "$SCRATCH/spans.data" -- ./builddir-prof/src/gtk/nordstjernen --headless https://example.com > "$SCRATCH/page.txt"
```

perf follows the browser into every process it starts, the sandboxed
renderers included, and the browser runs as the agent's user. perf
shortens the renderer's process name to `nordstjernen-re`. Give each
further run its own file (`-o "$SCRATCH/spans2.data"`, ...).

### Spans with samples

```sh
perf record -g -e 'sdt_ns_render:*' -e 'cpu-clock/freq=999/' -o "$SCRATCH/perf.data" -- ./builddir-prof/src/gtk/nordstjernen --headless https://example.com > "$SCRATCH/page.txt"
```

- `-g` records a call stack with every sample.
- The sampling rate goes on `cpu-clock` alone. A global `-F` applies to the
  trace events too, and perf then keeps only a sample of the spans instead
  of every one.
- Samples use `cpu-clock`, a timer, rather than the `cycles` counter,
  because hybrid CPUs split `cycles` into one event per core type and
  virtual machines often lack it.

## Analyse (agent)

### Spans

Turn the recording into one line per span edge:

```sh
perf script -i "$SCRATCH/spans.data" --ns -F comm,pid,tid,time,event,trace > "$SCRATCH/spans.txt"
```

perf warns on stderr that `trace` does not apply to hardware and software
events; that is expected. A line looks like `nordstjernen-re
792846/792846 166699.879874285: sdt_ns_render:restyle_done: (55f0b89903a8)
arg1=1000 arg2=7`: the process name, the process and thread ID, the time in
seconds, the span edge, the probe address, and the fields in the order
`readelf -p ns_trace_args` lists them. Pair them as
[Profiling.md](Profiling.md#spans) describes.

### Spans with samples

Where the renderer's time went, by self time:

```sh
perf report -i "$SCRATCH/perf.data" --stdio --no-children -g none --percentage relative --comms nordstjernen-re
```

- `-g none` leaves out the call graphs, which otherwise follow every entry.
- `--percentage relative` makes the percentages shares of the renderer's
  time rather than of all processes.
- `--children` instead of `--no-children` ranks by inclusive time.
- `--sort comm` instead of `--comms` splits the time between processes.
- The report has one section per event; the CPU samples are the section
  headed `of event 'cpu-clock/freq=999/'`, after the span events.

To join the spans and the samples, turn the recording into text:

```sh
perf script -i "$SCRATCH/perf.data" --ns -F comm,pid,tid,time,event,trace,ip,sym > "$SCRATCH/perf.txt"
```

The span lines are as above. Each `cpu-clock/freq=999/` line is a CPU
sample, one per millisecond, followed by its call stack, innermost frame
first. Join them as [Profiling.md](Profiling.md#spans-with-samples)
describes; `perf script --time START,END` limits the output to one span's
window.

## Function probes (agent)

perf can also probe any function of the build by name, with no code
change, and record its arguments and locals, strings included, from the
debug information `builddir-prof` carries. An entry probe and a return
probe together make a span:

```sh
perf probe -x $R -V ns_js_eval_module
perf probe -x $R -a 'ns_js_eval_module origin:string len'
perf probe -x $R -a 'ns_js_eval_module%return $retval'
```

The first command lists the variables available at the entry. The events
are `probe_nordstjernen:ns_js_eval_module` and
`probe_nordstjernen:ns_js_eval_module__return`; record them with
`-e 'probe_nordstjernen*:*'` next to the span events, and remove them with
`perf probe -d 'probe_nordstjernen*:*'`. Text is printed as
`origin_string="..."`, numbers in hexadecimal.

They are the way to get data a span does not carry, above all strings
such as a script's URL, which spans do not hold. They are not a
replacement for spans or samples:

- Every hit traps into the kernel, which costs on the order of a
  microsecond. On a function called thousands of times a second that
  slows the run and distorts what it measures; on one called millions of
  times, such as the interpreter's call path, it makes the run useless.
  Probe functions that run a few hundred or thousand times per load.
- A function the compiler inlined everywhere, or a variable it optimised
  away, cannot be probed; `-V` shows what is left. Names and signatures
  change between builds, so a probe that worked last week may need
  rewriting.
- They see only what a function receives or computes. A span can record a
  value the code computes for it, such as a hash-table size, and its name
  stays stable across refactoring.

When a function probe proves useful in more than one investigation, turn
it into a span.
