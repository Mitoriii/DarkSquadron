#!/bin/sh
# Dark Squadron (30 June 2004 prototype) - builds the Windows executable on Linux, from your own copy of the prototype.
#   ./install.sh "/path/to/the folder with darksquadron_prototype.xbe and data"
# Needs python3 (3.10 or later) with capstone, and the MinGW-w64 cross compiler:
#   Debian/Ubuntu: sudo apt install gcc-mingw-w64-x86-64 python3-capstone
# The result runs on Windows, or here under Wine.
exec python3 "$(dirname "$0")/install/install.py" "$@"
