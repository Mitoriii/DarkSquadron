#!/bin/bash
# pause.sh TAG MISSION WAIT [KEY ...] [NAME=value ...]
#
# Play campaign mission MISSION (1 to 8; 0 = free flight in the city), wait
# WAIT seconds, press START (the Enter key) to open the game's pause menu,
# then press each KEY (a Windows virtual-key code, e.g. 0x53 for S = stick
# down, 0x5A for Z = the A button, 0x0D for Enter = START).
#
#   $DS_OUT/TAG_0.png      in game, just before the pause
#   $DS_OUT/TAG_pause.png  the pause menu, 3 seconds after START
#   $DS_OUT/TAG_kN.png     3 seconds after the Nth key
#   $DS_OUT/TAG_end.png    20 seconds after the last key
#   $DS_OUT/TAG.log        the game's log
#
# Settings (NAME=value) go to the game, e.g. DS_TEST_KILL="70,3,1,4" to have
# the first objective of mission 1 met before the pause.
# A key is held for 150 ms; a slow machine can miss that between two frames
# (the menu then does not open): set DS_KEY_MS in the environment to hold it longer.
# DS_NO_START=1 in the environment leaves START out: the keys go to the game itself
# (0x11, Ctrl = right stick click, is the cockpit view).
# key.exe is built from key.c:  x86_64-w64-mingw32-gcc -o key.exe key.c
. "$(dirname "$0")/rig.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
[ -f "$HERE/key.exe" ] || x86_64-w64-mingw32-gcc -o "$HERE/key.exe" "$HERE/key.c" || exit 1
T=$1; M=$2; WAITS=$3; shift 3
KEYS=(); SET=()
KMS=${DS_KEY_MS:-150}
for a in "$@"; do case "$a" in *=*) SET+=("$a");; *) KEYS+=("$a");; esac; done
ds_alone
Xvfb :$DS_DISPLAY -screen 0 800x600x24 >/dev/null 2>&1 & X=$!
sleep 1
cd "$DS_GAME" || exit 1
rm -f "$DS_OUT/${T}"_*.png
if [ "$M" = 0 ]; then MODE="DS_CAMPAIGN=0"; rm -f game/startlvl.txt; else MODE="DS_CAMPAIGN=1 DS_MISSION=$((M - 1))"; fi
ds_env $DS_SETTINGS $MODE "${SET[@]}" timeout -s KILL 400 "$WINE" DarkSquadron.exe > "$DS_OUT/$T.log" 2>&1 &
W=$!
sleep $WAITS
DISPLAY=:$DS_DISPLAY import -window root "$DS_OUT/${T}_0.png"
[ -n "$DS_NO_START" ] || ds_env "$WINE" "$HERE/key.exe" 0x0D $KMS 2>&1 | tail -1
sleep 3
DISPLAY=:$DS_DISPLAY import -window root "$DS_OUT/${T}_pause.png"
n=0
for k in "${KEYS[@]}"; do
    n=$((n + 1))
    ds_env "$WINE" "$HERE/key.exe" $k $KMS 2>&1 | tail -1
    sleep 3
    DISPLAY=:$DS_DISPLAY import -window root "$DS_OUT/${T}_k$n.png"
done
if [ $n -gt 0 ]; then
    sleep ${DS_TAIL:-20}
    DISPLAY=:$DS_DISPLAY import -window root "$DS_OUT/${T}_end.png"
fi
ds_stop
kill -KILL $W 2>/dev/null
kill $X 2>/dev/null
grep -a "^\[CAMPAIGN\] \(mission\|MISSION\|phase\|pause\)" "$DS_OUT/$T.log" | cut -c1-110
echo "$T done"
