# dwm (DrMeosch's build)

DrMeosch's build of [dwm](https://dwm.suckless.org/) 6.5, based on [Luke Smith's build](https://github.com/LukeSmithxyz/dwm), with Xresources-driven theming and live dark/light reload. Security fixes from versions 6.6-6.8, and later upstream robustness fixes, are backported.

## Features

- Luke's build patches: clickable status bar (statuscmd), scratchpad, bstack/fibonacci/deck/centered-master layouts, vanitygaps, sticky windows, hide-vacant-tags, stacker, shiftview, swallow, true fullscreen. See [`src/README.md`](src/README.md) and [`src/config.h`](src/config.h) for bindings.
- Cross-tag window switcher: see [<kbd>Ctrl+Esc</kbd> in `dwm(1)`](src/dwm.1) for controls, the application shortcut trade-off, and changing the binding in `src/config.h`.
- Slide to the next or previous tag with <kbd>Ctrl+Alt+Right</kbd> or <kbd>Ctrl+Alt+Left</kbd>, as macOS slides between Spaces: wallpaper, bar and windows move together, with the same movement and the same black gap. It stops at the first and the last tag. It needs a compositor, see [Compositor](#compositor); without one the tag changes at once.
- Colored status bar segments ([status2d](https://dwm.suckless.org/patches/status2d/), reimplemented with bounds-checked parsing): `^c#rrggbb^`/`^b#rrggbb^` truecolor codes and `^C<0-15>^`/`^B<0-15>^` codes that follow `dwm.color0`..`dwm.color15`. Clickable status regions (statuscmd) stay aligned. Grammar in [`src/dwm.1`](src/dwm.1).
- Optional system monitor section centred in the bar (CPU usage with a small graph of its recent samples, plus the CPU temperature and every fan's RPM where the machine reports them, and the GPU usage with its own graph on AMD and Intel GPUs, read without ever waking a sleeping GPU (Intel's needs a capability, see [Intel GPU usage](#intel-gpu-usage)); when a long status text leaves it little room the graphs shrink first, and the section is left out when there is none), off by default: <kbd>super+shift+b</kbd> or `dwm.showsysmon: 1`. A separate sampler, `dwmsysmon`, runs only while the section is shown: dwm starts it when the section is turned on and it exits when the section is turned off. It reads the sensors and publishes the values in a root window property, so dwm only draws them and stays responsive when the sampler or a sensor is missing, slow, stuck or sends garbage (the CPU then shows `-` with an empty graph, and a missing temperature or fan is not shown). See [`src/dwm.1`](src/dwm.1).
- Xresources colors and settings (`dwm.color0`, `dwm.color4`, `dwm.borderpx`, `dwm.selbordercolor`, and `dwm.color1`..`dwm.color15` for status colors).
- Live theme reload via [SIGUSR2 in `dwm(1)`](src/dwm.1).
- Optional darkening of inactive windows on every monitor (`dwm.inactivedim`, needs a [compositor](#compositor); fullscreen windows stay bright). See [`dwm(1)`](src/dwm.1).
- Configurable border width and selected-border color. See the [Xresources settings in `dwm(1)`](src/dwm.1).

## Layout

| Path | Purpose |
| --- | --- |
| `src/` | dwm sources, `config.h`, `config.mk`, man page, `PKGBUILD` |
| `src/tests/` | Regression checks (see [`src/tests/README.md`](src/tests/README.md)) |
| `scripts/map-touchscreen.sh` | Keeps a touch screen on its own panel, see [Touch screen](#touch-screen-with-several-monitors) |
| `docs/dwm-dark.sh`, `docs/dwm-light.sh` | Switch GTK/xfconf theme, merge Xresources (`dwm.*` plus `dmenu.color0`/`dmenu.color4`), then `pkill -USR2 -x dwm` |
| `src/dwmsysmon.c`, `src/sensors.c`, `src/sysmon.c` | System monitor sampler, its temperature, fan and GPU sources, and the shared value format |
| `Makefile` | Top-level build, test, install, and dist targets |
| `treehouse.toml` | Worktree pool config |
| `.github/workflows/ci.yml` | CI: `make test`, then `make` |

## Build and install

The default build requires a C99 compiler and development headers and libraries for X11 (including Xlib-XCB), Xext, Xi, Xft, Xrender, FreeType, fontconfig, XCB (including XCB Composite, Present and RES), and Xinerama.

```sh
make                 # build ./dwm
sudo make install    # install to $(PREFIX) (default /usr/local)
make test            # regression checks
```

On Arch, `src/PKGBUILD` can be used with `makepkg -si`.

### Intel GPU usage

An Intel GPU has no busy percentage in sysfs. Its real usage, the share of
the time its busiest engine is busy (as `intel_gpu_top` and `btop` show it),
comes from the engine busy counters of the i915 perf PMU, and opening those
takes the `CAP_PERFMON` capability. `make install`, and the Arch package
after every install or upgrade, give it to `dwmsysmon` only
(`setcap cap_perfmon=p`: permitted only, so a system that does not allow it
still runs the sampler; it makes the capability effective to open the counters
and then drops it); dwm itself stays unprivileged and only draws.
Where that fails, it prints the one step left, as root:

```sh
setcap cap_perfmon=p /usr/local/bin/dwmsysmon
```

Without it the Intel GPU is not shown; AMD GPUs need nothing.

`dwmsysmon` uses the capability only to open the counters: it does so first
thing, before it reads its arguments or connects to X, then gives up every
capability for good (it clears the effective, permitted, inheritable and
ambient sets and sets `no_new_privs`) and reads the counters through the
descriptors it keeps open. So whatever it later parses, the X server's
replies or sysfs files, runs without any privilege, and an Intel GPU that
appears later is only shown after the sampler is started again (as toggling
the section does). Opening the counters, even of a suspended GPU, and keeping
them open do not wake it or keep it awake: the kernel counts engine busy time
in software and samples only engines that are already awake.

Source: <https://github.com/DrMeosch/dwm>.

## Compositor

The slide between tags, the darkening of inactive windows and the opacity of the
bar and the window switcher need an X11 compositor. Recommended is
[picom](https://github.com/yshui/picom) 12 or later, started in place of
`xcompmgr` where your X session starts it (for example `~/.xinitrc` or
`~/.xprofile`), with this configuration in `~/.config/picom/picom.conf`:

```
backend = "xrender";
vsync = true;
use-damage = true;
```

```sh
picom &
```

`vsync` shows each picture between two refreshes of the screen, so that the
slide has no tear line. `xcompmgr` works too and looks the same, but it does not
wait for the screen, so a thin tear line can appear while a tag slides.
If your configuration turns on shadows, fading, blur or transparent inactive
windows, exclude the window classes `dwm-slide` and `dwm-dim` from them.

## Touch screen with several monitors

X spreads a touch screen over the whole desktop, so that with an external
monitor connected a touch on the laptop's panel acts somewhere else.
[`scripts/map-touchscreen.sh`](scripts/map-touchscreen.sh) ties the touch screen
to one output, when it starts and again after every change of the monitor layout
and newly appearing input device. Your layout scripts (`xrandr`, `arandr`) need
not restart it.

Find the two names, with the external monitor connected:

```sh
xinput list --short       # the touch device
xrandr --listmonitors     # the laptop panel, usually eDP-1
```

Then start the script at login, in `~/.xprofile` or `~/.xinitrc`, before the
line that starts dwm, with your names in place of these:

```sh
map-touchscreen.sh "ACME Touch Panel" eDP-1 &
```

`make install` and the Arch package put the script next to `dwm`. It needs
`bash`, `xinput`, `xrandr`, `xev` and `udevadm`; on Arch, install `xorg-xinput`,
`xorg-xrandr` and `xorg-xev` (optional dependencies of the package), on Debian
and Ubuntu `xinput`, `x11-xserver-utils` and `x11-utils`. It ends with the X
session. A device or output that is missing is reported on stderr and mapped at
the next layout or input device change. Start it once per touch device; a pen
that shows up as a separate device needs a second line.

## Theme switching

```sh
docs/dwm-dark.sh     # dark theme
docs/dwm-light.sh    # light theme
```

Both theme scripts request 90% opacity for every dwm status bar and the window
switcher through Xresources. They also darken inactive windows: by 15% in the
dark theme and 5% in the light theme.

Both scripts expect `xfconf-query`, `gsettings`, `atc`, `xrdb`, and a running dwm. The desktop steps (`xfconf-query`, `gsettings`, `atc`) are best-effort: a failing one is reported on stderr by name and the Xresources merge and `SIGUSR2` reload still run, so one failing desktop step cannot leave dwm on the old colors. The script then exits non-zero. It also sends the result with `notify-send` (optional, best-effort): a critical notification with the same failed-step text, or a low-urgency "Switched to dark/light theme" when everything worked. The merge also sets `dmenu.color0` and `dmenu.color4` to the theme's `dwm.color0` and `dwm.color4`; dmenu builds that read Xresources at launch (such as the LARBS one) pick the theme up the next time they start.

### Status bar and window switcher appearance

For manual Xresources settings, defaults, reset instructions, and compositor
requirements, see the [SIGUSR2 section of dwm(1)](src/dwm.1).

## Testing

Run `make test`. See the [regression check guide](src/tests/README.md) for dependencies, X11 coverage, and how to capture dark/light reload screenshots.

## Contributing

Every pull request needs a `## Changelog` section in its description (the template provides it) with one or two user-facing lines starting with Added, Changed, Fixed, Removed or Security, or `none` for internal-only changes. The `PR changelog` workflow fails without it; PRs from renovate, dependabot and github-actions are exempt. Pull requests from this repository's own `master` (not a fork's) run no workflows and therefore need no `## Changelog` section. There is no `CHANGELOG.md` to edit. On each push to `develop`, the `Changelog feed` workflow appends the Changelog lines of every merged PR not yet listed (with the PR and merge-commit links) as a comment on the pinned "Changelog" issue; `none` is skipped. A PR merged into `master` is listed once `master` is synced into `develop`.

## License and credits

Released under the MIT/X Consortium license; see [`LICENSE`](LICENSE) for the full list of copyright holders.

- This is a fork of [Luke Smith's build of dwm](https://github.com/LukeSmithxyz/dwm), which supplies the patch set and key bindings described in [`src/README.md`](src/README.md).
- [dwm](https://dwm.suckless.org/) is by the [suckless](https://suckless.org/) project.
- Patches used: [statuscmd](https://dwm.suckless.org/patches/statuscmd/), [status2d](https://dwm.suckless.org/patches/status2d/) (reimplemented), [xresources](https://dwm.suckless.org/patches/xresources/), [hide_vacant_tags](https://dwm.suckless.org/patches/hide_vacant_tags/), [stacker](https://dwm.suckless.org/patches/stacker/), [shiftview](https://dwm.suckless.org/patches/nextprev/), [vanitygaps](https://dwm.suckless.org/patches/vanitygaps/), [swallow](https://dwm.suckless.org/patches/swallow/), plus scratchpad, sticky, the bstack/fibonacci/deck/centered-master layouts and true fullscreen.
