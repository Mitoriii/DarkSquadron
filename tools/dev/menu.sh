#!/bin/bash
# menu.sh TAG [WAIT] [KEY ...]
#
# Start the campaign as the launcher does (no mission asked for: it resumes at
# the first one not completed), wait WAIT seconds (default 40), open the F1
# menu and press each KEY (a Windows virtual-key code, e.g. 0x34 for "4", 0x28
# for down, 0x0D for Enter).
#
#   $DS_OUT/TAG_0.png      in game
#   $DS_OUT/TAG_menu.png   the menu
#   $DS_OUT/TAG_kN.png     3 seconds after the Nth key
#   $DS_OUT/TAG_end.png    50 seconds after the last key
#
# key.exe is built from key.c:  x86_64-w64-mingw32-gcc -o key.exe key.c
. "$(dirname "$0")/rig.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
[ -f "$HERE/key.exe" ] || x86_64-w64-mingw32-gcc -o "$HERE/key.exe" "$HERE/key.c" || exit 1
T=$1; WAITS=${2:-40}; shift; shift
ds_alone
Xvfb :$DS_DISPLAY -screen 0 800x600x24 >/dev/null 2>&1 & X=$!
sleep 1
cd "$DS_GAME" || exit 1
ds_env $DS_SETTINGS DS_CAMPAIGN=1 $MENU_ENV timeout -s KILL 400 "$WINE" DarkSquadron.exe > "$DS_OUT/$T.log" 2>&1 &
W=$!
sleep $WAITS
DISPLAY=:$DS_DISPLAY import -window root "$DS_OUT/${T}_0.png"
ds_env "$WINE" "$HERE/key.exe" 0x70 100 2>&1 | tail -1
sleep 2
DISPLAY=:$DS_DISPLAY import -window root "$DS_OUT/${T}_menu.png"
n=0
for k in "$@"; do
    n=$((n + 1))
    ds_env "$WINE" "$HERE/key.exe" $k 100 2>&1 | tail -1
    sleep 3
    DISPLAY=:$DS_DISPLAY import -window root "$DS_OUT/${T}_k$n.png"
done
if [ $n -gt 0 ]; then
    sleep 50
    DISPLAY=:$DS_DISPLAY import -window root "$DS_OUT/${T}_end.png"
fi
echo "level file at the end: $(cat game/startlvl.txt 2>/dev/null)"
echo "medals: $(tr '\n' '|' < game/campaign.txt 2>/dev/null)"
ds_stop
kill -KILL $W 2>/dev/null
kill $X 2>/dev/null
echo "$T done"
