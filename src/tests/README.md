# Regression checks

From the repository root, run `make test` with GCC or Clang in C99 mode,
`jq`, `pkg-config`, the development headers and libraries configured in
[`config.mk`](../config.mk), and the system math library. The test target
compiles temporary executables from the production sources. It covers layout
geometry and gap branches, including exact bottom-stack and centered-floating
master geometry in portrait and landscape with a floating client, core
monitor/client state helpers (including
stack positions for previous selection, increments with wrapping, hidden and sticky
clients, missing or hidden selections and empty lists; monitor traversal in both directions
and wrapping with one, two and three monitors, removing the first, middle,
last and only monitor and unmapping then destroying its bar,
showing all monitors before arranging them, and restacking only when arranging
one monitor, restoring both per-tag layout slots and master settings with either
layout selected, refusing scratchpad-only tag views, spawning a missing scratchpad
with empty or unrelated client lists using a spawn stub, reading the parent of a process from
`/proc/<pid>/stat` for swallowing when the process names itself with spaces
and parentheses, preferring the terminal nearest to the application, loading
Xresources string, integer and float values while ignoring missing or non-String
resources and rejecting strings without room for their NUL terminator (including
zero-sized destinations), keeping the selected-tag font set disabled for an empty
or NULL `selfontweight`, filtering status bytes 1-31 while preserving all other
non-NUL bytes,
including in-place filtering, parsing, measuring and click mapping of
status2d codes with every truncated, malformed or out-of-range form falling back to plain text,
including malformed, adjacent and truncated codes in the same status,
plus palette loading that accepts only exactly `#rrggbb`, status block mapping
with unmarked text, consecutive markers, UTF-8 and an empty status, and finding
the dwmblocks PID without parsing anything when `pidof` fails or prints nothing,
never signalling a remembered PID that no longer is dwmblocks,
and `buttonpress()` signalling the block under a status click, including a
status wider than the bar and the exact first and last pixel of each block, all
without X11, XTEST or `pidof`),
tag shifting in both directions, including multi-tag views, scratchpad clients,
views with no clients and multi-step shifts; shifttag also checks all clients,
never moves a window onto a scratchpad tag and does nothing when no client matches,
UTF-8 decoding and drawing API guards, utility error behavior, and
build/configuration/manpage contracts, including the `selfontweight` selected-tag
font set, the PKGBUILD source and
dependencies and the LICENSE file shipped by `make dist`, that editing a
source that `dwm.c` or `config.h` includes rebuilds `dwm.o`, that `make install` puts the man
page in `man1` and `make uninstall` removes it, and that `make install`
and the Arch package's install and upgrade scriptlet give `dwmsysmon` the
`cap_perfmon=p` (permitted only) capability with a stub `setcap`, and only print how to set it
when that fails, without failing themselves, and that
`make dist` ships and `make install` installs `scripts/map-touchscreen.sh`.

`touchscreen.sh` runs `scripts/map-touchscreen.sh` with stubs for the X tools and
`udevadm`. It must map once at the start and once per burst of events, give turned
and mirrored panels the matrix that `xinput map-to-output` would set, leave the
mapping alone while the panel is off, and end with the X session. It may make only
the listed calls: `xev -event randr`, `xinput map-to-output` and `xrandr` without
`--current` make the X server ask the monitors again, which blocks it and, with a
monitor that is just being switched, causes the next event. Xvfb has no such
monitors, so that loop itself is not part of the check. If Xvfb, `xinput`, `xev`
and `xrandr` are available, the script also runs with these against a private
Xvfb, where it must follow a change of the desktop's size; otherwise this part is
reported as skipped.

The state and geometry checks are headless and never execute configured desktop
commands. If Xvfb, `xdpyinfo`, `xrdb`, and `pkg-config` are available, `run.sh`
also starts a private X server and the production `dwm` event loop. When the
XTEST development files are available, an XTEST client checks that idle Mod+q
delivers a WM_DELETE_WINDOW request without further input, and that a click on
an unfocused client is replayed before subsequent typing; both deliveries must
occur without an external wake. It checks that switching to an empty tag clears
the selected client's title from the bar, and switches between tags with different
layouts, master counts and bar visibility, checking that both view and toggleview
restore the windows' geometry. It also shows and hides an existing scratchpad
repeatedly and checks focus; a terminal stub prevents accidental desktop launches
if scratchpad lookup fails. If the files are unavailable, this input regression
check is reported as skipped. A separate Xlib check unmaps, remaps and destroys
tiled clients, checking that removal updates the client list, focus and remaining
window geometry, including when the last client is removed. It also verifies
that an `ibcalpha-ibc-IbcTws` window inherits the current tag and focus, accepts
a floating resize, and leaves no client or focus behind when destroyed. It does
not exercise removal of a swallowed client. With the XTEST files and `pidof`, and
no real dwmblocks running, a fake `dwmblocks` logs the signals it receives
while XTEST clicks the status of the bar: each click must reach the block under
the pointer, pixel-exact against the drawn status, including when the status
is wider than the bar; this is the pixel-level counterpart of the headless
`buttonpress()` check above, which runs everywhere. The production `transient.c`
executable is also exercised. An Xlib client verifies
resource-driven borders,
rendered bar text, the fallback status after the root window name is deleted,
a status that leaves only a narrow gap before it without stale title pixels,
colored status segments set through the root window name
(pixel colors, alignment against the right edge of the bar, that codes take
no width, and that text and rectangles pushed off the left edge by ^f advances
beyond 16-bit X11 coordinates are not drawn, and that the status background
still covers the bar), a `dwm.color<n>` palette change
followed by SIGUSR2 and a malformed palette value keeping its default,
MapRequest, tiled and floating ConfigureRequest handling, ConfigureNotify
delivery, transient-window placement, and `_NET_WM_STATE` read only as a
32-bit ATOM: a 32-bit `_NET_WM_STATE_FULLSCREEN` makes a window fullscreen,
while 8-bit data holding the bytes of that atom, or a single byte, does not.
`_NET_CLIENT_INFO` set before a window maps is likewise read only as two
32-bit CARDINALs: 8-bit data leaves the window shown on the current tags, tags
outside the tag mask are dropped, and a 32-bit tag 2 is still restored.
Negative size hints (minimum, maximum, increment and zero aspect) must leave a
floating window at its requested size, and a root ConfigureNotify without a
size, which any client can send, must leave the bar as it was.

Before the input checks, `x11.sh` runs ten window-state fixtures from `x11.c`
against the same dwm. Each cleans up its clients, and a failing one is reported
at the end so the remaining X11 checks still run. Set
`DWM_X11_STATE_FIXTURE=<name>` to run only that fixture: the switcher checks
before it and every X11 check after it are skipped. `x11.sh` pins a UTF-8
locale (`C.UTF-8` or the first one available) because the title checks decode
UTF-8 `_NET_WM_NAME`; without any UTF-8 locale it skips `titles` and says so.

- `fullscreen-properties`: a window mapped with `_NET_WM_STATE_FULLSCREEN`
  anywhere in its `_NET_WM_STATE` list, including after nine other atoms or
  twice, starts fullscreen, while an empty or unrelated list, a CARDINAL list
  or 8- and 16-bit data does not. A fullscreen window keeps the monitor
  geometry when it asks to be resized; a tiled one keeps its tile and a normal
  dialog accepts the resize.
- `fullscreen`: REMOVE, ADD and TOGGLE requests, with the atom in either
  slot, enter and leave fullscreen for tiled and floating clients without
  moving focus, and actions 3 and -1 change nothing. Leaving fullscreen
  restores the size, border and tiled or floating resize behavior.
- `fullscreen-state-preservation`: with no, one or two other states
  (`_NET_WM_STATE_STICKY`, `_NET_WM_STATE_DEMANDS_ATTENTION`) set before
  mapping, entering and leaving fullscreen, from mapping or by request, adds
  or removes only the fullscreen atom; requests about the other states change
  nothing.
- `initial-fullscreen-exit`: a tiled, dialog, transient or rule-floating
  window mapped fullscreen returns, on REMOVE or TOGGLE, to the size, border
  and resize behavior of the same window mapped normally.
- `fullscreen-message-formats`: 8- and 16-bit `_NET_WM_STATE` messages whose
  bytes resemble a valid request are ignored; the 32-bit ones act.
- `active-window-messages`: a 32-bit `_NET_ACTIVE_WINDOW` request marks a
  background client urgent without moving focus or geometry, while 8- and
  16-bit ones do nothing; focusing the client clears the urgency.
- `titles`: the bar shows `_NET_WM_NAME` over `WM_NAME`, on mapping and on
  live changes, and falls back to `WM_NAME`, or to the unnamed title, when
  the preferred property is emptied or deleted. Each check compares the left
  half of the bar with a reference rendered live, never with fixed pixels.
- `urgency-lifecycle`: deleting `WM_HINTS` clears urgency set by the client
  or by an activation request, so the bar matches the nonurgent reference
  again, also after a forced redraw.
- `focus-hints`: every ICCCM input model, including live hint and
  `WM_TAKE_FOCUS` changes, focuses the client directly or by message as
  expected, and deleting `WM_HINTS` restores direct focus.
- `size-hints`: live minimum, maximum, base, increment and aspect hints
  constrain a floating client, and replacing or deleting `WM_NORMAL_HINTS`
  removes the old constraints.

`input pointer` (needs `xrandr`) runs a fresh dwm on three RandR monitors, one
below another. `Super+h` and `Super+l` must take the pointer to the centre of a
monitor on the first visit and to where they left it afterwards, keep that
monitor's focused window, keep typing off the other monitors when the target is
empty, end on the right monitor when both are queued, and forget the place when
the monitor's size changes.

The robustness checks (`robustness.c`, with XTEST) start a fresh dwm on two
monitors for each fixture, as a failing one may end dwm. The `unplug-` ones need
`xrandr`, which sets up two side-by-side RandR monitors in Xvfb and removes them:

- `size-hints`: increments, aspects, minimum and base sizes that would lead to
  a size of zero, or one that is zero in 16 bits, leave dwm running.
- `sticky-release`: a window that stops being sticky on another tag is hidden
  and loses the input focus, and stepping through the empty tag is harmless.
- `sticky-monitor`: a monitor whose only window is a sticky one sent there can
  be selected, and focuses it.
- `swallow-list`: `_NET_CLIENT_LIST` names the terminal again after the
  application that replaced it is gone, and a swallowed terminal that maps
  itself is not managed a second time.
- `scratchpad-tags`: moving a window on from the last tag, giving it every tag
  or sending it to a monitor that shows every tag gives it no scratchpad tag.
- `fullscreen-monitor`: a fullscreen window covers the monitor it is sent to,
  and leaving fullscreen after that and a screen change restores its own size.
- `fullscreen-other-tag`: a window that opens on another tag leaves a fullscreen
  one alone, as does one swallowed by a terminal on another tag, while a tile
  that opens beside it ends its fullscreen.
- `protocol-messages`: `WM_TAKE_FOCUS` carries no uninitialized data.
- `spawn-session`: a program dwm starts leads a session of its own.
- `unplug-sticky`: a sticky window moves to the remaining, empty monitor when
  its own is removed, and is focused there.
- `unplug-swallowed`: an application stays managed when its monitor is removed
  and then the terminal hidden behind it exits. The use after free this once
  was shows reliably only in a build with `-fsanitize=address`.

The XTEST switcher checks use a private Xvfb with two different-sized Xinerama
heads. The appearance check opens the panel with a synthetic Xresources palette,
then reloads it with SIGUSR2 while the panel is still open. It checks actual
border and row pixels, the opacity CARDINAL at explicit settings including 100%,
and hint removal for missing, invalid, and empty settings. Empty color overrides
restore the normal foreground, background, and border. The check also verifies
that app opacity hints and keyboard focus on the client's child window survive
each reload. It verifies both bars' opacity hints in both palettes with a valid
override and with missing or unsupported overrides. The check retries a switcher
style after a failed theme reload with the bar override unchanged. It verifies
the reopened panel and a subsequent reset, and checks that theme recovery
restores both client borders from 3 to 2 pixels and repaints the selected border
with the recovery color.

With the panel closed, the check uses Mod+F5 to reload only switcher opacity.
It verifies that the visible scratchpad keeps its moved geometry and child
focus and that the next panel uses the new opacity hint. Before the next
resource reload, it runs a layout pass to verify the tile stays gapless and
toggles sysmon once to verify it publishes off. Sending SIGUSR2 without new
resources, reapplying the current switcher opacity, and adding or clearing the
bar override all reapply configured sysmon and refresh the scratchpad's focus
and layout. The check reads the opacity CARDINAL on both live bars and the
reopened switcher after each ordinary reload, including the transition from an
80% switcher with default bars to 90% on all three windows.

The navigation check verifies panel placement, row counts, highlight order and
wrapping, and visible and hidden activation. It measures row counts against the
one-window panel for shown, hidden scratchpad-only, and hidden mixed-tag
scratchpads. See the [Ctrl+Esc entry in `dwm(1)`](../dwm.1) for controls.
Highlight pixels are checked as j and k wrap while the original client retains
focus.
The step check first verifies that dwm holds no root grab for Ctrl+Tab or
Ctrl+Shift+Esc and that both reach the focused client. It then enables Esc
auto-repeat and observes a repeat at the focused client before opening the
panel. It checks the initial highlight, per-tap movement and wrapping, repeat
suppression, and focus before and after Ctrl release, then that Ctrl+Shift+Esc
after a step closes the panel and Ctrl release keeps the original focus.
New clients probe the ordinary tags; two scratchpad-only windows on each monitor
probe the scratchpad bits. The view, focus, and geometry checks cover monitor
isolation and compare hidden activation against recorded monocle geometry on
one destination and tiled geometry on the other. Queued Ctrl+Esc and j/k
sequences end with a printable key that must reach the chosen directly focusable
client. A plain resize must change a floating client's geometry without losing
keyboard focus. Move and resize drags must finish when the opener arrives
before button release. On an empty monitor, holding the opener must show no
panel and leave the keyboard available for an application grab. The panel must
stay above an overlapping floating client after restacking, then close if that
client gains the fullscreen lock. A synthetic independent master keyboard
checks that the switcher does not reserve Ctrl+Esc on that device or block
Super+j while the panel is open.
With two visible windows, latched Ctrl must leave focus and typing at the origin.
The check also tests a focus round trip from root, an unmanaged popup, or a
client child. It covers both Ctrl keys, Shift+Esc cancellation with Esc held
through repeat, stale targets, unrelated updates on the other monitor, an
application keyboard grab, and Ctrl+j/k delivery after dismissal. After dwm has
handled the opener's Esc release, the fixture queues removal of a listed window
followed by Esc and checks that the panel stays closed and the next printable
key reaches the original client. A second XKB group relocates Esc, j and k. The
fixture checks that the alternate keys and Shift+Esc work and that an
application can both register and receive the Ctrl shortcut on the inactive
group's Esc keycode.
If two keycodes map to Esc, a conflicting Ctrl+CapsLock grab on the first must not
prevent plain Ctrl+Esc from opening the panel on the second. With Num Lock
removed from the test keymap, plain Ctrl+Esc must still open the panel and
Ctrl+AltGr+Esc must reach the application.

The slave-switch check mirrors xcape remapping Caps Lock to Esc. Ctrl, Shift
and Super_L come from Xvfb's own keyboard and the opener from the XTEST
keyboard, so the server reports a keyboard MappingNotify each time the source
changes. One opener tap must commit the previous window on Ctrl release.
Opener taps after a Super_L tap must advance once each and wrap. Shift+opener
and, with another opener, Escape must cancel, and a printable key must then
reach the right client. A real keymap change while the panel is open must
neither close it nor stop the next opener from advancing. With the opener
remapped away, Ctrl release must still activate the highlighted row, and the
restored opener must open the panel again.

A second build sets `switcherkey` to `XK_Tab` in a copy of `config.h` and runs
the step and slave-switch checks with Tab on its own single-head Xvfb. It must
open, step, wrap, commit, and cancel with Ctrl+Shift+Tab and with Escape, while
Ctrl+Esc and Ctrl+Shift+Tab stay unreserved and reach the focused client.

Xvfb's overlapping heads leave the side-by-side checks unexercised. Build the
`DWM_TEST` dwm and `input` binaries using the compiler commands in
[`x11.sh`](x11.sh). Use the script's terminal stub and start the test dwm on a
fresh, isolated X server with exactly two Xinerama heads, head 0 to the left of
head 1, and the pointer on head 0. Run `input switcher` on that display. The
check distinguishes motion in the same root-window gap from crossing between
heads, then reopens on the newly selected monitor. Moving from A's root gap
into B's top bar with the panel closed must leave A selected.
With the panel open, crossing directly between the two top bars in either
direction must close it before Ctrl is released. A queued crossing from a
client on A into B's root gap and back to A must cancel without activating a
row. A middle click queued in B's gap must toggle only B's bar, even if the pointer
has already returned to A. Closing an unlisted scratchpad while the pointer
crosses into a B client that consumes motion must dismiss the panel before
Ctrl release without changing focus or revealing the highlighted hidden tag.
With Ctrl+Esc queued between the scratchpad removal and crossing, the panel
must map and then close while Ctrl is still down. Without an opener, the same
restack must leave focus and monitor selection on A when B consumes motion.
If the last root motion was in A's gap and a B client consumed motion on entry,
moving from that client to B's root gap during restack must still select B.
With the pointer initially on B and A selected by keyboard, a suppressed enter
into A before the opener and a return to B after it must cancel without revealing
A's hidden row. If the suppressed enter into B happens before the opener,
subsequent motion from a B client into B's gap must leave A's panel open.
During restack the fixture checks both delivered event orders: a crossing
before the last Ctrl release cancels, while a release delivered first reveals
and focuses the hidden target. For release-first, the fixture waits for
logical Esc release and a subsequent dwm configure reply, then checks that
Ctrl is logically up before moving the pointer. Neither fixture exercises
physical hotplug.

Autostart is disabled only in the `dwm` test build, so no configured desktop
command is launched.

The Xlib client waits for the production `transient.c` window to be managed
before it creates its tiled window; this order is deliberate, so the tiled
window is always the newest, selected client for the bar checks.

The geometry harness supplies the monitor/client iteration and resize boundary
used by the layout code. It checks that layout factors and pixel remainders use
the tiled-client count, excluding floating clients, including with no master.
For centered master it also checks exact rectangles with a floating client,
odd pixel remainders, and zero, one, two or more masters than tiled clients.
It verifies requested rectangles; it does not test X server placement, size hints,
or full key event dispatch. The normal `make`
target remains the production build check.

The `sigusr2` check builds the production signal-pipe module and sends SIGUSR2
from a child process while the test process is blocked in `poll`. It verifies
that the signal wakes the wait, the reload callback observes updated resource
data, the callback runs outside the signal handler, and the pipe is drained.
This behavioral check does not need an X server.

The `borderwidth` check uses the Xresources parser to verify that
`dwm.borderpx` selects one or two pixels, ignores `dwm.color8` and dwmblocks
resources, and falls back to the configured width for missing, invalid, zero,
negative, and out-of-range values. The `selborder` check uses the Xresources
parser with dark and light resource databases. It verifies that
`dwm.selbordercolor` selects each theme color, `dwm.color8` cannot override it,
and the configured orange value is used when the dedicated resource is absent.

To capture the live reload visually, run:

```sh
DWM_X11_CAPTURE_DIR=/tmp/dwm-captures make test
```

The X11 integration test checks a one-pixel dark-theme border and a two-pixel
light-theme border on the same selected client before and after sending SIGUSR2
to the running test dwm. It also verifies a hidden client's tag assignment and
the selected tag view survive the reload. When capture is enabled, it writes
`dark.png` and `light.png` to that directory. CI
uploads both images as the `xresources-reload-screenshots` artifact and adds a
direct download link to the workflow summary.

The `eventloop` check runs the production `run()` with a MapRequest handler
that performs a raw XCB round trip (as `winpid()` does) while a second
MapRequest arrives, and verifies the loop dispatches the event XCB queued
instead of blocking in `poll`. It runs from `x11.sh`, so it needs the
private X server.

The dimming check (`dim.c`, needs `xrandr`) runs a fresh dwm from `x11.sh` on
two side-by-side monitors and stands in for the compositor. It verifies that no
`dwm-dim` sheet is shown without a compositor; that with `dwm.inactivedim` set
the sheet has that opacity, takes no input and covers every window but the
focused one as focus moves within and across monitors; that a window made
fullscreen while unfocused is uncovered and covered again when it leaves
fullscreen; that a menu stacked below a client is left uncovered until it
closes; and that 0, an invalid value or the compositor leaving hides it.

The slide checks (`slide.c`, need `xrandr` and XTEST) run on two such monitors
too, and also stand in for the compositor. `slide model` calls dwm's own
functions: the movement goes through the same places as the macOS recurrence;
every frame shows both tags, the old bar, the gap, a sticky window (a shaped one)
and an open menu where they belong; the last frame is the desktop, pixel by pixel, and as
dark where a window is inactive; Left on the first tag, Right on the last one and
any press without a compositor start no slide; a second press goes on or turns
round on the same sheet and a repeated one waits; another view, a missing frame
and the time limit end the slide; and only the selected monitor slides.
`slide <pid>` presses the real keys for a running dwm, holds one down, and lets
the compositor leave, a monitor go and dwm quit in the middle of a slide.

`x11.sh` also executes `docs/dwm-light.sh` and `docs/dwm-dark.sh` with stub
`xfconf-query`, `gsettings` and `atc`, a stub `pkill` that signals only the test
dwm, and a stub `notify-send` that records its arguments (so no real
notification is ever shown). With every desktop step failing, each script must
exit non-zero, name the three failed steps on stderr and send the same text as
a critical notification, whether `notify-send` succeeds or fails, yet the
selected border and the bar background must still switch to the light and dark
theme. After each run `xrdb -query` must show `dmenu.color0` and
`dmenu.color4` equal to `dwm.color0` and `dwm.color4`, so a dmenu started later
gets the theme colors. With every step succeeding, each script must exit zero,
stay silent and send the low-urgency "Switched to <theme> theme" notification.
The test seeds conflicting opacity resources and checks that each script
replaces them with the [documented preset values](../../README.md#theme-switching).
Each script must also set `dwm.inactivedim` (15 dark, 5 light).

The `sysmon` check covers the contract between dwm and the `dwmsysmon`
sampler without X: parsing the CPU line of `/proc/stat` (truncated, signed,
overflowing and otherwise malformed lines are no reading), the usage between two
readings (counters that stand still, go backwards or exceed the elapsed time are
no value), the sampler's histories (the latest 16 readings, oldest first, the
oldest dropped when it is full, and cleared by a missing or out-of-range
reading; the CPU and the GPU usage each have their own), and the property
payload (`cpu=<0-100>`, `temp=<0-150>`, `fan=<rpm>[,<rpm>...]` with up to four
fans of 0-30000, `cpuhist=<0-100>[,<0-100>...]` with up to 16 samples, and
`gpu=<0-100>` and `gpuhist=` like `cpuhist=`, in at most 256 bytes;
oversized, empty and NUL-containing payloads are no value, and a malformed,
out-of-range or repeated field, such as a history with an empty, signed,
four-digit or out-of-range sample or a 17th one, is missing while the others
stay, even when several fields are rejected and malformed and valid repeats
appear in either order; rejected lists leave no partial samples in the output.
Every combination of values and history lengths survives encoding and
decoding, the longest payload fits, and without a GPU still fits the 128 bytes a
dwm from before the GPU usage reads, encoding leaves out a usage or history with
a sample out of range or too many samples rather than sending part of it, a
buffer one byte short of the longest payload is no payload, and the decoder dwm
had before temperatures and fans still reads the CPU usage of a new sampler). It
also builds fake sysfs trees in a scratch directory for the sampler's sensor
sources: none at all, a Dell-like laptop (sparse `coretemp` inputs, the same two
fans on the fast `dell_ddv` and the slow `dell_smm` chip, a `dell_smm` label
that cannot be read, `nvme`, wifi, battery and `amdgpu` chips that must not be
used), two fans, one and none, labels that pick the package or die sensor
(`Package id`, `Tdie` over `Tctl`), the chip priority (`coretemp`, `k10temp`,
`zenpower`, `cpu_thermal`) and the `x86_pkg_temp` thermal zone fallback, two CPU
packages, unreadable and malformed or implausible readings (missing, and the
read reports the failure), more chips and fans than are used, attributes and
roots too long for the buffers, when sources are looked for again, and the
slower cadence for slow reads. For the GPU usage it builds fake DRM trees and
replaces `read()` in the check, so that every read of a GPU's usage or of an
Intel GPU's counter (what would wake a suspended GPU) is counted and can fail
with EBUSY, and `perf_event_open` (through `syscall()`) with a fake i915 PMU
whose counters are files holding the busy and enabled time, which opens fail
with a set error, or with EPERM unless `CAP_PERFMON` was made effective by a
`capget`/`capset` pair that is refused when it is not permitted: no GPU, or
none with a usage (connectors, render nodes and a card without a source are not
used), amdgpu's `gpu_busy_percent` (malformed and out-of-range readings are no
value), each `power/runtime_status` (read when `active` or `unsupported`; idle
with no read when `suspended` or `suspending`; no value and no read when
resuming, in error, malformed or missing), a read failing with EBUSY or a usage
that cannot be read (no value, and looked for again), an Intel GPU's engines
(the `*-busy` events of its PMU with an engine config, other events and
malformed configs left out, at most 16 in order of class and instance; its
counters opened system-wide on the first CPU of the PMU's cpumask, with the
enabled time, only at the start, even while it is suspended, without a read,
and never by a later look for GPUs; no counters, never shown, asleep or
awake; the busiest engine's share of the enabled time, rounded, at most 100%;
asleep idle with no read, and the first reading since it woke up, like the
very first, pending; counters kept open when the GPUs are looked for again and
closed, without new ones, when the engines change or the GPU goes away;
counters that stop or go backwards no value, counting again from there,
counters that cannot be read closed for good, and counters that cannot all be
opened at the start none left open; EACCES, EPERM and other open errors never
showing the GPU; a pending reading publishing no usage while the history goes
on; xe, a missing driver, a PMU without a type or of type 0 or without engines
not used; a discrete card's PMU named after its PCI device beside the
integrated one's, and a cpumask range or none),
a hybrid laptop (the busier GPU, the suspended one idle and not read, one
failing with EBUSY beside one read, an awake one beside a suspended Intel GPU,
a pending Intel GPU beside a suspended one, and an awake amdgpu listed before
an Intel GPU that just woke up, whose pending reading hides nothing), `CAP_PERFMON` made effective
once at the start when permitted, and, when it is not (a container, an old
kernel), the counters not opened, the Intel GPU never shown and an amdgpu beside
it, with the CPU, still read, giving up every capability for
good (`capset` asked to clear them all, and `NoNewPrivs` set and no ambient
capability left in `/proc/self/status`, also when the check runs as root), more cards than are read, the
delay between reads (never within the longest autosuspend delay of the GPUs
plus a second, a delay that cannot be read or is negative, the sampler's
interval at least, 5% of the time for slow reads, no overflow), the history and
when GPUs are looked for again, and paths cut short. `core.c` also checks the section's text with and
without each field, split where the graphs go (the GPU usage last, `-` for a
GPU history without its usage), that its width follows the
fields present but not their values, and that it is centred and left out, never
overlapping the layout symbol or the status, on wide and narrow bars and at the
exact boundaries; with the graph (16 bars of `sysmongraph` / 16 px, 1 px at
least, none for a width of 0 or below) the section is wider by the graph, and
by a second one with a GPU usage or history, and
when room runs short the graphs lose the same bars one at a time down to none before the
section is left out, at the exact pixel where the status begins and where the
title would keep only a bar height. It checks that a held value, history
included, expires on time and that dwm sets no poll timeout without one, and that
a click on the section, its
graphs (the GPU's included) or the gap up to the status is neither a title, layout symbol nor status
click, while a click on the title left of it, on the status, or with the section
off or left out for lack of room keeps its usual meaning.

`sysmon-x11.c` runs from `x11.sh` against the running test dwm and recognises
the system monitor section by the bar pixels it produces. It enables the
section through Xresources and SIGUSR2, and uses itself as a stand-in sampler to
check that values show up and differ, that the temperature and every fan show
up and change the bar, that a malformed temperature or fan list is left out
without hiding the other fields, that garbage (wrong content, wrong type or
format, oversized, empty, removed) shows `-`, that a value nobody refreshes goes
stale by itself and stays while it is refreshed, and after each of these that
dwm still redraws a status change. For the graph it checks that it is 32 px
wide between the CPU usage and the other fields, with no text pixel in or next
to its columns; that full bars are all as high, on one bottom row; that a
history of 100% then 0% is a full bar left of a 1 px line at the right end and
a single 50% sample half a bar there, with the rest of the graph empty, and a
99% sample a full bar (heights are rounded to the nearest pixel); that a
malformed history (empty, out of range, signed, four digits, 17 samples,
repeated and more) draws nothing and leaves the other fields where they are;
that a history goes stale with its value; and, with the status a red rectangle
of a width searched for, that a status taking the graph's room cuts it to whole
bars, keeping the newest, while every pixel of the status stays red and the
section keeps at least as far from the status as the graph is from the CPU
usage. With a GPU usage it checks that the usage shows and its value changes the
bar, that a malformed usage or history is left out on its own, that a GPU
history without its usage still draws, that the GPU graph is 32 px wide after
the CPU graph and the other fields, with no text in or next to it, its full bars
as high and on the same row as the CPU's, a history of 100% then 0% a full bar
left of a line, and the CPU graph untouched by it; and that a status taking
the room cuts both graphs to the same whole bars, the GPU's keeping its newest
and its gap from the status, which stays red. The test dwm finds `dwmsysmon` through a
symbolic link first on its `PATH`, which the check points at a stub that exits
at once while it stands in for the sampler, and at the fixture build of the real
sampler otherwise; samplers are counted by their executable and `DISPLAY` in
`/proc`, so an installed `dwmsysmon` is never started or counted. It also checks that the section is centred
in the bar with a short status text, that a long status text changes nothing
left of itself (the text is as many `m`s as leave the section room for its full
graphs with the bar height and three widths of an `m` to spare, measured on the bar, so the check
holds whatever font `monospace` resolves to), and that it is left out, without
overlapping anything, when a very long status text reaches the centre, with
the CPU usage alone, with the temperature and one, two or four fans, and with a
GPU usage after them. It first
checks that dwm, running with the section off by default, started no sampler.
It then shows the section so that dwm starts the real `dwmsysmon`, built with `SYSMON_STAT_PATH` pointing at a fixture
instead of `/proc/stat` and `SYSMON_SYS_PATH` at a fake sysfs tree instead of
`/sys`, and sampling at the default 4000 ms interval (with `dwm.sysmonstale` at
9000), and checks the published value and the bar for a changing load (the
bar outside the graph's columns, which the stand-in measures for each set of
fields, since the graph follows the sampler's history), that the history
holds 20%, 80% and 20% in that order and ends with the published usage, and
that dwm draws it exactly as it draws the same payload from the stand-in, that it
publishes every 4000 ms as dwm tells it, every 1000 ms when another interval is
published in dwm's place, and every 4000 ms again for an interval below 250 or
above 60000 ms, a stopped (hung) sampler, a malformed and a missing stat file
(`-`, then recovery), a hidden section (the sampler exits and leaves no value,
and showing the section again starts a new one whose value comes back), a
sampler stopped with SIGSTOP while the section is hidden (dwm hides the section
and stays responsive, and when the section is shown again the sampler dwm
starts retires the stopped one once it continues), the sampler dwm starts holding no capability and unable to gain
any (`/proc/<pid>/status`), sensors appearing in the fake tree (the temperature
and both fans of a Dell-like laptop, then one fan, none, and a malformed
temperature, each published and drawn), a sensor read that hangs (a FIFO as the
temperature input: dwm stays responsive and lets the value go stale, and the
value returns once the read completes), an amdgpu card in the fake tree (its
usage published and changing, its history holding the readings in order, and
dwm drawing the sampler's payload exactly as the stand-in's; while
`runtime_status` is `suspended`, published as idle while the CPU usage goes on,
with `gpu_busy_percent` a FIFO nobody ever opens; then active again with an
`autosuspend_delay_ms` of 10000, read at most every third 4000 ms sample so the
reads never keep it awake, and gone, after which no GPU is published or drawn;
then an i915 card with a PMU whose counters the sampler cannot open, as without
`CAP_PERFMON`, never published or drawn, awake or asleep), a sampler started by hand taking over
from the one dwm started, and a clean exit on SIGTERM. With XTEST available it
also toggles the section with Super+Shift+b, which must stop the sampler and
remove its value, then start a new one whose value is shown. The test dwm is
left with the section hidden and no sampler running.

`core.c` also runs the command dwm hands to `system()` at startup against stub
`killall`, `dwmblocks` and `dwmsysmon` programs, with nothing else on `PATH`, and
checks that it starts `dwmblocks` but neither starts nor stops a sampler. With
the process start and the X property recorded instead, it checks that dwm starts
`dwmsysmon` exactly once each time the section turns on (at start-up with the
resource set, by Super+Shift+b or by a reload), never with the section off by
default or on a reload that changes nothing, and that hiding the section only
publishes the flag the sampler exits on. It also checks that dwm publishes the
4000 ms sampling interval of `config.h` and that the default staleness limit
covers more than two samples.
`sysmon-lifecycle.sh` runs from `x11.sh` with two private X servers standing in
for two X sessions of one user, each with the test dwm, which starts a real
`dwmsysmon` (found first on its `PATH`) reading an advancing fixture and an
empty sysfs tree. Samplers are counted per display by their executable and
`DISPLAY` in `/proc`. With the section off by default no sampler runs on either
display; showing it through Xresources and SIGUSR2 starts exactly one sampler on
that display only. A replacement sampler on one display must retire that
display's sampler only. Hiding the section there must stop its sampler and
remove its value while the other display's sampler and value stay untouched, a
sampler started while the section is hidden must exit at once, and showing it
again must start a new one whose value comes back. A sampler stopped with
SIGSTOP before the section is hidden must be retired, once it continues, by the
one dwm starts when the section is shown again. Restarting dwm there must leave
the other session's sampler and value untouched; dwm started with the section
shown starts a sampler right away, and started with it hidden starts none. When
dwm exits normally with the X server still running, or is killed outright, its
sampler must exit and remove its value, and a sampler started after dwm is gone
must not linger.

SIGUSR1 stays reserved for dwmblocks; SIGUSR2 requests the Xresources reload.

`touchscreen.sh` runs `scripts/map-touchscreen.sh` with stub `xinput`, `xev` and
`udevadm`: it maps at start, although that fails, and once after each burst of
events, ends with `xev` without leaving `udevadm` running, and prints its usage
when an argument is missing. No X server or touch device is involved.

`changelog.sh` feeds sample PR bodies to `.github/scripts/check-changelog.sh`, the
script behind the `PR changelog` workflow: a non-empty `## Changelog` section
(including `none`) passes; a missing, empty or comment-only one fails. Text that
the no-mistakes tool appends to a PR body does not count as part of the section.

`changelog-feed.sh` runs `.github/scripts/extract-changelog.sh` and
`post-changelog.sh` (the `Changelog feed` workflow) against sample PR bodies and
a stub `gh`: every merged PR with changelog lines that is not yet on the open
"Changelog" issue (created and pinned when missing) is commented once, oldest
merge first, with the date, PR link and merge-commit link; `none`, empty
sections, unmerged PRs, PRs merged before the script's cut-off date, PRs into
other branches and the repository's own `master` post nothing.
