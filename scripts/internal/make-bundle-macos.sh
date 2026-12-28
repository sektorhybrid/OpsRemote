#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Makes the macOS bundle from a Mac build: OUT/OpsRemote.app (the program
# with its own Qt, FreeRDP, LibVNCServer and other libraries, signed),
# OUT/data and OUT/licenses. make-package.sh puts it into the combined
# package (make-bundle-macos-remote.sh fetches it); a folder like OUT runs
# on its own too: settings/ is made beside the .app at the first start,
# outside it so its signature stays valid. Run on the Mac:
#   make-bundle-macos.sh [BUILD_DIR] [OUT] (default build/mac, dist/mac/OpsRemote)
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=lib/errors.sh
source "${PROJECT_DIR}/scripts/internal/lib/errors.sh"
# shellcheck source=lib/macos-target.sh
source "${PROJECT_DIR}/scripts/internal/lib/macos-target.sh"
# shellcheck source=lib/version.sh
source "${PROJECT_DIR}/scripts/internal/lib/version.sh"
BUILD_DIR="${1:-${PROJECT_DIR}/build/mac}"
OUT="${2:-${PROJECT_DIR}/dist/mac/OpsRemote}"
QT_PREFIX="${QT_PREFIX:-${HOME}/opsremote-qt}"
DEPS_PREFIX="${DEPS_PREFIX:-${HOME}/opsremote-deps}"

# The Dock and Finder icon. Every size has its own picture, made from the
# drawing (packaging/icons): one enlarged from 256 px was blurred.
make_icon() {
    local icons="$1" icns="$2" set size
    set="$(mktemp -d)/OpsRemote.iconset"
    mkdir -p "${set}"
    for size in 16 32 128 256 512; do
        cp "${icons}/opsremote-${size}.png" "${set}/icon_${size}x${size}.png"
        cp "${icons}/opsremote-$((size * 2)).png" "${set}/icon_${size}x${size}@2x.png"
    done
    iconutil -c icns "${set}" -o "${icns}"
    rm -rf "${set%/*}"
}

main() {
    local app="${OUT}/OpsRemote.app" version
    version="$(opsremote_version "${PROJECT_DIR}")"
    rm -rf "${OUT}"
    mkdir -p "${app}/Contents/MacOS" "${app}/Contents/Resources" "${OUT}/data"
    cp "${BUILD_DIR}/opsremote" "${app}/Contents/MacOS/OpsRemote"
    cp -R "${BUILD_DIR}/data/qtermwidget" "${BUILD_DIR}/data/color-schemes" "${BUILD_DIR}/data/icons" \
        "${BUILD_DIR}/data/Kvantum" "${BUILD_DIR}/data/opsremote.png" "${OUT}/data/"
    make_icon "${PROJECT_DIR}/packaging/icons/macos" "${app}/Contents/Resources/OpsRemote.icns"
    cat > "${app}/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key><string>OpsRemote</string>
    <key>CFBundleIdentifier</key><string>io.github.sektorhybrid.OpsRemote</string>
    <key>CFBundleName</key><string>OpsRemote</string>
    <key>CFBundleIconFile</key><string>OpsRemote</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>${version%%-*}</string>
    <key>CFBundleVersion</key><string>${version%%-*}</string>
    <key>LSMinimumSystemVersion</key><string>${MACOSX_DEPLOYMENT_TARGET}</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSPrincipalClass</key><string>NSApplication</string>
</dict>
</plist>
EOF
    # Qt and every library the program links (QTermWidget by @rpath, the
    # others by their install paths) into Contents/Frameworks, rewritten to
    # load from there; then signed (Apple Silicon refuses unsigned code, and
    # the keychain and privacy settings remember a signed app). The
    # offscreen platform too, for the test hooks (pictures, checks).
    mkdir -p "${app}/Contents/PlugIns/platforms"
    cp "${QT_PREFIX}/plugins/platforms/libqoffscreen.dylib" "${app}/Contents/PlugIns/platforms/"
    "${QT_PREFIX}/bin/macdeployqt" "${app}" -always-overwrite \
        -libpath="${BUILD_DIR}/third_party/qtermwidget" -libpath="${DEPS_PREFIX}/lib"
    # OpenSSL's legacy provider: the old algorithms Windows' password log-on
    # (NTLM, for RDP) and VNC passwords need. OpenSSL loads it by itself, so
    # macdeployqt does not see it. main() points OPENSSL_MODULES at this folder.
    local modules="${app}/Contents/MacOS/ossl-modules"
    mkdir -p "${modules}"
    cp "${DEPS_PREFIX}/lib/ossl-modules/legacy.dylib" "${modules}/"
    install_name_tool -change "${DEPS_PREFIX}/lib/libcrypto.3.dylib" \
        @executable_path/../Frameworks/libcrypto.3.dylib "${modules}/legacy.dylib"
    # With make-signing-cert-macos.sh's certificate, every build keeps one
    # identity; otherwise ad hoc (a new identity for each build).
    local identity=- keychain="${HOME}/Library/Keychains/opsremote-signing.keychain-db"
    if [[ -f "${keychain}" && -f "${HOME}/.opsremote-signing-pass" ]]; then
        security unlock-keychain -p "$(cat "${HOME}/.opsremote-signing-pass")" "${keychain}"
        identity="OpsRemote Local Signing"
    fi
    echo "    signing: ${identity/#-/ad hoc}"
    codesign --force --sign "${identity}" "${modules}/legacy.dylib"
    codesign --force --deep --sign "${identity}" "${app}"
    codesign --verify --deep --strict "${app}"
    # No symlinks: FAT32 and exFAT sticks cannot store them, Windows does not
    # unpack them, and the package is shared with both.
    if find "${app}" -type l | grep .; then
        echo "The links above would break the app on a USB stick or after unpacking on Windows." >&2
        return 1
    fi
    # Nothing may still load from this Mac's build folders.
    if find "${app}" -type f \( -name '*.dylib' -o -path '*/MacOS/*' \) -exec otool -L {} + \
        | grep -E "^[[:space:]]+(${HOME}|/usr/local/|/opt/homebrew/)"; then
        echo "Libraries above still load from outside the bundle." >&2
        return 1
    fi
    # What we compile ourselves has stack protection (CMakeLists.txt,
    # build-deps-macos.sh).
    local name bare=0
    for name in MacOS/OpsRemote Frameworks/libfreerdp3.3.dylib Frameworks/libfreerdp-client3.3.dylib \
        Frameworks/libwinpr3.3.dylib Frameworks/libvncclient.1.dylib Frameworks/libssh.4.dylib \
        Frameworks/libqtermwidget6.2.dylib Frameworks/libcrypto.3.dylib Frameworks/libssl.3.dylib; do
        if ! nm -u "${app}/Contents/${name}" | grep "___stack_chk_fail" > /dev/null; then
            echo "missing or compiled without stack protection: ${name}" >&2
            bare=1
        fi
    done
    ((bare == 0)) || return 1
    # Every file runs on the oldest macOS the app promises.
    local file needs wrong=0
    while IFS= read -r -d '' file; do
        needs="$(otool -l "${file}" | awk '$1 == "minos" { print $2; exit } $1 == "version" && old { print $2; exit } /LC_VERSION_MIN_MACOSX/ { old = 1 }')"
        if [[ "${needs}" != "${MACOSX_DEPLOYMENT_TARGET}" ]]; then
            echo "${file#"${app}/"} is built for macOS ${needs:-unknown}, not ${MACOSX_DEPLOYMENT_TARGET}" >&2
            wrong=1
        fi
    done < <(find "${app}" -type f \( -name '*.dylib' -o -path '*/MacOS/*' \) -print0)
    ((wrong == 0)) || return 1
    "${PROJECT_DIR}/scripts/internal/collect-licenses.sh" "${OUT}" macos "${QT_PREFIX}" "${DEPS_PREFIX}"
    echo "==> ${OUT} ($(du -sh "${OUT}" | cut -f1))"
}

main "$@"
