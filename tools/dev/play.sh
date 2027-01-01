#!/bin/bash
# play.sh TAG MISSION SECS [NAME=value ...]
#
# Play one campaign mission (1 to 7) for SECS seconds on a virtual screen, with
# the launcher's settings, and follow the game when it starts over (a mission
# that ends starts the next one). A capture is taken every 5 seconds.
#
#   $DS_OUT/TAG.log      the game's log ([CAMPAIGN] lines tell the story)
#   $DS_OUT/TAG_<s>.png  the captures
#
# Useful settings to add:
#   DS_TEST_BOT=mission   a test pilot flies the mission ([BOT] lines in the log)
#   RECOMP_GL_NODRAW=1    no drawing: the game logic alone, as fast as it goes
#   DS_TEST_KILL="type,first,every,count"   destroy objects of a type on a timetable
#   DS_TEST_DIE="t1,t2"   destroy the player's craft at these times
# See docs/MISSIONS.md for the rest. Never run two at once: they share the
# Wine prefix and the game folder.
. "$(dirname "$0")/rig.sh"
T=$1; M=$2; S=$3; shift 3
ds_alone
Xvfb :$DS_DISPLAY -screen 0 800x600x24 >/dev/null 2>&1 & X=$!
sleep 1
cd "$DS_GAME" || exit 1
rm -f "$DS_OUT/${T}"_*.png
ds_env $DS_SETTINGS DS_CAMPAIGN=1 DS_MISSION=$((M - 1)) "$@" \
    timeout -s KILL $((S + 10)) "$WINE" DarkSquadron.exe > "$DS_OUT/$T.log" 2>&1 &
W=$!
for i in $(seq 5 5 $S); do
    sleep 5
    DISPLAY=:$DS_DISPLAY import -window root "$DS_OUT/${T}_$i.png" 2>/dev/null
done
ds_stop
kill -KILL $W 2>/dev/null
kill $X 2>/dev/null
grep -a "^\[CAMPAIGN\] \(mission\|MISSION\|phase\)" "$DS_OUT/$T.log" | cut -c1-110
echo "$T done"
