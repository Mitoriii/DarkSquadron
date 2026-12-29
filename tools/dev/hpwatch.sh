#!/bin/bash
# hpwatch.sh TAG MISSION SECS [NAME=value ...]
#
# Play a mission and let gdb report every write to the hit points of the
# player's craft: which code takes them away, how often. This is how the
# player's own damage path was found (it is not the one the other objects use).
. "$(dirname "$0")/rig.sh"
HERE=$(dirname "$0")
T=$1; M=$2; S=$3; shift 3
bash "$HERE/play.sh" $T $M $S DS_HPLOG=1 "$@" > "$DS_OUT/$T.play" 2>&1 &
for i in $(seq 1 60); do
    sleep 1
    A=$(grep -a "^\[HPADDR\]" "$DS_OUT/$T.log" 2>/dev/null | tail -1 | awk '{print $2}')
    [ -n "$A" ] && break
done
[ -z "$A" ] && { echo "the game never printed the address"; wait; exit 1; }
P=$(ds_pids | tail -1)
[ -z "$P" ] && { echo "no game process"; wait; exit 1; }
echo "hit points at $A, process $P"
cat > "$DS_OUT/$T.gdb" <<EOG
set pagination off
set confirm off
handle SIGUSR1 nostop noprint pass
handle SIGSEGV nostop noprint pass
handle SIGTRAP nostop noprint pass
watch *(int*)0x$A
commands
silent
printf "WATCH pc=%p value=%d rsp=%p\n", \$pc, *(int*)0x$A, \$rsp
continue
end
continue
EOG
timeout -s INT $((S - 20)) gdb -p $P -batch -x "$DS_OUT/$T.gdb" > "$DS_OUT/$T.gdbout" 2>&1
wait
grep -a "^WATCH" "$DS_OUT/$T.gdbout" | sort | uniq -c | sort -rn | head -20
