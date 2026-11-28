#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Makes the portable macOS folder from a Mac build: OUT/OpsRemote.app (the
# program with its own Qt, FreeRDP, LibVNCServer and Homebrew libraries,
# ad-hoc signed) and OUT/data beside it; settings/ is made there at the first
# start, outside the .app so its signature stays valid. Also licenses/,
# README.txt, SOURCES.txt, and OpsRemote-<version>-macos-<arch>.zip next to
# OUT: a zip, not a .dmg, as a disk image is read-only and the portable
# folder writes settings/ beside the .app. Run on the Mac:
#   make-bundle-macos.sh [BUILD_DIR] [OUT] (default build/mac, dist/mac/OpsRemote)
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=lib/errors.sh
source "${PROJECT_DIR}/scripts/internal/lib/errors.sh"
# shellcheck source=lib/version.sh
source "${PROJECT_DIR}/scripts/internal/lib/version.sh"
BUILD_DIR="${1:-${PROJECT_DIR}/build/mac}"
OUT="${2:-${PROJECT_DIR}/dist/mac/OpsRemote}"
QT_PREFIX="${QT_PREFIX:-${HOME}/opsremote-qt}"
DEPS_PREFIX="${DEPS_PREFIX:-${HOME}/opsremote-deps}"

# The Dock and Finder icon, from the program's PNG.
make_icon() {
    local png="$1" icns="$2" set size
    set="$(mktemp -d)/OpsRemote.iconset"
    mkdir -p "${set}"
    for size in 16 32 128 256 512; do
        sips -z "${size}" "${size}" "${png}" --out "${set}/icon_${size}x${size}.png" >/dev/null
        sips -z "$((size * 2))" "$((size * 2))" "${png}" --out "${set}/icon_${size}x${size}@2x.png" >/dev/null
    done
    iconutil -c icns "${set}" -o "${icns}"
    rm -rf "${set%/*}"
}

main() {
    local app="${OUT}/OpsRemote.app" version archive
    version="$(opsremote_version "${PROJECT_DIR}")"
    rm -rf "${OUT}"
    mkdir -p "${app}/Contents/MacOS" "${app}/Contents/Resources" "${OUT}/data"
    cp "${BUILD_DIR}/opsremote" "${app}/Contents/MacOS/OpsRemote"
    cp -R "${BUILD_DIR}/data/qtermwidget" "${BUILD_DIR}/data/color-schemes" "${BUILD_DIR}/data/icons" \
        "${BUILD_DIR}/data/Kvantum" "${BUILD_DIR}/data/opsremote.png" "${OUT}/data/"
    cp "${PROJECT_DIR}/LICENSE" "${PROJECT_DIR}/AUTHORS" "${PROJECT_DIR}/THIRD_PARTY.md" "${OUT}/"
    make_icon "${BUILD_DIR}/data/opsremote.png" "${app}/Contents/Resources/OpsRemote.icns"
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
    <key>LSMinimumSystemVersion</key><string>12.0</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSPrincipalClass</key><string>NSApplication</string>
</dict>
</plist>
EOF
    # Qt and every library the program links (QTermWidget by @rpath, the
    # others by their install paths) into Contents/Frameworks, rewritten to
    # load from there; then signed ad hoc (Apple Silicon refuses unsigned
    # code, and the keychain and privacy settings remember a signed app).
    # The offscreen platform too, for the test hooks (pictures, checks).
    mkdir -p "${app}/Contents/PlugIns/platforms"
    cp "${QT_PREFIX}/plugins/platforms/libqoffscreen.dylib" "${app}/Contents/PlugIns/platforms/"
    "${QT_PREFIX}/bin/macdeployqt" "${app}" -always-overwrite \
        -libpath="${BUILD_DIR}/third_party/qtermwidget" -libpath="${DEPS_PREFIX}/lib"
    # With make-signing-cert-macos.sh's certificate, every build keeps one
    # identity; otherwise ad hoc (a new identity for each build).
    local identity=- keychain="${HOME}/Library/Keychains/opsremote-signing.keychain-db"
    if [[ -f "${keychain}" && -f "${HOME}/.opsremote-signing-pass" ]]; then
        security unlock-keychain -p "$(cat "${HOME}/.opsremote-signing-pass")" "${keychain}"
        identity="OpsRemote Local Signing"
    fi
    echo "    signing: ${identity/#-/ad hoc}"
    codesign --force --deep --sign "${identity}" "${app}"
    codesign --verify --deep --strict "${app}"
    # Nothing may still load from this Mac's build folders.
    if otool -L "${app}/Contents/MacOS/OpsRemote" "${app}"/Contents/Frameworks/*.dylib \
        | grep -E "^[[:space:]]+(${HOME}|/usr/local/|/opt/homebrew/)"; then
        echo "Libraries above still load from outside the bundle." >&2
        return 1
    fi
    "${PROJECT_DIR}/scripts/internal/collect-licenses.sh" "${OUT}" macos "${QT_PREFIX}" "${DEPS_PREFIX}"
    write_texts "${version}"
    archive="${OUT%/*}/OpsRemote-${version}-macos-$(uname -m).zip"
    rm -f "${archive}"
    # ditto keeps the signature's extended attributes, which zip would drop.
    ditto -c -k --keepParent "${OUT}" "${archive}"
    echo "==> ${OUT} ($(du -sh "${OUT}" | cut -f1)), ${archive} ($(du -h "${archive}" | cut -f1))"
}

write_texts() {
    local version="$1" qt
    qt="$(sed -n 's/^QT_VERSION=//p' "${PROJECT_DIR}/scripts/internal/build-qt-macos.sh")"
    cat > "${OUT}/README.txt" <<EOF
OpsRemote ${version} for macOS ($(uname -m)), macOS 12 or newer

Unzip, then keep this whole folder together, somewhere you can write to:
your home folder or a USB stick (not the Desktop or Documents, which macOS
asks about first, and not a disk image, which is read-only). Start
OpsRemote.app; settings/ (sessions, preferences, known SSH hosts and the
encrypted credential vault) is made beside it, so the folder can be carried
to another Mac.

The first start: OpsRemote is not signed by an Apple developer account, so
macOS says it cannot check it. Control-click OpsRemote.app, choose Open, then
Open again (macOS 14 and newer: System Settings > Privacy & Security >
Open Anyway). Or, in Terminal, in this folder:
  xattr -dr com.apple.quarantine OpsRemote.app
Passwords saved in the macOS keychain may be asked for again after an update.

OpsRemote is free software by Thanos Athanasopoulos, under the GNU GPL
version 3 or later (LICENSE). It includes third-party components under their
own licences: see THIRD_PARTY.md and the licenses/ folder. Source code (and
where to get the source of every component): SOURCES.txt and
https://github.com/sektorhybrid/OpsRemote
It comes with ABSOLUTELY NO WARRANTY, to the extent permitted by law.
EOF
    # Where the source of everything in this package is (GPLv3 section 6).
    cat > "${OUT}/SOURCES.txt" <<EOF
Source code of OpsRemote ${version} for macOS and of everything in it

OpsRemote is under the GNU GPL version 3 or later, and some components are
under the GPL or LGPL too, so you are entitled to their complete source.

1. OpsRemote, with the modified QTermWidget and Kvantum it includes:
   https://github.com/sektorhybrid/OpsRemote (the release's tag), and the
   archive OpsRemote-${version}-source.tar.xz attached to the release on
   https://github.com/sektorhybrid/OpsRemote/releases

2. Built from source for this package: Qt ${qt} (qtbase, qtsvg,
   qtserialport, qttools) from https://download.qt.io/archive/qt/ with the
   changes in packaging/qt-linux/patches and packaging/qt-macos/patches of the
   OpsRemote source; FreeRDP and LibVNCServer (with
   packaging/libvncserver/patches), as pinned in packaging/linux/Dockerfile.

3. Taken from Homebrew (libssh, OpenSSL, libsodium, yaml-cpp, libjpeg-turbo):
   licenses/HOMEBREW-PACKAGES.txt names each one's version and source
   archive.

Written offer: for at least three years from the date you received this
package, Thanos Athanasopoulos will give anyone who asks, at no charge,
access to copy the complete corresponding source of any of the above from a
network server. Ask by opening an issue at
https://github.com/sektorhybrid/OpsRemote/issues
EOF
}

main "$@"
