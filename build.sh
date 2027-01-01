#!/bin/sh
# Builds LeonidaBuckMeLimit.asi on Linux with mingw-w64 (apt install g++-mingw-w64-x86-64-posix).
set -e
cd "$(dirname "$0")"
mkdir -p build
x86_64-w64-mingw32-g++-posix -std=c++20 -O2 -Wall -Wextra -Wno-cast-function-type -Wno-deprecated-declarations \
  -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -isystem sdk -shared -static -s src/plugin.cpp -o build/LeonidaBuckMeLimit.asi
