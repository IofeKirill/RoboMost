#!/bin/bash
set -eu
stage=$(realpath "$1")
python3 "$(dirname "$0")/delta.py" "$stage" "${@:3}"
if [[ " $* " == *" --simulation-only "* ]]; then grep -q '"RoboMost.exe"' "$stage/delta.h" || exit 1; fi
out=$(realpath "$2")
cd "$(dirname "$0")"
x86_64-w64-mingw32-g++-posix -I"$stage" -O2 -Wall -Wextra -std=c++17 -municode -mwindows -DUNICODE -D_UNICODE -static -s main.cpp -lole32 -luuid -lcomdlg32 -lshell32 -ladvapi32 -luser32 -lbcrypt -o "$stage/update.exe"
options=()
if [[ " $* " == *" --timing "* ]]; then
    grep -q '"runtime/zmrobo/e6c/simulator.py"' "$stage/delta.h" || exit 1
    options+=(-DROBOMOST_FAST_PACK)
fi
makensis -V2 "${options[@]}" "-DOUT=$out" "-DSTAGE=$stage" update.nsi
