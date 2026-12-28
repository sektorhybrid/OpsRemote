#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Builds the Qt modules OpsRemote uses for macOS into a prefix (default
# ~/opsremote-qt): qtbase (with macdeployqt), qtsvg, qtserialport, and
# qttools' Linguist tools only (qtermwidget's translations). Qt 6.8 LTS: the
# newest line that builds with Xcode 15 / the Command Line Tools (macOS 14
# SDK) and runs on macOS 12+; Qt 6.11 (the Windows package's) needs Xcode 16
# and macOS 14.4. The 2026 security fixes Qt 6.8.5 lacks come from
# packaging/qt-linux/patches (packaging/qt-macos/patches: backports of them). The .app needs a Qt
# of its own. No ICU: Qt's own text code, as the bundle carries no ICU.
# Plain libraries, not frameworks: a framework is held together by symlinks,
# which FAT32 and exFAT USB sticks cannot store and Windows does not unpack,
# and the .app travels in the package shared with Windows and Linux.
# Run on the Mac, with build-tools-macos.sh's tools in the PATH.
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=lib/errors.sh
source "${PROJECT_DIR}/scripts/internal/lib/errors.sh"
# shellcheck source=lib/macos-target.sh
source "${PROJECT_DIR}/scripts/internal/lib/macos-target.sh"
PREFIX="${1:-${HOME}/opsremote-qt}"
QT_VERSION=6.8.5
# Part of the built-module markers: a prefix built another way is rebuilt.
# TLS through Apple's SecureTransport (decision of 2026-11-28), OpenSSL off:
# otherwise Qt picks up any OpenSSL it finds on the Mac for its optional
# plugin (2026-12-08). For the oldest macOS we support: before 2026-12-25
# only qtbase was. A new kind rebuilds a Qt built the old way once.
BUILD_KIND="dylib-securetransport-macos${MACOSX_DEPLOYMENT_TARGET}"
# SHA-256 of the archives, pinned when checked against Qt's md5sums.txt
# (Qt publishes no SHA-256 for its delayed open-source LTS releases).
MODULES=(
    "qtbase fc95010e94d8b1ec342eda9281fd278d5f096cf9ad8f1a0adfba9575438b0abc"
    "qtsvg 8ef4841a8b81d7192d908ea344137cf66a29cc110382588d91c62508e0e15e3a"
    "qtserialport 477129e3ff191cf9c969964349b82679cfb5ebe6894d7c80af3cd99bef302bcf"
    "qttools e8a1d632f9e9091852244b83c7b77f7dad0e1213e4e5b8b612071ae169659aa9"
)

main() {
    local work entry module sha source options patch stamp
    # The real path: Qt refuses build folders behind symlinks (/var is one).
    work="$(cd "$(mktemp -d)" && pwd -P)"
    on_exit_remove "${work}"
    # Frameworks from an earlier build would be found before the new
    # libraries: such a prefix is started again.
    if compgen -G "${PREFIX}/lib/Qt*.framework" > /dev/null \
        && [[ ! -f "${PREFIX}/.built-qtbase-${QT_VERSION}-${BUILD_KIND}" ]]; then
        echo "==> ${PREFIX} holds a framework build of Qt: moved to ${PREFIX}.frameworks"
        rm -rf "${PREFIX}.frameworks"
        mv "${PREFIX}" "${PREFIX}.frameworks"
    fi
    for entry in "${MODULES[@]}"; do
        module="${entry%% *}" sha="${entry#* }"
        stamp="${PREFIX}/.built-${module}-${QT_VERSION}-${BUILD_KIND}"
        # Our patches count too: until 2026-12-28 a new one was not noticed,
        # and the package would have kept the Qt without it.
        [[ "${module}" != qtbase ]] || stamp+="-patches$(cat "${PROJECT_DIR}"/packaging/qt-{linux,macos}/patches/*.patch | shasum -a 256 | cut -c1-12)"
        # A module built before (same version and patches) is kept: rerunning after a
        # failure goes on from there.
        if [[ -f "${stamp}" && -d "${PREFIX}/licenses/qt-${module}" ]]; then
            echo "==> ${module} ${QT_VERSION}: already built"
            continue
        fi
        echo "==> ${module} ${QT_VERSION}"
        source="${work}/${module}"
        curl -fsSLo "${source}.tar.xz" \
            "https://download.qt.io/archive/qt/${QT_VERSION%.*}/${QT_VERSION}/submodules/${module}-everywhere-opensource-src-${QT_VERSION}.tar.xz"
        echo "${sha}  ${source}.tar.xz" | shasum -a 256 -c -
        mkdir -p "${source}" && tar -C "${source}" --strip-components=1 -xf "${source}.tar.xz"
        # Its licence texts, for the package's licenses/ folder (also for a
        # module built before they were kept).
        mkdir -p "${PREFIX}/licenses/qt-${module}"
        cp "${source}"/LICENSES/* "${PREFIX}/licenses/qt-${module}/"
        if [[ -f "${stamp}" ]]; then
            echo "    already built: licence texts kept"
            rm -rf "${source}" "${source}.tar.xz"
            continue
        fi
        if [[ "${module}" == qtbase ]]; then
            # Linux's fixes, each replaced by packaging/qt-macos/patches' file of
            # the same name where Qt 6.8 needs a backport. git apply, not
            # patch: macOS's BSD patch differs; a patch that no longer
            # applies exactly stops the build.
            for patch in "${PROJECT_DIR}"/packaging/qt-linux/patches/*.patch; do
                [[ -f "${PROJECT_DIR}/packaging/qt-macos/patches/${patch##*/}" ]] \
                    && patch="${PROJECT_DIR}/packaging/qt-macos/patches/${patch##*/}"
                echo "    ${patch#"${PROJECT_DIR}"/}"
                git -C "${source}" apply "${patch}"
            done
        fi
        case "${module}" in
            qtbase)
                options=(-DCMAKE_INSTALL_PREFIX="${PREFIX}" -DFEATURE_icu=OFF -DFEATURE_sql=OFF
                    -DFEATURE_dbus=OFF -DFEATURE_framework=OFF -DFEATURE_openssl=OFF) ;;
            qttools)
                options=(-DFEATURE_assistant=OFF -DFEATURE_designer=OFF -DFEATURE_distancefieldgenerator=OFF
                    -DFEATURE_pixeltool=OFF -DFEATURE_qtdiag=OFF -DFEATURE_qtplugininfo=OFF
                    -DFEATURE_qdoc=OFF -DFEATURE_clang=OFF -DFEATURE_qtattributionsscanner=OFF) ;;
            *) options=() ;;
        esac
        # Modules after qtbase find it through CMAKE_PREFIX_PATH. Qt reads
        # Xcode's version from xcodebuild, which the Command Line Tools lack;
        # their compiler and SDK are Xcode 15's, so its check only warns.
        cmake -S "${source}" -B "${source}/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_PREFIX_PATH="${PREFIX}" -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF \
            -DQT_FORCE_WARN_APPLE_SDK_AND_XCODE_CHECK=ON \
            ${options[@]+"${options[@]}"}
        cmake --build "${source}/build"
        cmake --install "${source}/build"
        touch "${stamp}"
        rm -rf "${source}" "${source}.tar.xz"
    done
    echo "==> Installed in ${PREFIX}"
}

main "$@"
