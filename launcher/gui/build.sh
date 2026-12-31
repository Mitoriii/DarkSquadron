#!/bin/sh
# Builds DarkSquadronLauncher.exe at the top of the repository (Linux, MinGW-w64):
#   sudo apt install g++-mingw-w64-x86-64 unzip curl && launcher/gui/build.sh
# Dear ImGui is downloaded once, at one fixed version.
set -e
cd "$(dirname "$0")"
top=../..; work=$top/build/launcher; v=1.92.4
sum=49687fcaa9531693f9bc3c46985b3960e58aff035ae3fc4330855a54012c8e1a
im=$work/imgui-$v
mkdir -p "$work"
if [ ! -f "$im/.checked" ]; then
  curl -fsSL -o "$work/imgui.zip" "https://github.com/ocornut/imgui/archive/refs/tags/v$v.zip"
  echo "$sum  $work/imgui.zip" | sha256sum -c -
  unzip -q -o "$work/imgui.zip" -d "$work"
  touch "$im/.checked"
fi
x=x86_64-w64-mingw32
$x-windres launcher.rc -O coff -o "$work/launcher.res"
$x-g++ -std=c++17 -O2 -s -static -mwindows -municode -Wall -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 \
  -I"$im" -I"$im/backends" -I$top/src \
  main.cpp "$im/imgui.cpp" "$im/imgui_draw.cpp" "$im/imgui_tables.cpp" "$im/imgui_widgets.cpp" \
  "$im/backends/imgui_impl_win32.cpp" "$im/backends/imgui_impl_opengl2.cpp" "$work/launcher.res" \
  -lopengl32 -lgdi32 -ldwmapi -lole32 -luuid -lshell32 -lbcrypt -limm32 -o $top/DarkSquadronLauncher.exe
ls -l $top/DarkSquadronLauncher.exe
