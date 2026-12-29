# Profiling on Linux

How to record and read a profile on Linux with **perf**, the profiler that
ships with the kernel and is packaged by the major distributions. Read
[Profiling.md](Profiling.md) first: it covers what a profile holds, the
workload, the analysis method, the spans and how to add one. The trace
spans are USDT probes here, and one `perf record` captures them alone or
together with the CPU samples on one clock.

This page covers the two recordings an investigation needs, spans alone
and spans with samples, and the parts that are particular to this
browser. perf's own manual pages document every option and variant:
[perf-record](https://man7.org/linux/man-pages/man1/perf-record.1.html),
[perf-script](https://man7.org/linux/man-pages/man1/perf-script.1.html),
[perf-report](https://man7.org/linux/man-pages/man1/perf-report.1.html)
and [perf-probe](https://man7.org/linux/man-pages/man1/perf-probe.1.html).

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
perf binary the capabilities the kernel's
[perf-security documentation](https://docs.kernel.org/admin-guide/perf-security.html)
lists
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

A span becomes the probes `ns_<category>:<span>__start` and `__done`, and a
point the probe `ns_<category>:<point>`. The second command lists the
field names of each `__done` probe and each point, in the order perf
prints them as `arg1`, `arg2`, ...; a span used in more than one place is
listed once per place.

## Record (agent)

`$SCRATCH` is a scratch directory outside the repository, and the
analysis commands read the recordings from it. For the scratch profile,
point `XDG_CONFIG_HOME`, `XDG_DATA_HOME` and `XDG_CACHE_HOME` at scratch
directories. The first run on them rebuilds GStreamer's plugin registry,
which is why the warm-up run matters.

Register the span probes of the current build before recording:

```sh
R=builddir-prof/src/nordstjernen-renderer
perf probe -q -d 'sdt_ns_*'
perf buildid-cache --add $R
perf probe -q -x $R -a 'sdt_ns_*:*'
```

- Rebuilding changes the binary, so register the probes again after every
  build; the first line clears the ones a previous build left behind.
- `-x $R` limits registration to this build. Without it perf matches every
  binary in its build-ID cache that carries the probes, such as an older
  build or `builddir`, and fails with `File exists`.
- perf names the events `sdt_ns_<category>:<span>_start` and `..._done`,
  and `sdt_ns_<category>:<point>`, with one underscore where the binary
  has two.

When the investigation is over, `perf probe -d 'sdt_ns_*'` removes them.

### Spans

```sh
perf record -e 'sdt_ns_*:*' -o "$SCRATCH/spans.data" -- ./builddir-prof/src/gtk/nordstjernen --headless https://example.com > "$SCRATCH/page.txt"
```

perf follows the browser into every process it starts, the sandboxed
renderers included, and shortens the renderer's process name to
`nordstjernen-re`. Give each further run its own file.

### Spans with samples

```sh
perf record -g -e 'sdt_ns_*:*' -e 'cpu-clock/freq=999/' -o "$SCRATCH/perf.data" -- ./builddir-prof/src/gtk/nordstjernen --headless https://example.com > "$SCRATCH/page.txt"
```

- `-g` records a call stack with every sample and every span event.
- The sampling rate goes on `cpu-clock` alone: a global `-F` would apply
  to the span events too, and perf would keep only some of them.
- `cpu-clock` is a timer, which works on hybrid CPUs and in virtual
  machines, where the `cycles` counter is split or missing.

## Analyse (agent)

### Spans

```sh
perf script -i "$SCRATCH/spans.data" --ns -F comm,pid,tid,time,event,trace > "$SCRATCH/spans.txt"
```

A line looks like `nordstjernen-re 792846/792846 166699.879874285:
sdt_ns_render:restyle_done: (55f0b89903a8) arg1=1000 arg2=7`: the process
name, the process and thread ID, the time in seconds, the span edge or
point, the probe address, and the fields. Pair the span lines and read
the points as [Profiling.md](Profiling.md#spans) describes, in a short
Python script; `awk` reads the times wrongly under a locale with a
decimal comma.

### Spans with samples

Where the renderer's time went, by self time; `--children` in place of
`--no-children` ranks by inclusive time:

```sh
perf report -i "$SCRATCH/perf.data" --stdio --no-children -g none --percentage relative --comms nordstjernen-re
```

The CPU samples are the report's section headed
`of event 'cpu-clock/freq=999/'`. To join them with the spans:

```sh
perf script -i "$SCRATCH/perf.data" --ns -F comm,pid,tid,time,event,trace,ip,sym > "$SCRATCH/perf.txt"
```

Each line, span or sample, is followed by its call stack, innermost frame
first; the samples are the `cpu-clock/freq=999/` lines, one per
millisecond. Join them as
[Profiling.md](Profiling.md#spans-with-samples) describes.

## Going further

| Need | How | Reference |
| --- | --- | --- |
| Spans of painting, which a headless run never does | Run in a window and end the recording after a fixed time: `timeout -s INT 20 perf record -e 'sdt_ns_*:*' -o "$SCRATCH/window.data" -- ./builddir-prof/src/gtk/nordstjernen https://example.com` | |
| Callers missing from the stacks, in libraries without frame pointers or in inlined code | `--call-graph dwarf` in place of `-g`, for one run: the recording is many times larger | [perf-record](https://man7.org/linux/man-pages/man1/perf-record.1.html) |
| A value no span carries, such as the URL of a script | A probe on a function or a line, with its arguments or variables: `perf probe -x $R -a 'ns_js_eval_module origin:string len'` | [perf-probe](https://man7.org/linux/man-pages/man1/perf-probe.1.html) |
| How often some code runs, exactly | Count a probe's hits with `perf stat -e 'probe_nordstjernen:<event>' -- <the browser command>`; each hit still traps, so the run slows, but nothing is written per hit | [perf-stat](https://man7.org/linux/man-pages/man1/perf-stat.1.html) |
| One span's samples | `perf script --time START,END` | [perf-script](https://man7.org/linux/man-pages/man1/perf-script.1.html) |

Function and line probes on the renderer land in the group
`probe_nordstjernen`; `perf probe -d 'probe_nordstjernen:*'` removes them.
Each hit traps into the kernel, so record them only on code that runs a
few thousand times per load at most. When one proves useful in more than
one investigation, turn it into a span.
