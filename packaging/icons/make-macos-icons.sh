#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Makes the pictures of the macOS app's icon from opsremote.svg into
# packaging/icons/macos/: the same drawing at the size Apple's own icons have
# (824 of 1024 pixels, a light shadow below), so it is not larger than its
# neighbours in the Dock. Needs rsvg-convert and ImageMagick.
#
#   ./packaging/icons/make-macos-icons.sh
set -euo pipefail
cd "$(dirname -- "${BASH_SOURCE[0]}")"
mkdir -p macos
drawing="$(mktemp --suffix=.png)"
trap 'rm -f "${drawing}"' EXIT
for size in 16 32 64 128 256 512 1024; do
    # The drawing's square is 232 of its 256 units: this much makes it 824 of
    # 1024. Even, so that it sits on whole pixels.
    inner=$(((size * 824 * 256 / 232 + 1024) / 2048 * 2))
    rsvg-convert -w "${inner}" -h "${inner}" opsremote.svg -o "${drawing}"
    blur="$(awk -v s="${size}" 'BEGIN { print s * 10 / 1024 }')"
    magick -size "${size}x${size}" xc:none \
        \( "${drawing}" -background none -gravity center -extent "${size}x${size}" \
           -channel A -evaluate multiply 0.3 +channel -fill black -colorize 100 \
           -virtual-pixel transparent -distort SRT "0,0 1 0 0,${blur}" -blur "0x${blur}" \) -composite \
        "${drawing}" -gravity center -composite \
        -strip -define png:color-type=6 "macos/opsremote-${size}.png"
done
