#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Puts the build tools for macOS into a folder of their own (default
# ~/opsremote-tools): CMake and Ninja as their makers publish them, pkgconf
# built from its release. Nothing else of the Mac is changed and no
# administrator is needed; undo: delete the folder. Run on the Mac; needs
# only Apple's Command Line Tools. Nothing of these is in the package.
# SHA-256: CMake's from its published list, Ninja's from its GitHub release,
# pkgconf's equal to the one Homebrew pins (all compared 2026-12-25).
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=lib/errors.sh
source "${PROJECT_DIR}/scripts/internal/lib/errors.sh"
PREFIX="${1:-${HOME}/opsremote-tools}"
CMAKE_VERSION=4.5.2
CMAKE_SHA256=55d0cc30ab949dfa074a84cce5b90b45554ed035e032cd6470bc8dae09e86778
NINJA_VERSION=1.13.2
NINJA_SHA256=c99048673aa765960a99cf10c6ddb9f1fad506099ff0a0e137ad8960a88f321b
PKGCONF_VERSION=3.0.11
PKGCONF_SHA256=d0cd841bc8e55b9da888106c00dc256d05b7d1d8e5a46f4be4eb4c5125bd2dc4

# Downloads URL to FILE and checks SHA256.
fetch() {
    curl -fsSLo "$3" "$1"
    echo "$2  $3" | shasum -a 256 -c -
}

main() {
    local work tool
    local stamp="${PREFIX}/.built-cmake-${CMAKE_VERSION}-ninja-${NINJA_VERSION}-pkgconf-${PKGCONF_VERSION}"
    if [[ -f "${stamp}" ]]; then
        echo "==> CMake ${CMAKE_VERSION}, Ninja ${NINJA_VERSION}, pkgconf ${PKGCONF_VERSION}: already there"
        return 0
    fi
    work="$(mktemp -d)"
    on_exit_remove "${work}"
    rm -rf "${PREFIX}"
    mkdir -p "${PREFIX}/bin" "${work}/cmake" "${work}/pkgconf"

    echo "==> CMake ${CMAKE_VERSION}"
    fetch "https://github.com/Kitware/CMake/releases/download/v${CMAKE_VERSION}/cmake-${CMAKE_VERSION}-macos-universal.tar.gz" \
        "${CMAKE_SHA256}" "${work}/cmake.tar.gz"
    tar -C "${work}/cmake" --strip-components=1 -xf "${work}/cmake.tar.gz"
    mv "${work}/cmake/CMake.app" "${PREFIX}/"
    for tool in cmake ctest; do
        ln -s "../CMake.app/Contents/bin/${tool}" "${PREFIX}/bin/${tool}"
    done

    echo "==> Ninja ${NINJA_VERSION}"
    fetch "https://github.com/ninja-build/ninja/releases/download/v${NINJA_VERSION}/ninja-mac.zip" \
        "${NINJA_SHA256}" "${work}/ninja.zip"
    unzip -q "${work}/ninja.zip" -d "${PREFIX}/bin"
    chmod +x "${PREFIX}/bin/ninja"

    echo "==> pkgconf ${PKGCONF_VERSION}"
    fetch "https://distfiles.ariadne.space/pkgconf/pkgconf-${PKGCONF_VERSION}.tar.xz" \
        "${PKGCONF_SHA256}" "${work}/pkgconf.tar.xz"
    tar -C "${work}/pkgconf" --strip-components=1 -xf "${work}/pkgconf.tar.xz"
    (cd "${work}/pkgconf" \
        && ./configure --prefix="${PREFIX}" --disable-shared --with-system-libdir=/usr/lib \
            --with-system-includedir=/usr/include > /dev/null \
        && make -j"$(sysctl -n hw.ncpu)" > /dev/null && make install > /dev/null)
    ln -sf pkgconf "${PREFIX}/bin/pkg-config"
    touch "${stamp}"
    echo "==> Installed in ${PREFIX}"
}

main "$@"
