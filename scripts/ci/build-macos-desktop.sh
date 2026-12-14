#!/usr/bin/env bash
set -euo pipefail

case "$TARGET_ARCH" in
    arm64)
        zig_arch=aarch64
        sha256=3cc2bab367e185cdfb27501c4b30b1b0653c28d9f73df8dc91488e66ece5fa6b
        ;;
    x86_64)
        zig_arch=x86_64
        sha256=375b6909fc1495d16fc2c7db9538f707456bfc3373b14ee83fdd3e22b3d43f7f
        ;;
    *)
        echo "Unsupported macOS architecture: $TARGET_ARCH" >&2
        exit 1
        ;;
esac

version=0.15.2
archive="zig-$zig_arch-macos-$version.tar.xz"
work="$(mktemp -d "${RUNNER_TEMP:-/tmp}/robomost-desktop-compiler.XXXXXX")"
trap 'rm -rf "$work"' EXIT
curl --fail --silent --show-error --location --retry 3 \
    "https://ziglang.org/download/$version/$archive" --output "$work/$archive"
(
    cd "$work"
    printf '%s  %s\n' "$sha256" "$archive" | shasum -c -a 256
)

toolchain="$1/desktop"
mkdir -p "$toolchain/bin" "$toolchain/zig"
tar -xf "$work/$archive" --strip-components=1 -C "$toolchain/zig"
cat > "$toolchain/bin/clang++" <<WRAPPER
#!/bin/sh
# Bundled Zig $version, archive SHA-256 $sha256.
set -eu
bin=\$(CDPATH='' cd -- "\$(dirname -- "\$0")" && pwd)
exec "\$bin/../zig/zig" c++ -target $zig_arch-macos.12.0 "\$@"
WRAPPER
sed 's|/zig" c++ |/zig" cc |' "$toolchain/bin/clang++" > "$toolchain/bin/clang"
chmod 755 "$toolchain/bin/clang" "$toolchain/bin/clang++"

compiler="$toolchain/bin/clang++"
for argument in -print-prog-name=cc1plus -print-prog-name=as -print-prog-name=ld \
    -print-file-name=libstdc++.a -print-file-name=libgcc.a -print-file-name=libgcc_eh.a \
    -print-file-name=libc.a -print-file-name=libpthread.a -print-file-name=libmingw32.a \
    -print-file-name=libmingwex.a -print-file-name=libstdc++.so -print-file-name=libc.so \
    -print-file-name=libm.so -print-file-name=libws2_32.a -print-file-name=libkernel32.a \
    -print-file-name=libmsvcrt.a -print-file-name=libwinpthread.a -print-file-name=crt2.o \
    -print-file-name=crtbegin.o -print-file-name=crtend.o -print-search-dirs; do
    "$compiler" "$argument" >/dev/null
done
printf '%s\n' '#include "ev3.h"' 'int ev3_user_main() { return 0; }' > "$work/main.cpp"
export ZIG_GLOBAL_CACHE_DIR="$work/global-cache" ZIG_LOCAL_CACHE_DIR="$work/local-cache"
"$compiler" -std=c++17 -O1 -pthread -I "$PWD/runtime" "$work/main.cpp" \
    runtime/{runtime,launcher,screen,screen_api,extra_api,device_config,sensor_api}.cpp \
    -o "$work/simulation-check"
"$work/simulation-check"
