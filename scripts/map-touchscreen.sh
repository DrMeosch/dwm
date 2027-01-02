#!/bin/bash
# map-touchscreen.sh <touch device name> <output>: keep the touch screen on its own panel.
# Start it once per X session, before dwm. Needs xinput, xrandr, xev and udevadm.
#
# Nothing here may make the X server ask the monitors again: X stands still meanwhile, and a
# monitor that is just being switched gives a new answer each time, which is the next event.
# So no "xev -event randr" (asks at every event), no "xinput map-to-output" and no xrandr
# without --current.
[ $# -eq 2 ] || { echo "usage: map-touchscreen.sh <touch device name> <output>" >&2; exit 1; }
dev=$1 out=$2

map() {
	local matrix
	matrix=$(xrandr --current | LC_ALL=C awk -v out="$out" '
		/^Screen / { W = $8; H = $10 + 0 }
		{ sub(/\(.*/, "") } # leaves "eDP-1 connected primary 1080x1920+0+0 left X axis "
		$1 == out && match($0, /[0-9]+x[0-9]+\+-?[0-9]+\+-?[0-9]+/) {
			split(substr($0, RSTART, RLENGTH), g, /[x+]/)
			turn = substr($0, RSTART + RLENGTH)
			w = g[1] / W; h = g[2] / H; x = g[3] / W; y = g[4] / H
			if ((turn ~ /inverted|left/) != (turn ~ /X/)) { x += w; w = -w }
			if ((turn ~ /inverted|right/) != (turn ~ /Y/)) { y += h; h = -h }
			if (turn ~ /left|right/) print 0, w, x, h, 0, y, 0, 0, 1
			else print w, 0, x, 0, h, y, 0, 0, 1
		}')
	if [ -z "$matrix" ]; then
		echo "map-touchscreen.sh: output $out is missing or off" >&2
		return
	fi
	# shellcheck disable=SC2086 # nine numbers
	xinput set-prop "$dev" "Coordinate Transformation Matrix" $matrix
}

map
# a changed layout or a (re)appearing input device: wait until it is quiet, then map again
# (xev ends with the X session, and takes the rest along)
{ udevadm monitor --udev --subsystem-match=input & xev -root -event structure; kill $!; } |
while read -r _; do
	while read -r -t 1 _; do :; done
	map
done
