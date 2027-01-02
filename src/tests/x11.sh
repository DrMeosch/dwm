#!/bin/sh
set -eu

root=$1
cc=${CC:-cc}
missing_deps=
# Window-state fixtures in x11.c; DWM_X11_STATE_FIXTURE runs only the named one.
state_fixtures='fullscreen-properties titles focus-hints size-hints fullscreen
fullscreen-state-preservation initial-fullscreen-exit fullscreen-message-formats
active-window-messages urgency-lifecycle'
state_fixture=${DWM_X11_STATE_FIXTURE:-}
if [ -n "$state_fixture" ]; then
	case " $(echo $state_fixtures) " in
	*" $state_fixture "*) ;;
	*) printf 'Unknown X11 state fixture: %s\n' "$state_fixture" >&2; exit 1 ;;
	esac
fi

# Pin a UTF-8 locale: the title checks render UTF-8 _NET_WM_NAME text, which
# dwm only decodes in one. Without any, those checks are skipped, not failed.
utf8_locale=
for locale in C.UTF-8 C.utf8 en_US.UTF-8 en_US.utf8 \
	$(locale -a 2>/dev/null | grep -i 'utf-*8$' || true); do
	if [ "$(LC_ALL=$locale locale charmap 2>/dev/null)" = UTF-8 ]; then
		utf8_locale=$locale
		break
	fi
done
if [ -n "$utf8_locale" ]; then
	export LC_ALL="$utf8_locale"
else
	printf '%s\n' 'X11 UTF-8 title checks will be skipped; no UTF-8 locale is available'
fi

if ! command -v Xvfb >/dev/null 2>&1; then missing_deps="$missing_deps Xvfb"; fi
if ! command -v xdpyinfo >/dev/null 2>&1; then missing_deps="$missing_deps xdpyinfo"; fi
if ! command -v xrdb >/dev/null 2>&1; then missing_deps="$missing_deps xrdb"; fi
if ! command -v pkg-config >/dev/null 2>&1; then
	missing_deps="$missing_deps pkg-config"
fi
if [ -n "$missing_deps" ]; then
	if [ -n "${DWM_X11_CAPTURE_DIR:-}" ]; then
		printf 'X11 workflow cannot run; missing:%s\n' "$missing_deps"
		exit 1
	fi
	printf 'X11 integration checks skipped; missing:%s\n' "$missing_deps"
	exit 0
fi

input_available=1
if ! pkg-config --exists xtst; then
	input_available=0
	printf '%s\n' 'X11 input regression check skipped; XTEST development files are unavailable'
fi

tmp=$(mktemp -d)
server_pid=
dwm_pid=
transient_pid=
capture_pid=
fake_pid=
cleanup() {
	if [ -n "$fake_pid" ]; then kill -TERM "$fake_pid" 2>/dev/null || true; fi
	if [ -n "$capture_pid" ]; then kill -TERM "$capture_pid" 2>/dev/null || true; fi
	if [ -n "$transient_pid" ]; then kill -TERM "$transient_pid" 2>/dev/null || true; fi
	if [ -n "$dwm_pid" ]; then kill -TERM "$dwm_pid" 2>/dev/null || true; fi
	if [ -n "$server_pid" ]; then kill -TERM "$server_pid" 2>/dev/null || true; fi
	# the samplers the test dwm started, including one a failed check left stopped
	sampler=$(readlink -f "$tmp/dwmsysmon")
	for proc in /proc/[0-9]*; do
		[ "$(readlink "$proc/exe" 2>/dev/null)" = "$sampler" ] && kill -KILL "${proc#/proc/}" 2>/dev/null
	done
	rm -rf "$tmp"
}
trap cleanup EXIT HUP INT TERM

flags=$(pkg-config --cflags x11 xext xi xft fontconfig x11-xcb xcb xcb-composite xcb-present xcb-res xinerama xrender)
libs=$(pkg-config --libs x11 xext xi xft fontconfig x11-xcb xcb xcb-composite xcb-present xcb-res xinerama xrender)
# build_dwm <dwm.c> <output>: config.h is taken from the directory of dwm.c
build_dwm() {
	$cc -std=c99 -pedantic -Wall -Wextra -Wno-unused-function \
		-Wno-deprecated-declarations -DDWM_TEST -I"$root/src" \
		-D_DEFAULT_SOURCE -D_BSD_SOURCE -D_XOPEN_SOURCE=700L -DXINERAMA \
		-DVERSION=\"6.5\" $flags "$1" "$root/src/drw.c" \
		"$root/src/borderwidth.c" "$root/src/selborder.c" \
		"$root/src/sigusr2.c" "$root/src/sysmon.c" "$root/src/util.c" \
		$libs -lm -o "$2"
}
build_dwm "$root/src/dwm.c" "$tmp/dwm"
$cc -std=c99 -pedantic -Wall -Wextra -Wno-unused-function \
	-Wno-unused-parameter -Wno-sign-compare \
	-Wno-deprecated-declarations -DDWM_TEST -I"$root/src" \
	-D_DEFAULT_SOURCE -D_BSD_SOURCE -D_XOPEN_SOURCE=700L -DXINERAMA \
	-DVERSION=\"6.5\" $flags "$root/src/tests/eventloop.c" "$root/src/drw.c" \
	"$root/src/borderwidth.c" "$root/src/selborder.c" \
	"$root/src/sigusr2.c" "$root/src/sysmon.c" "$root/src/util.c" \
	$libs -lm -o "$tmp/eventloop"
$cc -std=c99 -pedantic -Wall -Wextra $flags "$root/src/tests/x11.c" \
	$libs -o "$tmp/x11"
$cc -std=c99 -pedantic -Wall -Wextra -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=700L \
	-DSYSMON_STAT_PATH=\"$tmp/sysmon/stat\" -DSYSMON_SYS_PATH=\"$tmp/sysmon/sys\" \
	$flags "$root/src/dwmsysmon.c" "$root/src/sensors.c" "$root/src/sysmon.c" \
	-lX11 -o "$tmp/dwmsysmon"
sysmon_flags=
sysmon_libs=
if [ "$input_available" -eq 1 ]; then
	sysmon_flags="-DHAVE_XTEST $(pkg-config --cflags xtst)"
	sysmon_libs=$(pkg-config --libs xtst)
fi
$cc -std=c99 -pedantic -Wall -Wextra -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=700L \
	$flags $sysmon_flags "$root/src/tests/sysmon-x11.c" $libs $sysmon_libs \
	-o "$tmp/sysmon-x11"
if [ "$input_available" -eq 1 ]; then
	input_flags=$(pkg-config --cflags xtst)
	input_libs=$(pkg-config --libs xtst)
	$cc -std=c99 -pedantic -Wall -Wextra $flags $input_flags \
		"$root/src/tests/input.c" $libs $input_libs -o "$tmp/input"
	$cc -std=c99 -pedantic -Wall -Wextra $flags $input_flags \
		"$root/src/tests/statusclick.c" $libs $input_libs -o "$tmp/statusclick"
	$cc -std=c99 -pedantic -Wall -Wextra $flags $input_flags \
		"$root/src/tests/robustness.c" $libs $input_libs -o "$tmp/robustness"
	$cc -std=c99 -pedantic -Wall -Wextra -Wno-unused-function \
		-Wno-deprecated-declarations -DDWM_TEST -I"$root/src" \
		-D_DEFAULT_SOURCE -D_BSD_SOURCE -D_XOPEN_SOURCE=700L -DXINERAMA \
		-DVERSION=\"6.5\" $flags $input_flags "$root/src/tests/slide.c" "$root/src/drw.c" \
		"$root/src/borderwidth.c" "$root/src/selborder.c" \
		"$root/src/sigusr2.c" "$root/src/sysmon.c" "$root/src/util.c" \
		$libs $input_libs -lm -o "$tmp/slide"
fi
$cc -std=c99 -pedantic -Wall -Wextra $flags "$root/src/tests/dim.c" \
	$libs -o "$tmp/dim"
$cc -std=c99 -pedantic -Wall -Wextra $flags "$root/src/transient.c" \
	$libs -o "$tmp/transient"
if [ -n "${DWM_X11_CAPTURE_DIR:-}" ]; then
	command -v python3 >/dev/null 2>&1 || {
		printf '%s\n' 'X11 screenshot capture requires python3'
		exit 1
	}
	mkdir -p "$DWM_X11_CAPTURE_DIR"
fi
$cc -std=c99 -pedantic -Wall -Wextra -D_DEFAULT_SOURCE \
	"$root/src/tests/x11-capture.c" $libs -o "$tmp/x11-capture"

# Let Xvfb pick a free display and report it on fd 3, so a stale or concurrent
# server is never mistaken for this one.
# Its exit status does not count, as Xvfb 26.1 crashes on exit with two screens; a
# server that died before fails the kill.
start_xvfb() {
	: >"$tmp/display"
	Xvfb -displayfd 3 -nolisten tcp -noreset "$@" \
		>"$tmp/xvfb.log" 2>&1 3>"$tmp/display" &
	server_pid=$!
	for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
		if [ -s "$tmp/display" ] || ! kill -0 "$server_pid" 2>/dev/null; then break; fi
		sleep 0.1
	done
	if [ ! -s "$tmp/display" ] || ! kill -0 "$server_pid" 2>/dev/null; then
		cat "$tmp/xvfb.log" >&2
		printf '%s\n' 'X11 test server did not start'
		exit 1
	fi
	read -r number <"$tmp/display"
	export DISPLAY=:$number
	xdpyinfo >/dev/null 2>&1
	kill -0 "$server_pid"
}

# dwm starts the sampler that reads fixtures, never an installed dwmsysmon.
mkdir "$tmp/bin"
ln -s "$tmp/dwmsysmon" "$tmp/bin/dwmsysmon"
# A failed scratchpad lookup must never launch the configured terminal.
ln -s /bin/true "$tmp/bin/st"
if [ "$input_available" -eq 1 ] && [ -z "$state_fixture" ]; then
	# Xvfb overlaps these heads at (0,0); different sizes keep both in dwm.
	start_xvfb +xinerama -screen 0 1000x750x24 -screen 1 800x600x24
	xrdb -load <<'XRESOURCES'
dwm.color0: #102030
dwm.color4: #d0c0a0
dwm.showsysmon: 0
dwm.smartgaps: 0
dwm.switcherfgcolor: #fedcba
dwm.switcherbgcolor: #563412
dwm.switcheropacity: 100
XRESOURCES
	PATH=$tmp/bin:$PATH "$tmp/dwm" >"$tmp/dwm-switcher.log" 2>&1 &
	dwm_pid=$!
	if ! "$tmp/input" switcher-appearance "$dwm_pid" || ! "$tmp/input" switcher; then
		cat "$tmp/dwm-switcher.log" >&2
		exit 1
	fi
	kill -TERM "$dwm_pid"
	wait "$dwm_pid"
	dwm_pid=
	kill -TERM "$server_pid"
	wait "$server_pid" || :
	server_pid=

	# Requests, key sequences and monitor changes that once crashed dwm: a fresh
	# dwm for each. The terminal is a stub that logs its PID and session.
	mkdir "$tmp/robustbin"
	ln -s /bin/true "$tmp/robustbin/dwmsysmon"
	printf '#!/bin/sh\nread -r _ _ _ _ _ sid _ </proc/$$/stat\necho "$$ $sid" >"$DWM_SPAWN_LOG"\n' \
		>"$tmp/robustbin/st"
	chmod +x "$tmp/robustbin/st"
	export DWM_SPAWN_LOG="$tmp/spawn.log"
	run_robustness() {
		PATH=$tmp/robustbin:$PATH "$tmp/dwm" >"$tmp/dwm-robust.log" 2>&1 &
		dwm_pid=$!
		if ! "$tmp/robustness" "$1"; then
			cat "$tmp/dwm-robust.log" >&2
			printf 'X11 robustness checks failed: %s\n' "$1" >&2
			exit 1
		fi
		kill -TERM "$dwm_pid"
		wait "$dwm_pid"
		dwm_pid=
	}
	start_xvfb +xinerama -screen 0 1000x750x24 -screen 1 800x600x24
	for fixture in size-hints sticky-release sticky-monitor swallow-list scratchpad-tags \
		fullscreen-monitor fullscreen-other-tag protocol-messages spawn-session; do
		run_robustness "$fixture"
	done
	kill -TERM "$server_pid"
	wait "$server_pid" || :
	server_pid=
	# RandR monitors, unlike Xvfb's heads, sit side by side and can be removed.
	if command -v xrandr >/dev/null 2>&1; then
		for fixture in unplug-sticky unplug-swallowed; do
			start_xvfb -screen 0 1200x800x24
			xrandr --setmonitor A 600/150x800/200+0+0 screen
			xrandr --setmonitor B 600/150x800/200+600+0 none
			run_robustness "$fixture"
			kill -TERM "$server_pid"
			wait "$server_pid" || :
			server_pid=
		done
	else
		printf '%s\n' 'X11 monitor removal checks skipped; xrandr is unavailable'
	fi
	unset DWM_SPAWN_LOG
	printf '%s\n' 'X11 robustness checks passed'

	if command -v xrandr >/dev/null 2>&1; then
		start_xvfb -screen 0 1200x800x24
		# taking the screen's output replaces its own monitor, which leaves two
		xrandr --setmonitor A 600/150x800/200+0+0 screen
		xrandr --setmonitor B 600/150x800/200+600+0 none
		PATH=$tmp/bin:$PATH "$tmp/dwm" >"$tmp/dwm-dim.log" 2>&1 &
		dwm_pid=$!
		if ! "$tmp/dim" "$dwm_pid"; then
			cat "$tmp/dwm-dim.log" >&2
			exit 1
		fi
		kill -TERM "$dwm_pid"
		wait "$dwm_pid"
		dwm_pid=
		kill -TERM "$server_pid"
		wait "$server_pid" || :
		server_pid=

		for mode in model keys; do
			start_xvfb -screen 0 1200x800x24
			xrandr --setmonitor A 600/150x800/200+0+0 screen
			xrandr --setmonitor B 600/150x800/200+600+0 none
			if [ "$mode" = model ]; then
				PATH=$tmp/bin:$PATH "$tmp/slide" model
			else
				PATH=$tmp/bin:$PATH "$tmp/dwm" >"$tmp/dwm-slide.log" 2>&1 &
				dwm_pid=$!
				if ! "$tmp/slide" "$dwm_pid"; then
					cat "$tmp/dwm-slide.log" >&2
					exit 1
				fi
				kill -TERM "$dwm_pid"
				wait "$dwm_pid"
				dwm_pid=
			fi
			kill -TERM "$server_pid"
			wait "$server_pid" || :
			server_pid=
		done
	else
		printf '%s\n' 'X11 dimming and slide checks skipped; xrandr is unavailable'
	fi

	# Three monitors, one below another, where Super+h/l takes the pointer along.
	if command -v xrandr >/dev/null 2>&1; then
		start_xvfb -screen 0 1200x900x24
		xrandr --setmonitor A 600/150x400/100+0+0 screen
		xrandr --setmonitor B 600/150x400/100+600+0 none
		xrandr --setmonitor C 600/150x500/125+0+400 none
		PATH=$tmp/bin:$PATH "$tmp/dwm" >"$tmp/dwm-pointer.log" 2>&1 &
		dwm_pid=$!
		if ! "$tmp/input" pointer; then
			cat "$tmp/dwm-pointer.log" >&2
			exit 1
		fi
		kill -TERM "$dwm_pid"
		wait "$dwm_pid"
		dwm_pid=
		kill -TERM "$server_pid"
		wait "$server_pid" || :
		server_pid=
	else
		printf '%s\n' 'X11 pointer monitor switch checks skipped; xrandr is unavailable'
	fi

	# A config.h that restores Ctrl+Tab must switch with it and leave Ctrl+Esc
	# to applications.
	mkdir "$tmp/tab-config"
	cp "$root"/src/*.c "$root"/src/*.h "$tmp/tab-config/"
	sed 's/^static const KeySym switcherkey = XK_Escape;$/static const KeySym switcherkey = XK_Tab;/' \
		"$root/src/config.h" >"$tmp/tab-config/config.h"
	if ! grep -q '^static const KeySym switcherkey = XK_Tab;$' "$tmp/tab-config/config.h"; then
		printf '%s\n' 'could not configure the Ctrl+Tab switcher build'
		exit 1
	fi
	build_dwm "$tmp/tab-config/dwm.c" "$tmp/dwm-tab"
	start_xvfb -screen 0 1000x750x24
	printf 'dwm.showsysmon: 0\n' | xrdb -load
	PATH=$tmp/bin:$PATH "$tmp/dwm-tab" >"$tmp/dwm-tab.log" 2>&1 &
	dwm_pid=$!
	if ! "$tmp/input" switcher-key Tab; then
		cat "$tmp/dwm-tab.log" >&2
		exit 1
	fi
	kill -TERM "$dwm_pid"
	wait "$dwm_pid"
	dwm_pid=
	kill -TERM "$server_pid"
	wait "$server_pid" || :
	server_pid=
fi

# The size of the monitor that Xvfb 26.1 reports whatever the screen size is.
start_xvfb -screen 0 1280x1024x24
printf 'dwm.borderpx: 1\ndwm.selbordercolor: #ffb86c\n' | xrdb -merge
if [ -n "${DWM_X11_CAPTURE_DIR:-}" ]; then
	"$tmp/x11-capture" root '#282a36'
fi

"$tmp/eventloop"

PATH=$tmp/bin:$PATH "$tmp/dwm" >"$tmp/dwm.log" 2>&1 &
dwm_pid=$!
sleep 0.2
# run_state_fixture <name>: a failure is recorded so the later checks still run
state_failed=
run_state_fixture() {
	if [ "$1" = titles ] && [ -z "$utf8_locale" ]; then
		printf '%s\n' 'X11 title checks skipped; no UTF-8 locale is available'
	elif ! "$tmp/x11" "$1"; then
		state_failed="$state_failed $1"
	fi
}
# Isolated reproductions still use production code, with autostart disabled.
if [ -n "$state_fixture" ]; then
	run_state_fixture "$state_fixture"
	[ -z "$state_failed" ] || exit 1
	exit 0
fi
# These fixtures clean up their clients, so one failing does not affect the rest.
for fixture in $state_fixtures; do
	run_state_fixture "$fixture"
done
if [ "$input_available" -eq 1 ]; then
	"$tmp/input"
	# dwm finds dwmblocks with pidof; never signal a real one
	if ! command -v pidof >/dev/null 2>&1; then
		printf '%s\n' 'status click regression checks skipped; pidof is unavailable'
	elif pidof dwmblocks >/dev/null 2>&1; then
		printf '%s\n' 'status click regression checks skipped; a real dwmblocks is running'
	else
		mkdir "$tmp/fake"
		cp "$tmp/statusclick" "$tmp/fake/dwmblocks"
		"$tmp/fake/dwmblocks" fake "$tmp/dwmblocks.log" &
		fake_pid=$!
		for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
			if [ -s "$tmp/dwmblocks.log" ]; then break; fi
			sleep 0.05
		done
		"$tmp/statusclick" "$tmp/dwmblocks.log"
		kill -TERM "$fake_pid" 2>/dev/null || true
		fake_pid=
	fi
fi
"$tmp/x11" unmanage
"$tmp/transient" >"$tmp/transient.log" 2>&1 &
transient_pid=$!
"$tmp/x11"
# a format-8 _NET_WM_STATE or _NET_CLIENT_INFO is never read as 32-bit data, nor past its end
"$tmp/x11" atom-format
# negative size hints and a sizeless root ConfigureNotify must not break dwm
"$tmp/x11" malformed-geometry
kill -0 "$dwm_pid"

window_file=$tmp/issue10-window.id
"$tmp/x11-capture" client "$window_file" >"$tmp/capture-client.log" 2>&1 &
capture_pid=$!
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
	if [ -s "$window_file" ]; then break; fi
	sleep 0.05
done
if [ ! -s "$window_file" ]; then
	cat "$tmp/capture-client.log" >&2
	printf '%s\n' 'X11 reload client did not start'
	exit 1
fi
read -r window_id tagged_window_id < "$window_file"
wait_for_border() {
	expected=$1
	expected_width=$2
	for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
		if "$tmp/x11-capture" check "$window_id" "$expected" "$expected_width" \
			"$tagged_window_id" >"$tmp/border-check.log" 2>&1; then
			cat "$tmp/border-check.log"
			return 0
		fi
		sleep 0.05
	done
	cat "$tmp/border-check.log" >&2
	return 1
}
wait_for_border '#ffb86c' 1
if [ -n "${DWM_X11_CAPTURE_DIR:-}" ]; then
	"$tmp/x11-capture" capture "$tmp/dark.ppm"
	python3 "$root/src/tests/ppm-to-png.py" "$tmp/dark.ppm" \
		"$DWM_X11_CAPTURE_DIR/dark.png"
fi

printf 'dwm.borderpx: 2\ndwm.selbordercolor: #000000\n' | xrdb -merge
kill -USR2 "$dwm_pid"
wait_for_border '#000000' 2
kill -0 "$dwm_pid"
if [ -n "${DWM_X11_CAPTURE_DIR:-}" ]; then
	"$tmp/x11-capture" root '#f0f1f6'
	"$tmp/x11-capture" capture "$tmp/light.ppm"
	python3 "$root/src/tests/ppm-to-png.py" "$tmp/light.ppm" \
		"$DWM_X11_CAPTURE_DIR/light.png"
fi

printf 'dwm.borderpx: invalid\ndwm.selbordercolor: #000000\n' | xrdb -load
kill -USR2 "$dwm_pid"
wait_for_border '#000000' 2

printf 'dwm.borderpx: 1\ndwm.selbordercolor: #000000\n' | xrdb -load
kill -USR2 "$dwm_pid"
wait_for_border '#000000' 1

printf 'dwm.color8: 1\ndwm.selbordercolor: #000000\n' | xrdb -load
kill -USR2 "$dwm_pid"
wait_for_border '#000000' 2

# status2d palette entries follow Xresources on reload; a malformed one keeps its default
"$tmp/x11" bar-color '#50fa7b' 16
"$tmp/x11" bar-color '#f1fa8c' 16
printf 'dwm.color2: #3060ff\ndwm.color3: bogus\n' | xrdb -load
kill -USR2 "$dwm_pid"
"$tmp/x11" bar-color '#3060ff' 16
"$tmp/x11" bar-color '#50fa7b' 0
"$tmp/x11" bar-color '#f1fa8c' 16
printf 'dwm.borderpx: 1\n' | xrdb -load
kill -USR2 "$dwm_pid"
"$tmp/x11" bar-color '#50fa7b' 16
# The system monitor section: values, garbage, stale data and a hung or broken
# sampler must leave dwm responsive. The sampler reads a fixture, never /proc/stat.
mkdir "$tmp/sysmon"
"$tmp/sysmon-x11" "$dwm_pid" "$tmp/dwmsysmon" "$tmp/sysmon" "$tmp/bin/dwmsysmon"
kill -0 "$dwm_pid"
# docs/dwm-{light,dark}.sh must still switch dwm when every desktop step fails,
# and must report the result with notify-send. The stubs log their arguments;
# pkill only ever signals the test dwm, never a real one, and notify-send never
# reaches a real notification daemon.
stubs=$tmp/stubs
mkdir "$stubs"
for tool in xfconf-query gsettings atc; do
	printf '#!/bin/sh\necho "%s $*" >>"$STUB_LOG"\nexit "${STUB_EXIT:-3}"\n' "$tool" >"$stubs/$tool"
	chmod +x "$stubs/$tool"
done
printf '#!/bin/sh\n[ "$*" = "-USR2 -x dwm" ] || exit 2\nkill -USR2 "$STUB_DWM_PID"\n' >"$stubs/pkill"
printf '#!/bin/sh\nfor arg; do printf "%%s\\n" "$arg"; done >"$STUB_NOTIFY"\nexit "${STUB_NOTIFY_EXIT:-0}"\n' >"$stubs/notify-send"
chmod +x "$stubs/pkill" "$stubs/notify-send"
theme_fail() {
	printf '%s\n' "$@" >&2
	exit 1
}
# run_theme <light|dark> <desktop step exit> <notify-send exit>
run_theme() {
	: >"$tmp/stub.log"
	rm -f "$tmp/notify.args"
	# Replace any values left by the previous theme so both scripts must set both hints.
	printf '%s\n' 'dwm.baropacity: 75' 'dwm.switcheropacity: 75' | xrdb -merge
	rc=0
	STUB_LOG=$tmp/stub.log STUB_NOTIFY=$tmp/notify.args STUB_DWM_PID=$dwm_pid \
		STUB_EXIT=$2 STUB_NOTIFY_EXIT=$3 PATH=$stubs:$PATH \
		bash "$root/docs/dwm-$1.sh" 2>"$tmp/theme.err" || rc=$?
	for step in xfconf-query gsettings atc; do
		grep -q "^$step " "$tmp/stub.log" || theme_fail "dwm-$1.sh did not run $step"
	done
	[ -s "$tmp/notify.args" ] || theme_fail "dwm-$1.sh sent no notification"
	for surface in bar switcher; do
		got=$(xrdb -query | sed -n "s/^dwm\\.${surface}opacity:[[:space:]]*//p")
		[ "$got" = 90 ] || theme_fail "dwm-$1.sh set ${surface} opacity to '$got' instead of 90"
	done
	case $1 in dark) want=15 ;; *) want=5 ;; esac
	got=$(xrdb -query | sed -n "s/^dwm\\.inactivedim:[[:space:]]*//p")
	[ "$got" = "$want" ] || theme_fail "dwm-$1.sh set inactivedim to '$got' instead of $want"
	# dmenu reads dmenu.color0/4 from Xresources at launch, so the merge must
	# carry the same palette as dwm.color0/4
	for n in 0 4; do
		want=$(xrdb -query | sed -n "s/^dwm\\.color$n:[[:space:]]*//p")
		got=$(xrdb -query | sed -n "s/^dmenu\\.color$n:[[:space:]]*//p")
		[ -n "$want" ] && [ "$got" = "$want" ] ||
			theme_fail "dwm-$1.sh left dmenu.color$n '$got' instead of dwm.color$n '$want'"
	done
}
# every desktop step fails: stderr and the critical notification name all three
failed_report="dwm-%s: xfconf-query failed (exit 3)
dwm-%s: gsettings failed (exit 3)
dwm-%s: atc failed (exit 3)"
for notify_exit in 0 1; do
	for theme in light dark; do
		run_theme "$theme" 3 "$notify_exit"
		[ "$rc" -ne 0 ] || theme_fail "dwm-$theme.sh exited 0 although its desktop steps failed"
		expected=$(printf "$failed_report" "$theme" "$theme" "$theme")
		[ "$(cat "$tmp/theme.err")" = "$expected" ] ||
			theme_fail "dwm-$theme.sh stderr is not the three failed steps:" "$(cat "$tmp/theme.err")"
		[ "$(cat "$tmp/notify.args")" = "-u
critical
dwm theme
$expected" ] ||
			theme_fail "dwm-$theme.sh did not send the critical notification:" "$(cat "$tmp/notify.args")"
		# a notify-send that fails changes neither the status nor the reload
		if [ "$theme" = light ]; then
			wait_for_border '#b84f7b' 2
			"$tmp/x11" bar-background '#f6e8ee'
		else
			wait_for_border '#b84f7b' 1
			"$tmp/x11" bar-background '#282a36'
		fi
	done
done
# every step succeeds: quiet stderr, exit 0 and a low-urgency notification
for theme in dark light; do
	run_theme "$theme" 0 0
	[ "$rc" -eq 0 ] || theme_fail "dwm-$theme.sh failed although every step succeeded"
	[ ! -s "$tmp/theme.err" ] || theme_fail "dwm-$theme.sh wrote to stderr:" "$(cat "$tmp/theme.err")"
	[ "$(cat "$tmp/notify.args")" = "-u
low
dwm theme
Switched to $theme theme" ] ||
		theme_fail "dwm-$theme.sh did not send the low-urgency notification:" "$(cat "$tmp/notify.args")"
done
wait_for_border '#b84f7b' 2
"$tmp/x11" bar-background '#f6e8ee'
kill -0 "$dwm_pid"

# one sampler per display, and none left behind when dwm goes away
sh "$root/src/tests/sysmon-lifecycle.sh" "$root" "$tmp/dwm"

if [ -n "$state_failed" ]; then
	printf 'X11 window-state fixtures failed:%s\n' "$state_failed" >&2
	exit 1
fi
printf '%s\n' 'X11 integration checks passed'
