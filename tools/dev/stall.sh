#!/bin/bash
# stall.sh TAG MISSION SECS [NAME=value ...]
#
# play.sh with the test pilot and the game's freeze watchdog set to HANG_SECS
# seconds (default 15; use 90 when the game draws: a drawn space battle is
# slow on a software renderer). If the game stops drawing for that long it
# writes where every one of its threads is into its log; this prints that
# report with the names of the functions (needs x86_64-w64-mingw32-nm).
. "$(dirname "$0")/rig.sh"
HERE=$(dirname "$0")
T=$1; M=$2; S=$3; shift 3
bash "$HERE/play.sh" $T $M $S DS_TEST_BOT=mission DS_WATCHDOG_SECS=${HANG_SECS:-15} "$@"
if grep -aq '^\[WATCHDOG\] the game has drawn no frame' "$DS_OUT/$T.log"; then
    x86_64-w64-mingw32-nm "$DS_GAME/DarkSquadron.exe" | grep -i " t " > "$DS_OUT/nm.txt"
    python3 "$HERE/sym.py" "$DS_OUT/nm.txt" "$DS_OUT/$T.log"
else
    echo "$T: no freeze"
fi
