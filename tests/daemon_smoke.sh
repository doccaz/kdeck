#!/bin/sh
# SPDX-FileCopyrightText: 2026 Kulanzi contributors
# SPDX-License-Identifier: BSD-3-Clause
#
# Starts the real daemon (without looking for a device) on the private session bus given by
# dbus-run-session, drives it over D-Bus, and checks that SIGTERM stops it cleanly.
set -eu
DAEMON=$1
TMP=$(mktemp -d)
PID=""
cleanup() { [ -n "$PID" ] && kill "$PID" 2>/dev/null || true; rm -rf "$TMP"; }
trap cleanup EXIT

export QT_QPA_PLATFORM=offscreen QT_NO_XDG_DESKTOP_PORTAL=1 XDG_CONFIG_HOME="$TMP/cfg"
Q="qdbus6 org.kde.kulanzi /Kulanzi"
I=org.kde.kulanzi.Daemon

"$DAEMON" --no-device --config "$TMP/deck.json" >"$TMP/out.log" 2>&1 &
PID=$!

n=0
until $Q $I.Brightness >/dev/null 2>&1; do
    n=$((n + 1)); [ $n -gt 100 ] && { echo "daemon never appeared on the bus"; cat "$TMP/out.log"; exit 1; }
    sleep 0.1
done

[ "$($Q $I.Brightness)" = "86" ] || { echo "initial brightness is not 86"; exit 1; }
[ "$($Q $I.Connected)" = "false" ] || { echo "should not be connected"; exit 1; }
[ "$($Q $I.SetBrightness 40)" = "true" ] || { echo "SetBrightness failed"; exit 1; }
[ "$($Q $I.Brightness)" = "40" ] || { echo "brightness did not change"; exit 1; }
grep -q '"brightness": 40' "$TMP/deck.json" || { echo "deck.json was not written"; cat "$TMP/deck.json"; exit 1; }
if $Q $I.SetBrightness 500 >/dev/null 2>&1; then echo "SetBrightness 500 should fail"; exit 1; fi

# a second instance hands over to the first and exits by itself
if ! timeout 10 "$DAEMON" --no-device --config "$TMP/deck.json" >/dev/null 2>&1; then
    echo "second instance did not exit cleanly"; exit 1
fi
kill -0 "$PID" 2>/dev/null || { echo "first instance died when a second started"; exit 1; }

kill -TERM "$PID"
n=0
while kill -0 "$PID" 2>/dev/null; do
    n=$((n + 1)); [ $n -gt 100 ] && { echo "SIGTERM did not stop the daemon"; exit 1; }
    sleep 0.1
done
wait "$PID" && rc=0 || rc=$?
PID=""
[ "$rc" = "0" ] || { echo "daemon exited with status $rc"; exit 1; }
echo "daemon smoke test passed"
