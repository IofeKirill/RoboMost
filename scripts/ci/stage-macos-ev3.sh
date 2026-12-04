#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 ]]; then
    echo "Usage: $0 TOOLCHAINS_DIRECTORY" >&2
    exit 2
fi

mkdir -p "$1"
toolchains="$(cd "$1" && pwd)"
source_root="$(cd "$(dirname "$0")/../.." && pwd)"
work="$(mktemp -d "${RUNNER_TEMP:-/tmp}/robomost-ev3.XXXXXX")"
trap 'rm -rf "$work"' EXIT

fetch() {
    local url="$1" archive="$2" hash="$3"
    curl --fail --silent --show-error --location --retry 3 "$url" --output "$archive"
    printf '%s  %s\n' "$hash" "$archive" | shasum -c -a 256
}

fetch https://github.com/c4ev3/C4EV3.Toolchain/releases/download/2018-05-15/c4ev3-gcc-2018-05-15.macOS.tar.gz \
    "$work/ev3.tar.gz" 786a0feafb5aaeaf07c6ab5b49d35ec6a22aebd7201f31d1cfb9f3cc70044b22
fetch https://github.com/Kitware/CMake/releases/download/v3.31.6/cmake-3.31.6-macos-universal.tar.gz \
    "$work/cmake.tar.gz" 330b9514f5112e5ed4fb08b8b05803b776fd9b539a6ae12927d14dcc0ee2ba8d
fetch https://github.com/ninja-build/ninja/releases/download/v1.12.1/ninja-mac.zip \
    "$work/ninja.zip" 89a287444b5b3e98f88a945afa50ce937b8ffd1dcc59c555ad9b1baf855298c9

mkdir -p "$toolchains/ev3" "$toolchains/desktop/bin" "$toolchains/licenses"
tar -xzf "$work/ev3.tar.gz" -C "$toolchains/ev3"
tar -xzf "$work/cmake.tar.gz" -C "$work"
cmake_contents="$work/cmake-3.31.6-macos-universal/CMake.app/Contents"
mkdir -p "$toolchains/desktop/cmake/bin"
cp -p "$cmake_contents/bin/cmake" "$toolchains/desktop/cmake/bin/"
cp -R "$cmake_contents/share" "$toolchains/desktop/cmake/"
ln -sfn ../cmake/bin/cmake "$toolchains/desktop/bin/cmake"
unzip -q "$work/ninja.zip" -d "$toolchains/desktop/bin" ninja
chmod +x "$toolchains/desktop/bin/ninja"
cp -p "$cmake_contents/doc/cmake/Copyright.txt" "$toolchains/licenses/CMake-Copyright.txt"

# c4ev3's Darwin Binutils has an unused strong load command for its build host's
# GCC runtime. The pinned archive has no imports bound to that load command.
# Retarget it to the system library and re-sign the modified host executables.
obsolete=/usr/local/lib/gcc/7/libgcc_s.1.dylib
while IFS= read -r -d '' binary; do
    if [[ "$(file -b "$binary")" == Mach-O* ]] && otool -L "$binary" | grep -F "$obsolete" >/dev/null; then
        install_name_tool -change "$obsolete" /usr/lib/libSystem.B.dylib "$binary"
        codesign --force --sign - "$binary"
    fi
done < <(find "$toolchains/ev3" -type f -print0)

curl --fail --silent --show-error --location --retry 3 \
    https://raw.githubusercontent.com/ninja-build/ninja/v1.12.1/COPYING \
    --output "$toolchains/licenses/Ninja-COPYING.txt"
for notice in COPYING3 COPYING.RUNTIME; do
    curl --fail --silent --show-error --location --retry 3 \
        "https://raw.githubusercontent.com/gcc-mirror/gcc/releases/gcc-8.1.0/$notice" \
        --output "$toolchains/licenses/GCC-$notice.txt"
done
curl --fail --silent --show-error --location --retry 3 \
    https://raw.githubusercontent.com/bminor/glibc/glibc-2.8/COPYING.LIB \
    --output "$toolchains/licenses/GLIBC-LGPL-2.1.txt"
cat > "$toolchains/licenses/EV3-SOURCES.txt" <<'NOTICE'
c4ev3 Darwin ARMv5TE/Linux GCC 8.1.0, GNU Binutils 2.30, and glibc 2.8.
Original Darwin binary toolchain and upstream build references:
  https://github.com/c4ev3/C4EV3.Toolchain/releases/tag/2018-05-15
  https://github.com/c4ev3/C4EV3.Toolchain
Corresponding upstream source distributions and licensing files:
  https://ftp.gnu.org/gnu/gcc/gcc-8.1.0/
  https://ftp.gnu.org/gnu/binutils/binutils-2.30.tar.xz
  https://ftp.gnu.org/gnu/glibc/glibc-2.8.tar.gz
The Darwin binaries' unused build-host library load command is removed by
scripts/ci/stage-macos-ev3.sh. Target libraries and source are not modified.
On Apple Silicon, the Intel Darwin compiler and Binutils require Rosetta 2.
CMake 3.31.6 source and licenses: https://github.com/Kitware/CMake/releases/tag/v3.31.6
Ninja 1.12.1 source: https://github.com/ninja-build/ninja/releases/tag/v1.12.1
NOTICE

cmake_bin="$toolchains/desktop/bin/cmake"
ninja="$toolchains/desktop/bin/ninja"
arm="$toolchains/ev3/bin/arm-c4ev3-linux-gnueabi"
"${arm}-gcc" --version
"${arm}-g++" --version
"$cmake_bin" --version
"$ninja" --version

# Build the actual RoboMost on-brick C/C++ runtime, not only a compiler probe.
cat > "$work/student.cpp" <<'EOF_STUDENT'
#include "ev3.h"
int main() {
    SetMotorSpeed(B, 25);
    StopAllMotors();
    return 0;
}
EOF_STUDENT
flags="-mcpu=arm926ej-s -mfloat-abi=soft"
"$cmake_bin" -S "$source_root/runtime/brick" -B "$work/build" -G Ninja \
    -DCMAKE_MAKE_PROGRAM="$ninja" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER="${arm}-gcc" -DCMAKE_CXX_COMPILER="${arm}-g++" \
    -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" \
    -DSTUDENT_SOURCE="$work/student.cpp" -DEV3STUDIO_STATIC=ON
"$cmake_bin" --build "$work/build" --parallel 2
program="$work/build/program.elf"
"${arm}-readelf" -h -A -l "$program" > "$work/elf.txt"
cat "$work/elf.txt"
grep -Eq 'Class:[[:space:]]+ELF32' "$work/elf.txt"
grep -Eq 'Machine:[[:space:]]+ARM' "$work/elf.txt"
grep -Eq 'Flags:.*Version5 EABI, soft-float ABI' "$work/elf.txt"
grep -Eq 'Tag_CPU_arch:[[:space:]]+v5T(E|EJ)?$' "$work/elf.txt"
if grep -q 'INTERP' "$work/elf.txt"; then
    echo 'The EV3 program must be statically linked.' >&2
    exit 1
fi
