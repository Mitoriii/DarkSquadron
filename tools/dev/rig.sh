# Settings shared by the scripts in this folder (they source this file).
#
#   DS_GAME     the installed game: the folder that holds DarkSquadron.exe,
#               Launch.bat and (once Launch.bat has run) the game folder
#   DS_OUT      where logs and captures go (default /tmp/ds-out)
#   WINE        the Wine program (default: wine)
#   DS_DISPLAY  X display number for the virtual screen (default 186)
#
# Needs: Wine 9 or later, Xvfb, ImageMagick (import); for stall.sh the MinGW
# binutils (x86_64-w64-mingw32-nm), for hpwatch.sh gdb.
DS_GAME=${DS_GAME:?set DS_GAME to the folder that holds DarkSquadron.exe}
DS_OUT=${DS_OUT:-/tmp/ds-out}
DS_DISPLAY=${DS_DISPLAY:-186}
WINE=${WINE:-wine}
mkdir -p "$DS_OUT"
[ -f "$DS_GAME/game/default.xbe" ] || { echo "run Launch.bat once first (wine cmd /c Launch.bat): it prepares $DS_GAME/game"; exit 1; }

# What Launch.bat sets, with a 1:1 window and no sound.
DS_SETTINGS="RECOMP_GL=1 RECOMP_PB_EXEC=1 RECOMP_FB_WINDOW=1 RECOMP_WINDOW_SCALE=1 RECOMP_GUEST_CPUS=1 RECOMP_ASYNC_IO=1
  RECOMP_TITLE_KEVENTS=1 RECOMP_AC97_READY=1 RECOMP_USB=1 RECOMP_KEYBOARD=1 RECOMP_MUTE=1 RECOMP_VBLANK=paced
  RECOMP_PB_WALK=dma RECOMP_PGRAPH_TRAP=1 RECOMP_HEAP_RECLAIM=1 RECOMP_FLIP_PACING=1 DS_ASSERT_CONTINUE=1
  DS_GROUND_TEXTURE=1 DS_FAR_GROUND=1 DS_BUILDINGS_ON_GROUND=1 DS_BUILDING_COLLISION=1 DS_RESTART_ON_NEXT_LEVEL=1
  DS_CAMPAIGN_LOG=1"

# DS_SOUND=1 in the environment: with sound (Wine then needs a sound server, or it crashes at the start).
[ -z "$DS_SOUND" ] || DS_SETTINGS=${DS_SETTINGS/RECOMP_MUTE=1 /}

# A clean environment for the game: nothing of the caller's leaks into a test.
ds_env() {
    env -i HOME="$HOME" PATH="$PATH" ${WINEPREFIX:+WINEPREFIX="$WINEPREFIX"} ${XDG_RUNTIME_DIR:+XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR"} \
        WINEDEBUG=-all DISPLAY=:$DS_DISPLAY "$@"
}

# Process ids of this game folder's executable (and of no other program).
ds_pids() {
    local q
    for q in $(pgrep -f DarkSquadron); do
        grep -q "$DS_GAME/DarkSquadron.exe" /proc/$q/maps 2>/dev/null && echo $q
    done
}

ds_stop() {
    local q
    for q in $(ds_pids); do kill -KILL $q 2>/dev/null; done
}

# One test at a time. A test that ends stops every game started from this
# folder, so a second test started before the first is over loses its game in
# mid-flight: its log just stops, which looks like a freeze and is not one.
# Scripts that start the game call this first.
ds_alone() {
    local lock=${TMPDIR:-/tmp}/ds-test.lock p
    p=$(cat "$lock" 2>/dev/null)
    if [ -n "$p" ] && [ "$p" != "$$" ] && kill -0 "$p" 2>/dev/null; then
        echo "another test (process $p) is still running: wait for it to end"; exit 1
    fi
    if [ -n "$(ds_pids)" ]; then
        echo "a game from $DS_GAME is still running: wait for it to end"; exit 1
    fi
    echo $$ > "$lock"
    trap 'rm -f "$lock"' EXIT
}
