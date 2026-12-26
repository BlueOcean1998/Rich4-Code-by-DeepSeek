#!/usr/bin/env bash
# Build all targets with MSYS2 UCRT64 g++ (run inside MSYS2 bash).
set -e
export PATH=/ucrt64/bin:$PATH
cd "/d/MyProjects/AIProjects/Rich4-Code by DeepSeek"
mkdir -p build

COMMON="src/core/mkf.cpp src/core/mkf_decompress.cpp"

g++ -std=c++20 -O2 -Wall -Wextra -municode -static -static-libgcc -static-libstdc++ -o build/r4tool.exe \
    -Isrc src/tools/r4tool.cpp $COMMON src/core/flc.cpp
echo "built build/r4tool.exe"

g++ -std=c++20 -O2 -Wall -Wextra -municode -static -static-libgcc -static-libstdc++ -o build/r4extract.exe \
    -Isrc src/tools/r4extract.cpp $COMMON src/core/flc.cpp src/core/sprites.cpp -lz
echo "built build/r4extract.exe"

g++ -std=c++20 -O2 -Wall -Wextra -municode -static -static-libgcc -static-libstdc++ \
    -Isrc -I/ucrt64/include/SDL2 -o build/rich4.exe \
    src/app/main.cpp $COMMON src/core/flc.cpp src/core/sprites.cpp src/core/ground.cpp src/core/mapdata.cpp \
    src/core/assets.cpp src/core/png.cpp src/core/text.cpp src/core/audio.cpp src/core/cutscene.cpp \
    src/game/board.cpp src/game/minigame.cpp src/game/slotmachine.cpp \
    /ucrt64/lib/libSDL2.dll.a -luser32 -lgdi32 -lwinmm -lwindowscodecs -lole32 -luuid
echo "built build/rich4.exe"

cp -f /ucrt64/bin/SDL2.dll /ucrt64/bin/SDL3.dll /ucrt64/bin/libiconv-2.dll build/
echo "copied SDL2.dll SDL3.dll libiconv-2.dll"
