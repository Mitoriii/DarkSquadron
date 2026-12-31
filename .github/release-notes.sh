#!/bin/sh
# The text of a release: how to install, then the first "New in trial" part of the player's README.
cd "$(dirname "$0")/.."
cat <<'T'
**To install:** unpack the zip into a folder of its own and start `DarkSquadronLauncher.exe`. It asks for your own copy of the prototype of 30 June 2004 (and, optionally, of the Trilogy build, for the Star Destroyer's bridge), then builds the game on your PC: about 20 minutes and 4 GB the first time. No game file is included.

The program is not signed, so Windows may show a warning: More info, then Run anyway.

T
tr -d '\r' < launcher/README.txt | awk '/^New in trial /{ if (n++) exit; print "## " $0; print ""; next } n'
