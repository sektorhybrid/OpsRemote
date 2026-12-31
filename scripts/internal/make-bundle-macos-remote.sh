#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Builds the macOS bundle on a Mac over SSH and fetches it into
# build/stage/OpsRemote-macos-<arch>/, for make-package.sh: copies this
# source there, fetches the tools and builds Qt and the libraries when they
# changed (build-tools-macos.sh, build-qt-macos.sh, build-deps-macos.sh skip
# what is there), the program and its unit tests, and the .app (make-bundle-macos.sh).
#
# The Mac: scripts/macos-host.local (git-ignored, one line: user@host, then
# the SSH key's file if it is not a default one), or OPSREMOTE_MAC_HOST and
# OPSREMOTE_MAC_KEY. It needs key login and Apple's Command Line Tools;
# everything else goes into ~/opsremote-* there. The source goes to
# ~/opsremote (OPSREMOTE_MAC_DIR).
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=lib/errors.sh
source "${PROJECT_DIR}/scripts/internal/lib/errors.sh"
STAGE_DIR="${STAGE_DIR:-${PROJECT_DIR}/build/stage}"
HOST_FILE="${PROJECT_DIR}/scripts/macos-host.local"
REMOTE_DIR="${OPSREMOTE_MAC_DIR:-opsremote}"

main() {
    local host="${OPSREMOTE_MAC_HOST:-}" key="${OPSREMOTE_MAC_KEY:-}" arch
    local remote=(ssh)
    if [[ -z "${host}" && -f "${HOST_FILE}" ]]; then
        read -r host key < "${HOST_FILE}" || [[ -n "${host}" ]]
    fi
    if [[ -z "${host}" ]]; then
        echo "No Mac to build on: put user@host in ${HOST_FILE} (or set OPSREMOTE_MAC_HOST)," >&2
        echo "or skip macOS with OPSREMOTE_SKIP_MACOS=<reason>." >&2
        return 1
    fi
    if [[ -n "${key}" ]]; then
        remote+=(-i "${key/#\~/${HOME}}" -o IdentitiesOnly=yes)
    fi
    if ! "${remote[@]}" -o BatchMode=yes -o ConnectTimeout=10 "${host}" true; then
        echo "The Mac ${host} cannot be reached with key login (is it on and awake?);" >&2
        echo "OPSREMOTE_SKIP_MACOS=<reason> skips macOS." >&2
        return 1
    fi
    echo "==> macOS: building on ${host}"
    # By content, and without the dates of this computer: a changed file gets
    # the time of the copy, so it is always compiled again. With its own date
    # an older one stayed in the program (2026-12-31, private no. 250).
    rsync -rlpgoD --checksum --delete -e "${remote[*]}" --exclude /build/ --exclude /dist/ --exclude /.git/ --exclude /private/ \
        "${PROJECT_DIR}/" "${host}:${REMOTE_DIR}/"
    # The commands go on standard input, as written here. Not a login shell
    # (the user's profile is theirs): the system's PATH plus our own tools;
    # every library comes from ~/opsremote-qt and ~/opsremote-deps.
    "${remote[@]}" "${host}" /bin/bash -s -- "${REMOTE_DIR}" <<'MAC'
set -euo pipefail
export PATH="${HOME}/opsremote-tools/bin:/usr/bin:/bin:/usr/sbin:/sbin"
cd "$1"
source scripts/internal/lib/macos-target.sh
./scripts/internal/build-tools-macos.sh
./scripts/internal/build-qt-macos.sh
./scripts/internal/build-deps-macos.sh
# A cache from another set-up (Homebrew, or another oldest macOS) would keep
# its libraries: configured afresh then.
# Homebrew's libraries, in /usr/local or /opt/homebrew. Not the folders to
# install to: CMake's own default is /usr/local, and counting it compiled
# everything again for every build.
if [[ -f build/mac/CMakeCache.txt ]] \
    && { grep -v -E '^(CMAKE_INSTALL_PREFIX|LXQT_DATA_DIR|_GNUInstallDirs_LAST_CMAKE_INSTALL_PREFIX):' build/mac/CMakeCache.txt \
            | grep -E '=(/usr/local|/opt/homebrew)/' > /dev/null \
        || ! grep -q "^CMAKE_OSX_DEPLOYMENT_TARGET:.*=${MACOSX_DEPLOYMENT_TARGET}$" build/mac/CMakeCache.txt; }; then
    echo "==> build/mac was made with another set-up: configured afresh"
    rm -rf build/mac
fi
PKG_CONFIG_PATH="${HOME}/opsremote-deps/lib/pkgconfig" \
    cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_PREFIX_PATH="${HOME}/opsremote-qt;${HOME}/opsremote-deps" \
    -DCMAKE_CXX_FLAGS="-I${HOME}/opsremote-deps/include" -DCMAKE_C_FLAGS="-I${HOME}/opsremote-deps/include" > /dev/null
ninja -C build/mac
# Every test program CMakeLists.txt has: a list written here went out of date
# (2026-12-28: three were missing, and ctest fails on those).
tests="$(sed -n 's/^add_executable(\([a-z0-9-]*-test\) EXCLUDE_FROM_ALL.*/\1/p' CMakeLists.txt)"
[[ -n "${tests}" ]]
# shellcheck disable=SC2086
ninja -C build/mac ${tests}
(cd build/mac && ctest --output-on-failure < /dev/null)
# Our Qt has its fixes: a web server whose answer never ends is refused.
build/mac/endless-answer-test
# And our libvncclient: a VNC server's broken screen updates are refused.
build/mac/hostile-vnc-test
./scripts/internal/make-bundle-macos.sh build/mac dist/mac/OpsRemote
MAC
    arch="$("${remote[@]}" "${host}" uname -m)"
    rm -rf "${STAGE_DIR}/OpsRemote-macos-${arch}"
    mkdir -p "${STAGE_DIR}"
    # -a keeps the frameworks' symlinks, which the signature covers.
    rsync -a -e "${remote[*]}" "${host}:${REMOTE_DIR}/dist/mac/OpsRemote/" "${STAGE_DIR}/OpsRemote-macos-${arch}/"
    echo "==> macOS bundle: ${STAGE_DIR}/OpsRemote-macos-${arch}"
}

main "$@"
