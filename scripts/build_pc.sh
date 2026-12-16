#!/bin/bash
# The PC build (Linux/WSL): software renderer, screenshots and scripted input, for testing.
#   scripts/build_pc.sh            release build in ~/mombo-pc
#   ASAN=1 scripts/build_pc.sh     AddressSanitizer build in ~/mombo-asan (the one the bots in tools/bots run)
SRC="$(cd "$(dirname "$0")/../game" && pwd)"
if [ -n "$ASAN" ]; then
	B=${BUILD_DIR:-~/mombo-asan}
	FLAGS="-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer -O1 -g"
else
	B=${BUILD_DIR:-~/mombo-pc}
	FLAGS=""
fi
[ -f "$B/build.ninja" ] || cmake -S "$SRC" -B "$B" -G Ninja ${FLAGS:+"$FLAGS"} || exit 1
cmake "$B" > /dev/null          # new .cpp files: the sources are globbed
cmake --build "$B" -j"${J:-2}"
