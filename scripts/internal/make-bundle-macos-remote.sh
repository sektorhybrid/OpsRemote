#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Builds the macOS bundle on a Mac over SSH and fetches it into
# build/stage/OpsRemote-macos-<arch>/, for make-package.sh: copies this
# source there, builds Qt and the libraries when they changed
# (build-qt-macos.sh, build-deps-macos.sh skip what is built), the program,
# and the .app (make-bundle-macos.sh).
#
# The Mac: user@host in scripts/macos-host.local (git-ignored, one line), or
# OPSREMOTE_MAC_HOST; key login, Homebrew with cmake, ninja, pkgconf,
# openssl@4, jpeg-turbo, libssh, libsodium, yaml-cpp. The source goes to
# ~/opsremote there (OPSREMOTE_MAC_DIR).
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=lib/errors.sh
source "${PROJECT_DIR}/scripts/internal/lib/errors.sh"
STAGE_DIR="${STAGE_DIR:-${PROJECT_DIR}/build/stage}"
HOST_FILE="${PROJECT_DIR}/scripts/macos-host.local"
REMOTE_DIR="${OPSREMOTE_MAC_DIR:-opsremote}"

main() {
    local host="${OPSREMOTE_MAC_HOST:-}" arch
    if [[ -z "${host}" && -f "${HOST_FILE}" ]]; then
        host="$(tr -d '[:space:]' < "${HOST_FILE}")"
    fi
    if [[ -z "${host}" ]]; then
        echo "No Mac to build on: put user@host in ${HOST_FILE} (or set OPSREMOTE_MAC_HOST)," >&2
        echo "or skip macOS with OPSREMOTE_SKIP_MACOS=<reason>." >&2
        return 1
    fi
    if ! ssh -o BatchMode=yes -o ConnectTimeout=10 "${host}" true; then
        echo "The Mac ${host} cannot be reached with key login (is it on and awake?);" >&2
        echo "OPSREMOTE_SKIP_MACOS=<reason> skips macOS." >&2
        return 1
    fi
    echo "==> macOS: building on ${host}"
    rsync -a --delete --exclude /build/ --exclude /dist/ --exclude /.git/ --exclude /private/ \
        "${PROJECT_DIR}/" "${host}:${REMOTE_DIR}/"
    # The commands go on standard input, as written here. Not a login shell
    # (the user's profile is theirs): the system's PATH plus Homebrew's; its
    # tools only; OpenSSL, libssh, FreeRDP and LibVNC come from
    # ~/opsremote-deps (build-deps-macos.sh).
    ssh "${host}" /bin/bash -s -- "${REMOTE_DIR}" <<'MAC'
set -euo pipefail
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
for brew in /usr/local/bin/brew /opt/homebrew/bin/brew; do
    if [[ -x "${brew}" ]]; then
        eval "$("${brew}" shellenv)"
        break
    fi
done
cd "$1"
./scripts/internal/build-qt-macos.sh
./scripts/internal/build-deps-macos.sh
brew="$(brew --prefix)"
# A Homebrew upgrade removes the versioned Cellar folder the CMake cache
# named (2026-12-08: openssl@4 4.1.0 → 4.1.1): configure afresh then.
if [[ -f build/mac/CMakeCache.txt ]]; then
    stale=""
    while IFS= read -r path; do
        [[ -e "${path}" ]] || stale="${path}"
    done < <(grep -o '/[^;:=" ]*/Cellar/[^;:=" ]*' build/mac/CMakeCache.txt | sort -u)
    # Homebrew's OpenSSL or libssh in the cache: from before they were built
    # in ~/opsremote-deps (2026-12-09: the app linked them, two OpenSSLs).
    if grep -q -E 'opt/(openssl|libssh)|Cellar/(openssl|libssh)' build/mac/CMakeCache.txt; then
        stale="Homebrew's OpenSSL or libssh"
    fi
    if [[ -n "${stale}" ]]; then
        echo "==> build/mac names a removed Homebrew folder (${stale}): configured afresh"
        rm -f build/mac/CMakeCache.txt
    fi
fi
PKG_CONFIG_PATH="${HOME}/opsremote-deps/lib/pkgconfig" \
    cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_PREFIX_PATH="${HOME}/opsremote-qt;${HOME}/opsremote-deps" \
    -DCMAKE_CXX_FLAGS="-I${HOME}/opsremote-deps/include" -DCMAKE_C_FLAGS="-I${HOME}/opsremote-deps/include" > /dev/null
ninja -C build/mac
./scripts/internal/make-bundle-macos.sh build/mac dist/mac/OpsRemote
MAC
    arch="$(ssh "${host}" uname -m)"
    rm -rf "${STAGE_DIR}/OpsRemote-macos-${arch}"
    mkdir -p "${STAGE_DIR}"
    # -a keeps the frameworks' symlinks, which the signature covers.
    rsync -a "${host}:${REMOTE_DIR}/dist/mac/OpsRemote/" "${STAGE_DIR}/OpsRemote-macos-${arch}/"
    echo "==> macOS bundle: ${STAGE_DIR}/OpsRemote-macos-${arch}"
}

main "$@"
