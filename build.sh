#!/bin/sh
# Builds the plugin on Linux (Fedora package: mingw64-gcc).
set -e
cd "$(dirname "$0")"
mkdir -p build
x86_64-w64-mingw32-gcc -O2 -Wall -shared -static-libgcc -s -o build/dinput8.dll src/plugin.c src/overlay.c src/dinput8.def -lwinmm -lgdi32 -lole32 -lm
cp build/dinput8.dll build/RallyTogether.asi
cp RallyTogether.ini build/
echo "build/dinput8.dll (standalone proxy) and build/RallyTogether.asi (Ultimate ASI Loader) ready"
