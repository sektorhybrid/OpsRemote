#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Assembles the combined Linux + Windows + macOS package, dist/OpsRemote/,
# from the single-platform bundles built by make-bundle-docker.sh,
# make-bundle-windows-docker.sh and make-bundle-macos-remote.sh. All share
# one settings/ folder, so the same sessions, vault, and preferences work on
# each OS.
#
# Each platform's program is stored as compressed/<platform>.tar.zst plus
# compressed/<platform>.id (part of the archive's hash). The launchers
# (OpsRemote, OpsRemote.exe; the scripts in legacy/ are fallbacks) extract it
# once into runtime/<platform>-<id>/ and reuse that copy until the archive
# changes; settings/ and data/ always stay outside. macOS's OpsRemote.app is
# stored as it is (macOS checks an app's signature where it lies, and runs it
# from Finder without a launcher); the folder holding it is its home.
# --uncompressed keeps
# plain <platform>/ folders instead (quicker while developing); the launchers
# handle both layouts.
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=lib/errors.sh
source "${PROJECT_DIR}/scripts/internal/lib/errors.sh"
DIST_DIR="${DIST_DIR:-${PROJECT_DIR}/dist}"
# The platform bundles and tools the package is assembled from.
STAGE_DIR="${STAGE_DIR:-${PROJECT_DIR}/build/stage}"
PACKAGE_NAME="OpsRemote"
PACKAGE="${DIST_DIR}/${PACKAGE_NAME}"
LINUX_BUNDLE="${STAGE_DIR}/OpsRemote-linux-x86_64"
WINDOWS_BUNDLE="${STAGE_DIR}/OpsRemote-windows-x86_64"
MACOS_BUNDLE="$(find "${STAGE_DIR}" -maxdepth 1 -type d -name 'OpsRemote-macos-*' 2>/dev/null | sort | tail -n 1)"
STATE_FILES=(sessions.yaml settings.yaml credentials.vault known_hosts color-schemes)
# User state kept from an earlier package, next to settings/.
KEPT_FOLDERS=(settings backups)

make_archive=1
compress=1
for argument in "$@"; do
    case "${argument}" in
        --no-archive) make_archive=0 ;;
        --uncompressed) compress=0 ;;
        *) echo "Usage: $0 [--no-archive] [--uncompressed]" >&2; exit 2 ;;
    esac
done

platforms=()
[[ -x "${LINUX_BUNDLE}/opsremote" ]] && platforms+=(linux)
[[ -f "${WINDOWS_BUNDLE}/OpsRemote.exe" ]] && platforms+=(windows)
[[ -n "${MACOS_BUNDLE}" && -d "${MACOS_BUNDLE}/OpsRemote.app" ]] && platforms+=(macos)
if (( ${#platforms[@]} == 0 )); then
    echo "No platform bundle found in ${STAGE_DIR}; build one first." >&2
    exit 1
fi
if (( compress )) && ! command -v zstd > /dev/null; then
    echo "zstd is needed to compress the package (or use --uncompressed)." >&2
    exit 1
fi

echo "==> Assembling ${PACKAGE} (${platforms[*]})"
# Keep the shared user state (and the unpacked runtimes, which are reused
# when unchanged) from an earlier package.
# Not on_exit_remove: after a failure it still holds the user's settings.
saved_state="$(mktemp -d "${DIST_DIR}/.state.XXXXXX")"
for item in "${KEPT_FOLDERS[@]}" runtime; do
    [[ -d "${PACKAGE}/${item}" ]] && mv "${PACKAGE}/${item}" "${saved_state}/${item}"
done
rm -rf "${PACKAGE}"
mkdir -p "${PACKAGE}"
for item in "${KEPT_FOLDERS[@]}" runtime; do
    [[ -d "${saved_state}/${item}" ]] && mv "${saved_state}/${item}" "${PACKAGE}/${item}"
done
rmdir "${saved_state}"
if [[ ! -d "${PACKAGE}/settings" ]]; then
    # First package: start from the Linux bundle's state, then the Windows
    # bundle's for anything missing; host keys trusted on either are merged.
    mkdir -p "${PACKAGE}/settings"
    for bundle in "${LINUX_BUNDLE}" "${WINDOWS_BUNDLE}"; do
        for item in "${STATE_FILES[@]}"; do
            [[ -e "${bundle}/settings/${item}" && ! -e "${PACKAGE}/settings/${item}" ]] \
                && cp -rp "${bundle}/settings/${item}" "${PACKAGE}/settings/"
        done
        if [[ -f "${bundle}/settings/known_hosts" ]]; then
            while IFS= read -r line; do
                grep -qxF -- "${line}" "${PACKAGE}/settings/known_hosts" \
                    || printf '%s\n' "${line}" >> "${PACKAGE}/settings/known_hosts"
            done < <(tr -d '\r' < "${bundle}/settings/known_hosts")
        fi
    done
    [[ -f "${PACKAGE}/settings/known_hosts" ]] && chmod 0600 "${PACKAGE}/settings/known_hosts"
    [[ -f "${PACKAGE}/settings/credentials.vault" ]] && chmod 0600 "${PACKAGE}/settings/credentials.vault"
fi

# Shared resources; all bundles ship the same data/.
source_data="${LINUX_BUNDLE}/data"
[[ -d "${source_data}" ]] || source_data="${WINDOWS_BUNDLE}/data"
cp -r "${source_data}" "${PACKAGE}/data"

# Licences: OpsRemote's own, and each platform's bundled components (their
# licence texts also travel inside the program archives).
for file in LICENSE AUTHORS THIRD_PARTY.md; do
    install -m 0644 "${PROJECT_DIR}/${file}" "${PACKAGE}/${file}"
done

add_platform() {
    local platform="$1" bundle="$2" tool="$3"
    local staging="${DIST_DIR}/.package-${platform}"
    rm -rf "${staging}"
    mkdir -p "${staging}"
    (cd "${bundle}" && tar --exclude=./data --exclude=./settings -cf - .) | tar -C "${staging}" -xf -
    if [[ -d "${bundle}/licenses" ]]; then
        mkdir -p "${PACKAGE}/licenses"
        cp -r "${bundle}/licenses" "${PACKAGE}/licenses/${platform}"
    fi
    if (( ! compress )); then
        mv "${staging}" "${PACKAGE}/${platform}"
        return
    fi
    if [[ ! -x "${STAGE_DIR}/tools/${tool}" ]]; then
        echo "Missing ${STAGE_DIR}/tools/${tool}; rebuild the ${platform} bundle with Docker." >&2
        exit 1
    fi
    echo "==> Compressing ${platform}"
    # Sorted and owner-neutral, so the same files give the same archive (and
    # the same .id, which keeps an unpacked copy valid).
    mkdir -p "${PACKAGE}/compressed"
    tar -C "${staging}" --sort=name --owner=0 --group=0 --numeric-owner --mtime=@0 -cf - . \
        | zstd -q -19 -T0 -o "${PACKAGE}/compressed/${platform}.tar.zst"
    sha256sum "${PACKAGE}/compressed/${platform}.tar.zst" | cut -c1-16 \
        > "${PACKAGE}/compressed/${platform}.id"
    install -D -m 0755 "${STAGE_DIR}/tools/${tool}" "${PACKAGE}/tools/${tool}"
    rm -rf "${staging}"
}

if [[ " ${platforms[*]} " == *" macos "* ]]; then
    # cp -a: the frameworks' symlinks, which its signature covers.
    cp -a "${MACOS_BUNDLE}/OpsRemote.app" "${PACKAGE}/OpsRemote.app"
    mkdir -p "${PACKAGE}/licenses"
    cp -r "${MACOS_BUNDLE}/licenses" "${PACKAGE}/licenses/${MACOS_BUNDLE##*/OpsRemote-}"
fi

if [[ " ${platforms[*]} " == *" linux "* ]]; then
    add_platform linux-x86_64 "${LINUX_BUNDLE}" zstd-linux-x86_64
    install -D -m 0755 "${PROJECT_DIR}/packaging/launchers/OpsRemote.sh" \
        "${PACKAGE}/legacy/OpsRemote.sh"
    # The native launcher (the script above is its fallback).
    if [[ -x "${STAGE_DIR}/tools/launcher-linux-x86_64" ]]; then
        install -m 0755 "${STAGE_DIR}/tools/launcher-linux-x86_64" "${PACKAGE}/OpsRemote"
    fi
fi

if [[ " ${platforms[*]} " == *" windows "* ]]; then
    add_platform windows-x86_64 "${WINDOWS_BUNDLE}" zstd-windows-x86_64.exe
    mkdir -p "${PACKAGE}/legacy"
    sed 's/$/\r/' "${PROJECT_DIR}/packaging/launchers/OpsRemote.bat" \
        > "${PACKAGE}/legacy/OpsRemote.bat"
    # The native launcher (the batch file above is its fallback).
    if [[ -f "${STAGE_DIR}/tools/launcher-windows-x86_64.exe" ]]; then
        install -m 0755 "${STAGE_DIR}/tools/launcher-windows-x86_64.exe" "${PACKAGE}/OpsRemote.exe"
    fi
fi

sed 's/$/\r/' > "${PACKAGE}/README.txt" <<EOF
OpsRemote for Linux, Windows and macOS (Intel), all x86_64

Start it from this folder, without installation or administrator rights:
  Linux:    OpsRemote
  Windows:  OpsRemote.exe
  macOS:    OpsRemote.app (Intel)
(The scripts in the legacy folder do the same on Linux and Windows; they are
kept as fallbacks.)

All systems share the settings/ folder (sessions, preferences, known SSH
hosts, and the encrypted credential vault), so the whole folder can be
carried on a USB stick and used on each of them. data/ holds shared
resources (color schemes, icon themes, keyboard layouts).

On macOS, keep the folder where it can be written to and where macOS does
not ask first: for example a folder of your own, ~/Applications/OpsRemote,
or a USB stick, not Desktop, Documents or Downloads. OpsRemote is not
signed by an Apple developer account, so the first start of a download
says macOS cannot check it: Control-click OpsRemote.app, choose Open, then
Open again (macOS 14 and newer: System Settings > Privacy & Security >
Open Anyway), or run in Terminal, in this folder:
  xattr -dr com.apple.quarantine OpsRemote.app

The Linux and Windows programs are stored in the compressed folder. Each
start unpacks them into the runtime folder here, which takes a few seconds,
and closing OpsRemote removes them again; Preferences > Data & backup can
keep them for faster starts. Keep this folder writable.

OpsRemote is free software by Thanos Athanasopoulos, under the GNU GPL
version 3 or later (LICENSE). It includes third-party components under their
own licences: see THIRD_PARTY.md and the licenses/ folder. Source code (and
where to get the source of every component): SOURCES.txt and
https://github.com/sektorhybrid/OpsRemote
It comes with ABSOLUTELY NO WARRANTY, to the extent permitted by law.

Included: ${platforms[*]}
  Linux:    glibc 2.34 or newer, an X11 or Wayland desktop
  Windows:  64-bit Windows 10 version 1809 or newer, or Windows 11
  macOS:    macOS 12 or newer on a Mac with an Intel processor (Apple
            silicon only through Rosetta 2, not tested yet)
EOF

# Where the source of everything in this package is (GPLv3 section 6).
# shellcheck source=lib/version.sh
source "${PROJECT_DIR}/scripts/internal/lib/version.sh"
version="$(opsremote_version "${PROJECT_DIR}")"
sed 's/$/\r/' > "${PACKAGE}/SOURCES.txt" <<SOURCES
Source code of OpsRemote ${version} and of everything in this package

OpsRemote is under the GNU GPL version 3 or later, and some components are
under the GPL or LGPL too, so you are entitled to their complete source.

1. OpsRemote, with the modified QTermWidget and Kvantum it includes:
   https://github.com/sektorhybrid/OpsRemote (the release's tag), and the
   archive OpsRemote-${version}-source.tar.xz attached to the release on
   https://github.com/sektorhybrid/OpsRemote/releases

2. Libraries built from source for this package (FreeRDP, LibVNCServer,
   zstd, and on Windows libssh and utf8proc): their exact upstream archives
   are in the "upstream" folder of that same source archive. On macOS, Qt
   is built from source too: its archives from https://download.qt.io/archive/qt/
   (version and checksums in scripts/internal/build-qt-macos.sh), with the
   changes in packaging/qt-linux/patches and packaging/qt-macos/patches.

3. Libraries taken from Linux distributions (Qt, OpenSSL, and their
   dependencies): AlmaLinux 9 for Linux, Fedora's MinGW packages for
   Windows. licenses/<platform>/DISTRIBUTION-PACKAGES.txt names each package
   and the source package it was built from. Their sources are published by
   those distributions:
     AlmaLinux: https://vault.almalinux.org (source RPMs)
     Fedora:    https://src.fedoraproject.org and https://koji.fedoraproject.org

4. The other libraries for macOS (OpenSSL, libssh, libsodium, yaml-cpp,
   libjpeg-turbo) are built unmodified from their projects' own archives:
   scripts/internal/build-deps-macos.sh in the source of 1 names each
   archive, its version and checksum.

Written offer: for at least three years from the date you received this
package, Thanos Athanasopoulos will give anyone who asks, at no charge,
access to copy the complete corresponding source of any of the above from a
network server. Ask by opening an issue at
https://github.com/sektorhybrid/OpsRemote/issues
SOURCES

size="$(du -sh --exclude=runtime "${PACKAGE}" | cut -f1)"
echo "==> Package ready: ${PACKAGE} (${size})"
if (( make_archive )); then
    # Named after what is inside and the version (CMakeLists.txt), for the
    # GitHub release: OpsRemote-<arch>-<systems>-<version>, for example
    # OpsRemote-x86_64-linux-windows-0.5.0. The folder inside stays
    # OpsRemote. A .tar.gz, and a .zip for Windows.
    arches=() systems=()
    for program in "${PACKAGE}"/compressed/*.tar.zst "${PACKAGE}"/licenses/macos-*; do
        [[ -e "${program}" ]] || continue
        platform="$(basename "${program}" .tar.zst)"
        systems+=("${platform%%-*}") arches+=("${platform#*-}")
    done
    arches="$(printf '%s\n' "${arches[@]}" | sort -u | paste -sd- -)"
    systems="$(printf '%s\n' "${systems[@]}" | sort -u | paste -sd- -)"
    release="${PACKAGE_NAME}-${arches}-${systems}-${version}"
    rm -f "${DIST_DIR}/${PACKAGE_NAME}.zip" "${DIST_DIR}/${PACKAGE_NAME}"-*.tar.gz "${DIST_DIR}/${PACKAGE_NAME}"-*[0-9].zip \
        "${DIST_DIR}/${PACKAGE_NAME}"-*[0-9].sha256
    # Never ship this machine's settings, backups, or unpacked runtimes.
    (cd "${DIST_DIR}" && tar --sort=name --owner=0 --group=0 --numeric-owner \
        --exclude="${PACKAGE_NAME}/settings" --exclude="${PACKAGE_NAME}/backups" \
        --exclude="${PACKAGE_NAME}/runtime" -czf "${release}.tar.gz" "${PACKAGE_NAME}")
    (cd "${DIST_DIR}" && zip -qr -9 -y "${release}.zip" "${PACKAGE_NAME}" \
        -x "${PACKAGE_NAME}/settings/*" "${PACKAGE_NAME}/backups/*" "${PACKAGE_NAME}/runtime/*")
    # Checksums to publish beside them: sha256sum -c <file> checks a download.
    (cd "${DIST_DIR}" && sha256sum "${release}.tar.gz" "${release}.zip" > "${release}.sha256")
    for archive in "${release}.tar.gz" "${release}.zip" "${release}.sha256"; do
        echo "==> Archive: ${DIST_DIR}/${archive} ($(du -sh "${DIST_DIR}/${archive}" | cut -f1))"
    done
fi
