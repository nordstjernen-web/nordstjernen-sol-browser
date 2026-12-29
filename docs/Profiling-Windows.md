# Profiling on Windows

How to record and read a profile on Windows with `logman`, `tracerpt` and
WPR, the Windows Performance Recorder, which ship with standard Windows
installations. Read [Profiling.md](Profiling.md) first: it covers what a
profile holds, the workload, the analysis method, the spans and how to add
one. The trace spans are TraceLogging events on ETW here.

This page covers the recordings an investigation needs and the parts
that are particular to this browser. Microsoft documents the tools
themselves:
[logman](https://learn.microsoft.com/en-us/windows-server/administration/windows-commands/logman),
[tracerpt](https://learn.microsoft.com/en-us/windows-server/administration/windows-commands/tracerpt),
[WPR](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/windows-performance-recorder)
and
[WPA](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/windows-performance-analyzer).

The agent records and reads spans on its own. CPU samples need
administrator rights on Windows and are not part of the agent's workflow
yet; see [Spans with samples](#spans-with-samples).

## Who does what

| Step | Who | Administrator |
| --- | --- | --- |
| Let the user start ETW sessions | person | yes, once per machine |
| Build, record spans, analyse | agent | no |
| Record CPU samples | person | yes, per recording |

The agent runs every command below from an ordinary, non-elevated shell;
the browser refuses to run as administrator. On a machine with UAC turned
off every shell of an administrator account is elevated, so the agent
needs a standard account there.

Agents: check the setup before recording:

```powershell
whoami /groups /fo csv /nh | Select-String 'S-1-5-32-559'
```

No output means the user is not in Performance Log Users, or has not
signed in again since being added, and `logman` fails with `Access is
denied`: ask the person to run the one-time step rather than working
around it.

## Once per machine (person, as administrator)

Starting an ETW session needs administrator rights or membership of the
built-in Performance Log Users group. In a PowerShell window opened with
"Run as administrator", with `USER` replaced by the user who runs the
agent:

```powershell
Add-LocalGroupMember -SID S-1-5-32-559 -Member USER
```

`S-1-5-32-559` is the Performance Log Users group, named by its SID so
the command works in every Windows display language. The user then signs
out and in again, because a sign-in fixes a token's groups.

Members can record any user-mode ETW provider, from every process on the
machine; they cannot use the kernel logger, so no CPU samples. That is the
intended trade-off on a single-user developer machine; do not do it on a
shared one. To undo it, as administrator:

```powershell
Remove-LocalGroupMember -SID S-1-5-32-559 -Member USER
```

## Build (agent)

Build `builddir-prof` as [Profiling.md](Profiling.md#build) describes, in
the MSYS2 UCRT64 shell ([Windows.md](Windows.md)). Its configure summary
must say `TraceLogging trace events (ETW): YES`.

A span is one event named after it with the start opcode (1) and one with
the stop opcode (2), from the provider `Nordstjernen`, whose GUID is
`{2d34f214-5abc-5f63-5ef5-ced0b604c194}`; a point is one event with
opcode 0. The ETW keyword is the category, with the values of the
`NS_TRACE_KEYWORD_<category>` definitions in `src/ns_trace_tracelogging.h`.
The events describe their own fields, so the spans and points a build
carries are the `NS_TRACE_SPAN_` and `NS_TRACE_POINT_` declarations in
`src/ns_trace.h`.

## Record (agent)

In PowerShell, from the checkout, with `$S` a scratch directory outside
the repository, the scratch profile in it, and a warm-up run:

```powershell
$S = "$env:TEMP\ns-profile"
New-Item -ItemType Directory -Force $S | Out-Null
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
$env:XDG_CONFIG_HOME = "$S\config"; $env:XDG_DATA_HOME = "$S\data"; $env:XDG_CACHE_HOME = "$S\cache"
$B = "builddir-prof\src\gtk\nordstjernen.exe"
Start-Process $B -ArgumentList '--headless', 'https://example.com' -Wait -NoNewWindow -RedirectStandardOutput "$S\warm.txt"
```

`nordstjernen.exe` is a GUI program, so PowerShell does not wait for it or
keep its output unless it is started with `Start-Process -Wait`.

### Spans

```powershell
logman start nordstjernen -p '{2d34f214-5abc-5f63-5ef5-ced0b604c194}' 0xffffffffffffffff 5 -o "$S\spans.etl" -ets
Start-Process $B -ArgumentList '--headless', 'https://example.com' -Wait -NoNewWindow -RedirectStandardOutput "$S\page.txt" -RedirectStandardError "$S\page.err"
logman stop nordstjernen -ets
```

- The `logman start` line enables every category (all keywords) at the
  verbose level (5); a mask of some keyword values limits it to those
  categories.
- ETW collects from every process, so the recording includes the
  sandboxed renderers with nothing passed to them.
- Give each further run its own file (`"$S\spans2.etl"`, ...).

### Spans with samples

CPU samples come from the kernel logger, which needs administrator
rights; Performance Log Users does not cover it. The agent asks the
person to run the two `wpr` commands in a PowerShell window opened with
"Run as administrator", from the checkout, and runs the browser between
them from its own shell as above:

```powershell
wpr -start CPU -start scripts\nordstjernen.wprp -filemode
wpr -stop "$env:TEMP\ns-profile\trace.etl"
```

`CPU` is one of WPR's built-in profiles, and `scripts/nordstjernen.wprp`
adds the spans, so both share one clock. Put the user's own `ns-profile`
path in the `stop` line when the person signs in as another account to
elevate. A page load makes a few hundred
megabytes.

## Analyse (agent)

### Spans

Turn the recording into one line per span edge or point. `tracerpt`
decodes the events into XML, which, unlike its CSV output, keeps their
fields apart. The second step reads the XML as a stream, so a recording
with samples, which runs to gigabytes of XML, works the same way:

```powershell
tracerpt "$S\spans.etl" -o "$S\spans.xml" -of XML -y
$reader = [Xml.XmlReader]::Create("$S\spans.xml")
$(while ($reader.ReadToFollowing("Event")) {
    $e = ([xml]$reader.ReadOuterXml()).Event
    if ($e.System.Provider.Name -ne 'Nordstjernen') { continue }
    $edge = @{ '0' = 'point'; '1' = 'start'; '2' = 'stop' }[$e.System.Opcode]
    $fields = (@($e.EventData.Data) | Where-Object { $_ } | ForEach-Object { "$($_.Name)=$($_.'#text')" }) -join ' '
    "$($e.System.TimeCreated.SystemTime) $($e.System.Execution.ProcessID)/$($e.System.Execution.ThreadID) $($e.RenderingInfo.Task) $edge $fields"
}) | Set-Content "$S\spans.txt"
$reader.Dispose()
Remove-Item "$S\spans.xml"
```

A line looks like `2026-12-17T14:53:59.920616800+00:00 2776/2448 restyle
stop viewport_px=1000 styles=7`: the time, the process and thread ID, the
span or point, the edge (`start`, `stop`, or `point`) and the fields.
Pair the span lines and read the points as
[Profiling.md](Profiling.md#spans) describes.

### Spans with samples

The spans of `trace.etl` come out with the same commands, with
`trace.etl` in place of `spans.etl`. Resolving the samples' call stacks to
functions needs PDB symbol files, which the MSYS2 build does not
write, so there is no text export of the samples for the agent yet: the
person reads them in WPA, the Windows Performance Analyzer from the
Windows Performance Toolkit.

## Going further

| Need | How |
| --- | --- |
| Spans of painting, which a headless run never does | Start the browser without `--headless` and close its window when done, before `logman stop` |
| A value no span carries | ETW cannot attach to an arbitrary function of a running program, so there is no counterpart to perf's function probes: add a span |
