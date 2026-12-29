#!/bin/sh
set -eu
cd "$(dirname "$0")"
ndk=${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}
toolchain="$ndk/build/cmake/android.toolchain.cmake"
if [ ! -f "$toolchain" ]; then
    echo "Set ANDROID_NDK_HOME to your Android NDK directory (tested with r27d)." >&2
    exit 1
fi
build=${RDDRAGON_BUILD_DIR:-build}
cmake -S . -B "$build" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$toolchain" -DANDROID_ABI=x86_64 \
    -DANDROID_PLATFORM=android-24 -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build "$build"
cmake --install "$build" --prefix "$build/release" --strip
mkdir -p mods
tmp=$(mktemp mods/.rddragon-XXXXXX)
trap 'rm -f -- "$tmp"' EXIT
cp "$build/release/mods/libRdDragon.so" "$tmp"
chmod 755 "$tmp"
mv -f "$tmp" mods/libRdDragon.so
