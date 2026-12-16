#!/usr/bin/env bash
# The public certificate is only for delivery of this pair of builds.
set -euo pipefail
images=(dist/RoboMost-1.0.1-macOS-*.dmg)
test "${#images[@]}" -eq 1
image="${images[0]}"
test -s "$image"
shasum -a 256 "$image"
mkdir sealed
"${OPENSSL:-openssl}" cms -encrypt -binary -aes-256-gcm -outform DER \
    -in "$image" -out "sealed/${image##*/}.cms" \
    -recip scripts/ci/macos-recipient.pem -keyopt rsa_padding_mode:oaep -keyopt rsa_oaep_md:sha256
test -s "sealed/${image##*/}.cms"
