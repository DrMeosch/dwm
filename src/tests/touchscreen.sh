#!/bin/sh
# Regression check for scripts/map-touchscreen.sh: with stubs, then with the real X tools on Xvfb.
set -eu

script=$1/scripts/map-touchscreen.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM

mkdir "$tmp/bin" "$tmp/udev"

# xinput fails, as for a device that is not there
cat >"$tmp/bin/xinput" <<'STUB'
#!/bin/sh
echo "xinput $*" >>"$STUB_DIR/calls"
exit 1
STUB
cat >"$tmp/bin/xrandr" <<'STUB'
#!/bin/sh
echo "xrandr $*" >>"$STUB_DIR/calls"
cat "$STUB_DIR/layout"
STUB
# two bursts of events if asked for, then the X session ends
cat >"$tmp/bin/xev" <<'STUB'
#!/bin/sh
echo "xev $*" >>"$STUB_DIR/calls"
[ -n "${BURSTS:-}" ] || exit 0
printf 'ConfigureNotify event\n  more of it\n'
sleep 2
printf 'ConfigureNotify event\n  more of it\n'
sleep 2
STUB
cat >"$tmp/udev/udevadm" <<'STUB'
#!/bin/sh
echo $$ >"$STUB_DIR/udevadm.pid"
exec sleep 60
STUB
chmod +x "$tmp/bin/xinput" "$tmp/bin/xrandr" "$tmp/bin/xev" "$tmp/udev/udevadm"
export STUB_DIR="$tmp"

fail() { echo "map-touchscreen check: $1" >&2; exit 1; }

layout() { # the line of the panel, up to its list of rotations
	cat >"$tmp/layout" <<LAYOUT
Screen 0: minimum 320 x 200, current 3000 x 1920, maximum 16384 x 16384
eDP-10 connected 640x480+0+0 (normal left inverted right x axis y axis) 1mm x 1mm
$1 (normal left inverted right x axis y axis) 344mm x 194mm panning 3000x1920+0+0
   1920x1080     60.00*+
DP-1 connected 1920x1080+0+0 (normal left inverted right x axis y axis) 1mm x 1mm
LAYOUT
}
run() {
	: >"$tmp/calls"
	# the exit status is the one of the last xinput, so only a timeout counts
	status=0
	PATH="$tmp/bin:$tmp/udev:$PATH" timeout 20 bash "$script" 'ACME Touch Panel' eDP-1 2>"$tmp/err" || status=$?
	[ "$status" != 124 ] || fail "did not end with the X session"
}
mapped='xinput set-prop ACME Touch Panel Coordinate Transformation Matrix'

# These calls and no others: "xev -event randr", "xinput map-to-output" and xrandr without
# --current make the X server ask the monitors again, which freezes it and can go on forever.
layout 'eDP-1 connected primary 1920x1080+1080+0'
export BURSTS=1
run
unset BURSTS
{
	for _ in 1 2 3; do echo "$mapped 0.64 0 0.36 0 0.5625 0 0 0 1"; done
	echo 'xev -root -event structure'
	for _ in 1 2 3; do echo 'xrandr --current'; done
} | LC_ALL=C sort >"$tmp/want"
LC_ALL=C sort "$tmp/calls" | cmp -s - "$tmp/want" ||
	fail "expected one mapping at start and one per burst, without asking the monitors, got: $(cat "$tmp/calls")"
! kill -0 "$(cat "$tmp/udevadm.pid")" 2>/dev/null || fail "udevadm was left running"

# turned and mirrored panels: what "xinput map-to-output" sets for them
while IFS='|' read -r turn want; do
	layout "eDP-1 connected 1080x1920+1920+0 $turn"
	run
	grep -qxF "$mapped $want 0 0 1" "$tmp/calls" ||
		fail "expected '$turn' to give $want, got: $(cat "$tmp/calls")"
done <<'TURNS'
left|0 -0.36 1 1 0 0
left X axis|0 0.36 0.64 1 0 0
left Y axis|0 -0.36 1 -1 0 1
left X and Y axis|0 0.36 0.64 -1 0 1
right|0 0.36 0.64 -1 0 1
right X axis|0 -0.36 1 -1 0 1
right Y axis|0 0.36 0.64 1 0 0
right X and Y axis|0 -0.36 1 1 0 0
inverted|-0.36 0 1 0 -1 1
inverted X axis|0.36 0 0.64 0 -1 1
inverted Y axis|-0.36 0 1 0 1 0
inverted X and Y axis|0.36 0 0.64 0 1 0
X axis|-0.36 0 1 0 1 0
Y axis|0.36 0 0.64 0 -1 1
X and Y axis|-0.36 0 1 0 -1 1
TURNS

# a panel that is off keeps its mapping, and the script says so
layout 'eDP-1 connected'
run
! grep -q '^xinput' "$tmp/calls" || fail "mapped to an output that is off"
grep -q 'output eDP-1 is missing or off' "$tmp/err" || fail "said nothing about the output that is off"

: >"$tmp/calls"
if PATH="$tmp/bin:$tmp/udev:$PATH" bash "$script" eDP-1 2>"$tmp/err"; then fail "accepted one argument"; fi
grep -q '^usage:' "$tmp/err" && [ ! -s "$tmp/calls" ] || fail "no usage message for one argument"

# The real xev must report a new layout, and the real xrandr and xinput must fit the script.
# The mouse of Xvfb stands in for the touch screen.
for tool in Xvfb xinput xev xrandr; do
	command -v "$tool" >/dev/null 2>&1 || {
		echo "map-touchscreen check with the real X tools skipped; $tool is unavailable"
		exit 0
	}
done
# the time limits end both even if a check fails
timeout 60 Xvfb -displayfd 3 -nolisten tcp -noreset -screen 0 1200x800x24 \
	>"$tmp/xvfb.log" 2>&1 3>"$tmp/display" &
server_pid=$!
for _ in $(seq 50); do
	[ ! -s "$tmp/display" ] || break
	sleep 0.1
done
[ -s "$tmp/display" ] || fail "Xvfb did not start: $(cat "$tmp/xvfb.log")"
DISPLAY=:$(cat "$tmp/display")
export DISPLAY
xrandr --newmode small 36 600 620 680 760 400 401 404 420
xrandr --addmode screen small
expect() { # the first six numbers of the matrix, which must come within 5 seconds
	for _ in $(seq 50); do
		got=$(xinput list-props 'Xvfb mouse' | sed -n 's/.*Coordinate Transformation Matrix.*:[[:space:]]*//p')
		[ "$got" != "$1, 0.000000, 0.000000, 1.000000" ] || return 0
		sleep 0.1
	done
	kill "$server_pid"
	fail "expected $1 with the real X tools, got $got: $(cat "$tmp/real.log")"
}
xrandr --fb 1200x800 --output screen --mode small
PATH="$tmp/udev:$PATH" timeout 60 bash "$script" 'Xvfb mouse' screen >"$tmp/real.log" 2>&1 &
script_pid=$!
expect '0.500000, 0.000000, 0.000000, 0.000000, 0.500000, 0.000000'
sleep 1 # xev is listening by now
xrandr --fb 800x500
expect '0.750000, 0.000000, 0.000000, 0.000000, 0.800000, 0.000000'
kill "$server_pid"
wait "$server_pid" || :
status=0
wait "$script_pid" || status=$?
[ "$status" != 124 ] || fail "did not end with the real X session"
