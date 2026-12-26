# Crash diagnostics: what a log contains and how to read it

Code: `runtime/diag.c` / `diag.h` (formatting only, no kernel or platform calls), fed by `runtime/kernel.c` (svcBreak),
`runtime/dispatch.c` (`rt_fatal_trace`, the guest view `rt_diag_env`), `runtime/services/am.c`, `runtime/ipc.c`.
Tests: `python3 tools/test_diag.py` (any C compiler; `CC=` to choose).

## What a guest `svcBreak` now logs

```
[kernel] abort on result 0x0 (2000-0)            <- unchanged (scripts read it)
[break] svcBreak reason 0x0 = Panic, info 0x... size 0x4, at main+0x1234 (func+0x10)
[break] the info block reads as result 0xcc74 (2116-0102, module 116 desc 102)
[break] the game last called IApplicationFunctions::SetTerminateResult(0x...)   <- only if it did
[break] script assertion (a Lua function called Abort; arg 1 was true): message "...", message hash ..., message at 0x...
                                                  <- Pokémon Scarlet / Violet, when a game script's own assertion ended the game;
[break] the failed check is not identified: ...   <- otherwise (this line is then NOT printed: never both)
[break] thread id 7 handle 0xd001 entry main+0x4d0 (name not tracked), last IPC IApplicationFunctions cmd 22
  guest pc  main+0x1234 ...
  guest lr  main+0x...
  guest #0  main+0x...      <- frame-pointer chain, up to 24 frames
FATAL: svcBreak(reason=0, info=..., size=4) at 700... [script assertion: message] <- the suffix only for a script assertion; otherwise unchanged (runtime/crash_explain.c matches "svcBreak")
host backtrace (guest functions are f_<addr>): ...
[crash] <thread line>
guest: sp=.. lr=..   then x0..x30
  <guest frames again>
```

Other fatal stops (`no function at`, `brk`, `undefined instruction`, signals) get the thread line, registers and,
except after a fault, the guest call chain. After a fault the walk is skipped on purpose: it reads guest stack memory and
a bad frame pointer would fault again inside the handler.

## Reading it

- **Guest addresses** are shown as `module+offset` (`main`, `sdk`, `subsdkN`: the module the pc is inside; offset
  from its load base, so `base + offset` is the generator's `f_<addr>`) plus `(symbol+off)` when a function symbol
  *whose size covers the address* exists. Symbols come from each module's **dynamic symbol table only**
  (`DT_HASH`, `runtime/loader.c`): a function the NSO does not export has none, whatever the binary's other
  symbol data. Whether a given Scarlet/Violet module's table covers a given address has not been checked against the real
  binaries: with no symbol the line is just `module+offset`, which is always available inside a loaded module (outside
  every module, e.g. an HLE stub address, it says so). The nearest earlier symbol is deliberately never used.
- **Result codes** print as `0xHEX (2XXX-YYYY, module M desc D)`. A name is added only for a result with a source in
  `k_results` (`runtime/diag.c`): `0xE401` InvalidHandle and `0xEA01` TimedOut and the module names Svc (1) and Fs (2),
  all from switchbrew.org/wiki/Error_codes (oldid=14808; the first read returned about 55% of the page verbatim, which held these rows, and a second read returned the whole page verbatim and confirmed them). **0 shown as "success" is not from
  that page** (it has no row saying so): it is the runtime's own convention, `R_OK` is 0 (`runtime/kernel.c`). Every other result stays
  numeric. Add a name only with a source next to it.
- **Break reasons** (`x0 & 0xFF`): Panic, Assert, User, PreLoadDll, PostLoadDll, PreUnloadDll, PostUnloadDll,
  CppException. Bit 31 is a notification (logged, not fatal, as before).
- **What the runtime cannot tell you**: which assertion fired. nn::diag's message text is not passed to `svcBreak`.
  Any break with a 4-byte info block is read as a Result (as the runtime always did): `0` reads "0 is Success; the
  info block may not contain a Result for this break" - it is not known what that block holds. Other sizes are not
  decoded. The guest pc and call chain are the way to the check.
- **Guest call chain**: the frame-pointer chain from x29. Only as good as the guest's frame records: code built
  without frame pointers (or using x29 as a general register) gives a short or wrong chain; the walk stops at an
  unreadable, misaligned or non-climbing frame and says why. x29 and x30 are not promoted into C locals
  (`tools/regpromote.py` promotes x19..x28 only), so at an svc or any runtime call from guest code they are the
  values the guest had. In a *host fault* in the middle of recompiled code they are "as last stored", and the walk
  is not run at all (see below).
- **Which Cpu**: a `svcBreak` report uses the Cpu of the svc itself. Any other fatal stop (`FATAL`) asks the kernel for
  the Cpu the thread is running on (`kernel_diag_cpu`): guest fibers (`runtime/hle/fiber.c`) each have their own Cpu, and
  the fiber code records the one the thread resumed on, so a crash inside a fiber shows that fiber's registers and chain,
  not the thread's. If the Cpu found does not belong to the thread (`Cpu.thread` differs) nothing from it is shown
  and the log says so. Not run on a real game yet: no test here drives a fiber switch.
- **Registers**: the Cpu struct's. Inside a recompiled function **x19..x28 can be stale** (the function keeps them
  in C locals and writes them back at its exits), so the dump says so. Do not read them as the crash-time values.
- **Thread**: id, handle and entry function. The guest thread's *name* is kept in guest memory by nn::os and is not
  tracked by the runtime, so the line says so. "last IPC" is the last request that thread sent (CMIF, TIPC, or a
  control message shown as `(control)`): a clue to what it was doing, **not** a cause. It is written only by the
  thread itself; a fault in the middle of its 31-byte name copy could show a mix of the old and new name (always
  terminated), and the close-session message does not update it.

## Safety rules the diagnostics follow

- Guest memory is read only through `diag_window_read64/32` (`runtime/diag.c`): a range check that cannot wrap
  (`len <= hi - addr`, never `addr + len`), alignment, and the guest window only. An address inside the window is
  not known to be readable: the reads happen outside signal handlers (svcBreak, FATAL), where Windows commits the
  page on demand, and **every read is refused while a fault report runs** (`g_in_fault`), so a fault report never
  walks the stack it may have crashed on.
- No allocation or locking in the report: fixed stack buffers, `diag.c` takes only its own table mutex (never
  `g_klock`) and only in the service-command note, which no fatal path calls.
- The host symbol index (`rt_host_fn_name`, `f_<addr>` names) is built by a thread started in `dispatch_init`.
  `rt_fault_report`'s path (every signal / exception crash report) sets `g_in_fault` and never builds it (malloc/qsort
  are not async-signal-safe): if the thread has not finished, host frames in the game code just have no `f_<addr>`
  name. Other paths still can build it, in whatever context they run in: the opt-in debug logs (`LARECOMP_WATCH_ADDR`'s
  watch log in `rt_fault_watch`, the renderer's `LARECOMP_LOG_FAULTS` line via `rt_host_sym`) call `host_sym` with
  `g_in_fault` clear - inside a SEGV handler - and a non-fault `FATAL` (svcBreak) builds it if the thread has not.
  A pc past the last function is named only within the largest gap between functions, not the old fixed 1 MiB.
- Cost of the index: 16 bytes per recompiled function (a `{host, guest}` pair) held for the whole run, plus a sort on
  a background thread at boot. The function count of the Scarlet/Violet build has not been looked up and nothing was timed, so
  there is no figure for either here.

## Service commands that nothing implements

`[am] <interface> cmd N ...` lines come in three kinds (`DiagHleKind`):

| text | meaning |
|------|---------|
| `ignored on purpose, answered ok` | on the list in `runtime/diag.c` (`k_am`): known to be harmless to skip |
| `(unhandled, ok): no handler, answered ok` | not implemented, answered with success as before; not on the list |
| `failed: answered with an error` | the runtime answered with an error result |

Behaviour is unchanged: every command is answered exactly as before. A repeating command is logged at its 1st,
10th, 100th and 1000th call only. The table (63 commands, mutex-protected) never silences new commands: past it
they share one counter, and the line says so. Command names (`SetTerminateResult`, ...) are shown only for commands in `k_am`;
add a name there only once checked against switchbrew / libnx. `IApplicationFunctions::SetTerminateResult`'s argument
is also stored (atomically; reset when the game reboots in place) so a later svcBreak report can quote it - the last
value any thread set; the call is still answered ok. "Ignored on purpose" in the log means *on the runtime's list of
commands known to be harmless to skip*, not a recorded design decision.

## Platforms

| | Linux | Windows | macOS |
|---|---|---|---|
| guest report (`[break]`, frames, registers, thread) | same | same | same (portable code) |
| host backtrace | `backtrace` + `dladdr` | `RtlCaptureStackBackTrace` | `backtrace` + `dladdr`, **written to match Linux's logic, never compiled or run** |
| recompiled guest functions named `f_<addr>` | frames in the executable's image with no exported symbol (the game is a separate library, so by reading the code its frames show as `lasgame.so+offset` there - the flaw macOS had; not run) | frames with no symbol | frames in the image holding the game library (found with `dladdr` on one of its functions); other images never |
| non-exported host functions | `module+offset` | `PokeV-Recomp+offset` | `module+offset` |

macOS: the first version tried guest names before the system's symbols and could mislabel host frames; the second
copied Linux's rule (a frame in the executable's own image) and so never named the game's frames, since the game is
`lasgame.dylib` loaded with `dlopen`. It now asks `dladdr` which image holds one of the game's functions
(`rt_game_code_sample`) and names only frames of that image as guest functions (`diag_frame_kind`, unit-tested: an
unknown image never matches). CI's macOS job compiled the previous version (run 48001465301); this logic has not been
run on macOS, and `dladdr` there may also name local symbols, which only affects host frames. Linux has the flaw macOS
had (not changed here: outside this task).

Tests: `python3 tools/test_diag.py` (in CI on all three platforms, but CI has not run it yet). It checks the
formatter, the real guest-window read helpers against a real mapping with unreadable pages around it (a rejected
read that dereferenced would kill the test), and the note table under 8 threads. It does not run the kernel, a
real `svcBreak` or a host fault.

## A game script's own assertion (Issue #108's crash)

In Pokémon Scarlet / Violet a crash that ends in `svcBreak` is usually a game script checking a state it treats as
impossible: a Lua C function (main+0x841140 in 4.0.0) calls the game's `Abort` helper with the script's message. The
break itself carries no text, so `kernel.c` (`lua_abort_message`) looks for that call in the guest's frame chain: the
three instructions before the helper's call (`cmp w19,#0 / cset w0,ne / mov x1,sp`, unique in both 4.0.0 builds)
mark the Lua function, whose info block (hash, message pointer) lies at its frame pointer - 0x20. All reads go through
`plat_self_read` (cannot fault, takes no lock), so a stale pointer gives a note, never a second crash.

- **Found:** one `[break] script assertion ...` line with the message, replaces "the failed check is not identified"; the
  FATAL line ends in `[script assertion: <message>]` and the crash dialog says "The game stopped at one of its own
  script checks" with the message (the message never picks the dialog's category).
- **Not found** (another game version, a pattern that doesn't match, an unreadable chain): the report is exactly the
  previous one, including "not identified". A frame or message pointer that cannot be read gives a line saying so.
- **Limits:** found only in Scarlet / Violet 4.0.0 builds checked statically (two); not validated against a real crash
  yet; the message says *what* the script asserted, not *why* the game state was reached. It does not change the game's
  behaviour, and it is not a fix for any crash.
- Tests: `python3 tools/test_lua_abort_message.py` (the Linux-only parts report SKIPPED elsewhere; the `crash_explain`
  part runs everywhere) and the script-assertion cases of `tools/test_diag.py`.

## A story event that stands still (`[event]` lines)

Not a crash: the game draws on and the player can't move, because an event's script waits in a loop without a time limit
for something that never comes. `runtime/hle/sv_event_wait.c` looks at the event at the head of the scripts' queue about
twice a second and, when neither of its coroutines has moved for 20 s, writes (again at 60 s):

```
[event] common_0142 has stood still for 20 s, not in its scene (before it, or after): waiting for the next events' objects
[event]   scene - | runner 10246:18 < 34278:3 < 9796:34 < ... | beside it: -     <- line:instruction in the script library, innermost first
[event]   not loaded: the scene of common_0150                                   <- only for the waits for objects
[event]   not ready: object event_npc_sub_025_oldman at 3155 150 -2822
[event] went on after 34 s                                                       <- it was only slow, or a dialogue left open
```

- **A dialogue left open gives these lines too** ("something not known here (or the player)"), then "went on". Only the
  last `[event]` lines, with no "went on" after them, are a stuck event.
- The known waits are the `KNOWN` table (4.0.0's line numbers); any other shows as its chain only.
- It changes nothing in the game: it does not end or shorten a wait. `LARECOMP_SV_EVENT_WAIT=<s>` sets the seconds, 0 turns
  it off. The names of what is missing come from the game's own queries, called only when such a wait is reported.
- Test: `python3 tools/test_sv_event_wait.py`.

## Using it on a user report

1. Find `[break]`/`FATAL`; note the module+offset of `pc` and the frames.
2. Find the generated function (`f_<addr>`, addr = module base + offset) and its callers up the chain.
3. `last IPC` and the terminate result say what the thread did last; they do not prove a cause.
4. Anything the report calls "not identified / not readable / not tracked" is a limit of the runtime, not a finding.

## Far too bright pixels (`[bright]`)

**F9** in game looks for far too bright or invalid (NaN, infinite) pixels, over three frames (`runtime/nvn/vulkan/bright_finder.h`,
issue #191). The game stands still for a moment and the log gets the first pass with an invalid pixel, the brightest one,
and which draw (shader hashes) gave the suspect pixels each of their values. Numbers only, no pictures. If frame 1 has bright
pixels that frame 2 doesn't, waiting for the GPU cures them: look for a missing barrier. `LARECOMP_FIND_BRIGHT=0`: F9 saves the
passes as PNGs, as before. `LARECOMP_FIND_BRIGHT_AT=<frame>`: by itself at that frame. `LARECOMP_FIND_BRIGHT_TEST=nan` or a
number: draws a square of that value into the scene, to check the search.

The same F9 writes `[light]` lines about Scarlet / Violet's local lights (`runtime/nvn/vulkan/light_probe.h`): every light's data
as the game wrote it, and what the GPU read and computed for them at the suspect pixels and wherever a light goes over 1000. A
`note` line is: the interpolated values (v0..v3), depth, d², reach, attenuation, the stored normal, the normal, the colour written,
then the same sum made again twice (place, d², colour, attenuation): through 1/w as the game does, and without. Data that differs
from the lights' lines points to what the GPU was given; sums that differ from each other, to the shader compiler.
`LARECOMP_LIGHT_PROBE=0`: the shader as translated; a number: lights over it are noted instead of 1000.
