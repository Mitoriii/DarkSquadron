#!/bin/sh
# pack.sh OUT.zip : what a player downloads: the committed files of the repository, with the launcher at the top.
set -e
cd "$(dirname "$0")/../.."
[ -f DarkSquadronLauncher.exe ] || launcher/gui/build.sh
out=$(realpath -m "$1"); tmp=$(mktemp -d); d="$tmp/DarkSquadron"
mkdir "$d"; git archive HEAD | tar -xf - -C "$d"
cp DarkSquadronLauncher.exe "$d/"
rm -f "$out"; (cd "$tmp" && zip -q -r -9 "$out" DarkSquadron); rm -rf "$tmp"
ls -l "$out"
