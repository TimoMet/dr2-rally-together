#!/bin/sh
# Compile le plugin depuis Linux (paquet Fedora : mingw64-gcc).
set -e
cd "$(dirname "$0")"
mkdir -p build
x86_64-w64-mingw32-gcc -O2 -Wall -shared -static-libgcc -s -o build/dinput8.dll src/acat.c src/overlay.c src/dinput8.def -lwinmm -lgdi32 -lole32 -lm
cp build/dinput8.dll build/ACAT.asi
cp ACAT.ini build/
echo "build/dinput8.dll (proxy autonome) et build/ACAT.asi (Ultimate ASI Loader) prêts"
