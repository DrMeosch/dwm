#!/bin/sh
# Regression check for scripts/map-touchscreen.sh, with stubs for xinput, xev and udevadm.
set -eu

script=$1/scripts/map-touchscreen.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM

# xinput logs its arguments and fails, as for a device or output that is not there
cat >"$tmp/xinput" <<'STUB'
#!/bin/sh
echo "$*" >>"$STUB_DIR/xinput.log"
exit 1
STUB
# two bursts of events, then the X session ends
cat >"$tmp/xev" <<'STUB'
#!/bin/sh
printf 'RRScreenChangeNotify event\n  more of it\n'
sleep 2
printf 'RRNotify event\n  more of it\n'
sleep 2
STUB
cat >"$tmp/udevadm" <<'STUB'
#!/bin/sh
echo $$ >"$STUB_DIR/udevadm.pid"
exec sleep 60
STUB
chmod +x "$tmp/xinput" "$tmp/xev" "$tmp/udevadm"

fail() { echo "map-touchscreen check: $1" >&2; exit 1; }

# the exit status is the one of the last xinput, so only a timeout counts
status=0
STUB_DIR=$tmp PATH="$tmp:$PATH" timeout 20 bash "$script" 'ACME Touch Panel' eDP-1 || status=$?
[ "$status" != 124 ] || fail "did not end with the X session"
want='map-to-output ACME Touch Panel eDP-1'
[ "$(cat "$tmp/xinput.log")" = "$(printf '%s\n%s\n%s' "$want" "$want" "$want")" ] ||
	fail "expected one mapping at start and one per burst, got: $(cat "$tmp/xinput.log")"
! kill -0 "$(cat "$tmp/udevadm.pid")" 2>/dev/null || fail "udevadm was left running"

rm "$tmp/xinput.log"
if STUB_DIR=$tmp PATH="$tmp:$PATH" bash "$script" eDP-1 2>"$tmp/err"; then fail "accepted one argument"; fi
grep -q '^usage:' "$tmp/err" && [ ! -e "$tmp/xinput.log" ] || fail "no usage message for one argument"
