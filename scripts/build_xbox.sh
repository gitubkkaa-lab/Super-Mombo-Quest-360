#!/bin/bash
# The Xbox 360 build (mombo.xex), with the xsdk toolchain in ~/xsdk and ~/xsdk-gcc (not part of this repository).
SRC="$(cd "$(dirname "$0")/../game" && pwd)"
B=${BUILD_DIR:-~/mombo-xbox}
[ -f "$B/build.ninja" ] || cmake -S "$SRC" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$HOME/xsdk/cmake/xsdk.cmake" \
	-DXSDK_TOOLCHAIN="$HOME/xsdk-gcc" -DCMAKE_BUILD_TYPE=Release || exit 1
cmake "$B" > /dev/null
cmake --build "$B" -j"${J:-2}"
