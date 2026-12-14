#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 || $(uname -s) != Darwin ]]; then
    echo "Usage on macOS: $0 TOOLCHAINS_DIRECTORY" >&2
    exit 2
fi

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
mkdir -p "$1/nxt"
payload="$(cd "$1/nxt" && pwd)"
work="$(mktemp -d "${RUNNER_TEMP:-/tmp}/robomost-nxt.XXXXXX")"
fpc_volume=""
cleanup() {
    if [[ -n "$fpc_volume" ]]; then
        hdiutil detach "$fpc_volume" >/dev/null || true
    fi
    rm -rf "$work"
}
trap cleanup EXIT

download() {
    local url="$1" checksum="$2" destination="$3"
    curl --fail --silent --show-error --location --retry 3 --max-time 180 \
        "$url" --output "$destination"
    printf '%s  %s\n' "$checksum" "$destination" | shasum -c -a 256
}

export MACOSX_DEPLOYMENT_TARGET=12.0
host_arch="$(uname -m)"
case "$host_arch" in
    arm64) fpc_binary=ppca64; fpc_cpu=aarch64 ;;
    x86_64) fpc_binary=ppcx64; fpc_cpu=x86_64 ;;
    *) echo "Unsupported macOS architecture: $host_arch" >&2; exit 2 ;;
esac

fpc_dmg=fpc-3.2.2.intelarm64-macosx.dmg
fpc_hash=05d4510c8c887e3c68de20272abf62171aa5b2ef1eba6bce25e4c0bc41ba8b7d
download "https://distfiles.macports.org/fpc/$fpc_dmg" "$fpc_hash" "$work/$fpc_dmg"
mkdir "$work/fpc-mount"
hdiutil attach -nobrowse -readonly -mountpoint "$work/fpc-mount" "$work/$fpc_dmg" >/dev/null
fpc_volume="$work/fpc-mount"
fpc_package="$(find "$fpc_volume" -name fpc-3.2.2-intelarm64-macosx.pkg -print)"
test -n "$fpc_package"
pkgutil --expand-full "$fpc_package" "$work/fpc"
hdiutil detach "$fpc_volume" >/dev/null
fpc_volume=""
fpc_root="$work/fpc/Payload/usr/local/lib/fpc/3.2.2"
fpc="$fpc_root/$fpc_binary"
test -x "$fpc"

nbc_archive="$root/runtime/nxt/nbc/nbc-1.2.1.r4.src.tgz"
printf '%s  %s\n' d74f44ae703292c925b470b5ad2c7bcb7c379e49dd8b26083748c922a18f8097 "$nbc_archive" | shasum -c -a 256
mkdir "$work/nbc"
tar -xzf "$nbc_archive" -C "$work/nbc"
(
    cd "$work/nbc/NXT"
    # Keep USB transport in its own process. This compiler needs no Fantom library.
    fpc_options=(-n -S2cdghi -dRELEASE -Fu../ -Fu. -Fu../bricktools
        "-Fu$fpc_root/units/$fpc_cpu-darwin/*" "-XR$(xcrun --show-sdk-path)" "-WM$MACOSX_DEPLOYMENT_TARGET")
    # FPC 3.2.2 emits 4-byte-aligned pointers in its packed threadvar table.
    # The current arm64 linker needs classic dyld relocations for that table.
    if [[ "$host_arch" == arm64 ]]; then
        fpc_options+=(-k-no_fixup_chains)
    fi
    "$fpc" "${fpc_options[@]}" -omkdata mkdata.dpr
    ./mkdata NBCCommon.h NBCCommonData.pas nbc_common_data
    ./mkdata NXTDefs.h NXTDefsData.pas nxt_defs_data
    ./mkdata NXCDefs.h NXCDefsData.pas nxc_defs_data
    printf "const\n DEFAULT_INCLUDE_DIR = '';\n COMPILATION_TIMESTAMP = 'RoboMost';\n" > nbc_preproc.inc
    "$fpc" "${fpc_options[@]}" -o"$payload/nbc" nbc.dpr
)
printf '#include "RoboMostNXT.h"\ntask main() {}\n' > "$work/check.nxc"
"$payload/nbc" "$work/check.nxc" "-I=$root/runtime/nxt" "-O=$work/check.rxe" -sm-
test "$(head -c 13 "$work/check.rxe")" = MindstormsNXT

usb_archive=libusb-1.0.30.tar.bz2
download "https://github.com/libusb/libusb/releases/download/v1.0.30/$usb_archive" \
    fea36f34f9156400209595e300840767ab1a385ede1dc7ee893015aea9c6dbaf "$work/$usb_archive"
tar -xjf "$work/$usb_archive" -C "$work"
usb_source="$work/libusb-1.0.30"
(
    cd "$usb_source"
    ./configure --prefix="$work/usb" --enable-shared --disable-static
    make -j 2
    make install
)
cp -L "$work/usb/lib/libusb-1.0.dylib" "$payload/libusb-1.0.dylib"
install_name_tool -id '@loader_path/libusb-1.0.dylib' "$payload/libusb-1.0.dylib"

libnxt_archive=libnxt_0.5.2.orig.tar.xz
download "https://deb.debian.org/debian/pool/main/libn/libnxt/$libnxt_archive" \
    8a3e7aea0ffe1ae2ca3b9bfd0dd31fe7d2c19623fca0f20a27df62344bd11598 "$work/$libnxt_archive"
tar -xJf "$work/$libnxt_archive" -C "$work"
if ! command -v arm-none-eabi-gcc >/dev/null; then
    if [[ "$host_arch" == x86_64 ]]; then
        # Only used to build libnxt's target helper. The cross compiler is not bundled.
        download "https://github.com/xpack-dev-tools/arm-none-eabi-gcc-xpack/releases/download/v15.2.1-1.1/xpack-arm-none-eabi-gcc-15.2.1-1.1-darwin-x64.tar.gz" \
            5be906a5194c3173e145a58048e5607ffff947773237802b93e55e23c415f1b6 "$work/gcc.tar.gz"
        mkdir "$work/gcc"
        tar -xzf "$work/gcc.tar.gz" -C "$work/gcc" --strip-components=1
        export PATH="$work/gcc/bin:$PATH"
        arm-none-eabi-gcc -dumpmachine | grep -x arm-none-eabi
    else
        HOMEBREW_NO_AUTO_UPDATE=1 brew install arm-none-eabi-gcc
    fi
fi
(
    cd "$work/libnxt-0.5.2"
    arm-none-eabi-gcc -mcpu=arm7tdmi -msoft-float -mapcs -O3 -c flash_write/flash.c -o flash.o
    arm-none-eabi-as -mcpu=arm7tdmi -mfpu=softfpa -mapcs-32 -o crt0.o flash_write/crt0.s
    arm-none-eabi-ld --gc-sections -o flash.elf crt0.o flash.o
    arm-none-eabi-objcopy -O binary flash.elf flash.bin
    python3 make_flash_header.py -o flash_routine.h flash.bin flash_routine.h.base
    xcrun clang -std=gnu11 -O2 -I "$work/usb/include/libusb-1.0" \
        cmd.c common.c error.c firmware.c flash.c lowlevel.c samba.c main_fwflash.c \
        "$payload/libusb-1.0.dylib" -o "$payload/fwflash"
)

cat > "$work/requirements-nxt.txt" <<'EOF'
nxt-python==3.5.1 --hash=sha256:8f8737e61039380b47e28b295b8bc0a01233ef2a3dad473b60e9a6e4056bf2c2
pyusb==1.3.1 --hash=sha256:bf9b754557af4717fe80c2b07cc2b923a9151f5c08d17bdb5345dac09d6a0430
EOF
python3 -m pip install --require-hashes --only-binary=:all: --no-compile \
    --target "$payload/python-packages" --requirement "$work/requirements-nxt.txt"
# Only the installed modules are used. The pip-generated console wrappers
# would keep absolute paths to this runner's Python interpreter.
rm -rf "$payload/python-packages/bin"
mkdir -p "$payload/sources" "$payload/licenses"
cp "$work/$usb_archive" "$work/$libnxt_archive" "$payload/sources/"
cp "$usb_source/COPYING" "$payload/licenses/libusb.txt"
cp "$work/libnxt-0.5.2/COPYING" "$payload/licenses/libnxt.txt"
cp "$root/runtime/nxt/nbc/LICENSE-MPL-1.1.txt" "$payload/licenses/nbc.txt"
cp "$root/runtime/nxt/macos/NeXTTool.py" "$payload/NeXTTool.py"

for executable in nbc fwflash libusb-1.0.dylib; do
    test "$(lipo -archs "$payload/$executable")" = "$host_arch"
    codesign --force --sign - "$payload/$executable"
done
"$payload/fwflash" -h >/dev/null
python3 -I -B "$payload/NeXTTool.py" --self-test
