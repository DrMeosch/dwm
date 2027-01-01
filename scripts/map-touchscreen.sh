#!/bin/bash
# map-touchscreen.sh <touch device name> <output>: keep the touch screen on its own panel.
# Start it once per X session, before dwm. Needs xinput, xev and udevadm.
[ $# -eq 2 ] || { echo "usage: map-touchscreen.sh <touch device name> <output>" >&2; exit 1; }
dev=$1 out=$2
xinput map-to-output "$dev" "$out"
# a monitor change or a (re)appearing input device: wait until it is quiet, then map again
# (xev ends with the X session, and takes the rest along)
{ udevadm monitor --udev --subsystem-match=input & xev -root -event randr; kill $!; } |
while read -r _; do
	while read -r -t 1 _; do :; done
	xinput map-to-output "$dev" "$out"
done
