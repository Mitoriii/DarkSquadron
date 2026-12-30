#!/bin/bash
# title.sh TAG [KEY ...] [NAME=value ...]
#
# Start the game on its main menu and press each KEY (a Windows virtual-key
# code: 0x28 down, 0x26 up, 0x0D Enter, 0x1B Escape), one a second.
#
#   $DS_OUT/TAG_0.png    the menu, 4 seconds after the start
#   $DS_OUT/TAG_kN.png   1 second after the Nth key
#   $DS_OUT/TAG_end.png  DS_TAIL seconds (3) after the last key
#   $DS_OUT/TAG.log      the game's log
# A key is held 100 ms: enough for the menu, not always for the game (DS_KEY_MS=600).
. "$(dirname "$0")/rig.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
[ -f "$HERE/key.exe" ] || x86_64-w64-mingw32-gcc -o "$HERE/key.exe" "$HERE/key.c" || exit 1
T=$1; shift
KEYS=(); SET=()
for a in "$@"; do case "$a" in *=*) SET+=("$a");; *) KEYS+=("$a");; esac; done
ds_alone
Xvfb :$DS_DISPLAY -screen 0 1400x1040x24 >/dev/null 2>&1 & X=$!
sleep 1
cd "$DS_GAME" || exit 1
shot() { DISPLAY=:$DS_DISPLAY import -window root "$DS_OUT/${T}_$1.png"; }
ds_env $DS_SETTINGS RECOMP_WINDOW_SCALE=2 DS_MENU=1 DS_CAMPAIGN=1 "${SET[@]}" timeout -s KILL 300 "$WINE" DarkSquadron.exe > "$DS_OUT/$T.log" 2>&1 &
W=$!
sleep 4; shot 0; n=0
for k in "${KEYS[@]}"; do
    n=$((n + 1))
    ds_env "$WINE" "$HERE/key.exe" $k ${DS_KEY_MS:-100} 2>&1 | tail -1
    sleep 1; shot k$n
done
sleep ${DS_TAIL:-3}; shot end
echo "running at the end: $(ds_pids | wc -l)"
ds_stop
kill -KILL $W 2>/dev/null
kill $X 2>/dev/null
grep -a "^\[MENU\]\|^\[CAMPAIGN\] \(starting\|mission\)\|CRASH\]" "$DS_OUT/$T.log" | cut -c1-140
echo "$T done"
