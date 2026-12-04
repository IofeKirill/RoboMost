#!/usr/bin/env bash
set -euo pipefail

channel="${ROBOMOST_RELEASE_CHANNEL:-alpha}"
case "$channel" in
    alpha|beta) ;;
    *) echo "Unsupported release channel: $channel" >&2; exit 1 ;;
esac

node_version=24.11.1
case "$TARGET_ARCH" in
    arm64)
        node_arch=arm64
        node_sha256=b05aa3a66efe680023f930bd5af3fdbbd542794da5644ca2ad711d68cbd4dc35
        ;;
    x86_64)
        node_arch=x64
        node_sha256=096081b6d6fcdd3f5ba0f5f1d44a47e83037ad2e78eada26671c252fe64dd111
        ;;
    *)
        echo "Unsupported macOS architecture: $TARGET_ARCH" >&2
        exit 1
        ;;
esac

version="$(/usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' \
    build-macos/RoboMost.app/Contents/Info.plist)"
test -n "$version"

dependencies="$(mktemp -d "${RUNNER_TEMP:-/tmp}/robomost-macos.XXXXXX")"
trap 'rm -rf "$dependencies"' EXIT

node="node-v$node_version-darwin-$node_arch"
curl --fail --silent --show-error --location --retry 3 \
    "https://nodejs.org/dist/v$node_version/$node.tar.gz" \
    --output "$dependencies/$node.tar.gz"
(
    cd "$dependencies"
    printf '%s  %s\n' "$node_sha256" "$node.tar.gz" | shasum -c -a 256
    tar -xzf "$node.tar.gz"
)

python3 -m pip install --only-binary=:all: uv==0.9.9
export UV_PYTHON_INSTALL_DIR="$dependencies/pythons"
portable_python=3.12.12
uv python install --no-bin "$portable_python"
python_executable="$(uv python find --managed-python "$portable_python")"
python_root="$(dirname "$(dirname "$python_executable")")"

"$python_executable" -m pip install --disable-pip-version-check --only-binary=:all: \
    --target "$dependencies/python-packages" bleak==3.0.2 pyserial==3.5
"$python_executable" -m pip install --disable-pip-version-check --only-binary=:all: \
    --target "$dependencies/spike-compilers" mpy-cross-v5==1.1.2 mpy-cross-v6==1.1.2
cp runtime/zmrobo/python/licenses/pyserial-3.5-LICENSE.txt "$dependencies/python-packages/"

qt_licenses="$dependencies/qt-licenses"
mkdir "$qt_licenses"
for license in LGPL-3.0-only GPL-2.0-only GPL-3.0-only; do
    curl --fail --silent --show-error --location --retry 3 \
        "https://raw.githubusercontent.com/qt/qtbase/v$QT_VERSION/LICENSES/$license.txt" \
        --output "$qt_licenses/$license.txt"
done
printf 'Qt %s sources: https://download.qt.io/archive/qt/6.8/%s/submodules/\n' \
    "$QT_VERSION" "$QT_VERSION" > "$qt_licenses/SOURCES.txt"

python3 scripts/ci/prepare-macos-arduino.py --arch "$TARGET_ARCH" --target "$dependencies/arduino-sdk" --check-compile
bash scripts/ci/build-macos-nxt.sh "$dependencies/toolchains"
bash scripts/ci/build-macos-desktop.sh "$dependencies/toolchains"
bash scripts/ci/stage-macos-ev3.sh "$dependencies/toolchains"

mkdir -p dist
python3 scripts/package-macos.py \
    --build build-macos \
    --channel "$channel" \
    --qt "$QT_ROOT_DIR" --qt-licenses "$qt_licenses" \
    --node "$dependencies/$node" --python "$python_root" \
    --python-packages "$dependencies/python-packages" \
    --spike-compilers "$dependencies/spike-compilers" \
    --arduino-sdk "$dependencies/arduino-sdk" \
    --toolchains "$dependencies/toolchains" \
    --output "dist/RoboMost-$version-$channel-macOS-$TARGET_ARCH.dmg"
