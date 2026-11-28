#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Builds FreeRDP and LibVNCServer for macOS into a prefix (default
# ~/opsremote-deps), with the options of packaging/linux/Dockerfile: no
# ffmpeg, codecs or X11, which Homebrew's formulas pull in (and build from
# source on Intel Macs). OpenSSL 4, as Homebrew's libssh: one OpenSSL in the
# program, and its headers are the ones in Homebrew's include folder.
# Versions, checksums and patches come from that Dockerfile, so both stay
# pinned in one place. Run on the Mac, from the project folder; needs
# Homebrew's cmake, ninja, pkgconf, openssl@4, jpeg-turbo.
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=lib/errors.sh
source "${PROJECT_DIR}/scripts/internal/lib/errors.sh"
PREFIX="${1:-${HOME}/opsremote-deps}"
DOCKERFILE="${PROJECT_DIR}/packaging/linux/Dockerfile"
BREW="$(brew --prefix)"

pin() { sed -n "s/^ARG $1=//p" "${DOCKERFILE}"; }

# Keeps a source's licence texts in PREFIX/licenses/NAME (the package's
# licences/ folder takes them from there; collect-licenses.sh).
keep_licences() {
    local source="$1" name="$2"
    mkdir -p "${PREFIX}/licenses/${name}"
    find "${source}" -maxdepth 1 -type f \( -name 'LICENSE*' -o -name 'COPYING*' -o -name 'NOTICE*' \) \
        -exec cp {} "${PREFIX}/licenses/${name}/" \;
}

# Downloads URL, checks SHA256 and unpacks it into DIR.
fetch() {
    local url="$1" sha="$2" dir="$3"
    curl -fsSLo "${dir}.tar.gz" "${url}"
    echo "${sha}  ${dir}.tar.gz" | shasum -a 256 -c -
    rm -rf "${dir}" && mkdir -p "${dir}"
    tar -C "${dir}" --strip-components=1 -xf "${dir}.tar.gz"
}

main() {
    local work freerdp_version libvnc_version patch stamp
    work="$(mktemp -d)"
    on_exit_remove "${work}"
    export PKG_CONFIG_PATH="${BREW}/opt/openssl@4/lib/pkgconfig:${BREW}/opt/jpeg-turbo/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
    local common=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${PREFIX}"
        -DCMAKE_PREFIX_PATH="${BREW}/opt/openssl@4;${BREW}/opt/jpeg-turbo"
        -DCMAKE_INSTALL_NAME_DIR="${PREFIX}/lib")

    freerdp_version="$(pin FREERDP_VERSION)"
    libvnc_version="$(pin LIBVNC_VERSION)"
    # Built before with the same pins and patches: nothing to do (the
    # package build runs this every time).
    stamp="${PREFIX}/.built-$(cat "${DOCKERFILE}" "${PROJECT_DIR}"/packaging/libvncserver/patches/*.patch \
        "${BASH_SOURCE[0]}" | shasum -a 256 | cut -c1-16)"
    if [[ -f "${stamp}" && -d "${PREFIX}/licenses" ]]; then
        echo "==> FreeRDP ${freerdp_version}, LibVNCServer ${libvnc_version}: already built"
        return 0
    fi
    echo "==> FreeRDP ${freerdp_version}"
    fetch "https://github.com/FreeRDP/FreeRDP/releases/download/${freerdp_version}/freerdp-${freerdp_version}.tar.gz" \
        "$(pin FREERDP_SHA256)" "${work}/freerdp"
    cmake -S "${work}/freerdp" -B "${work}/freerdp/build" "${common[@]}" \
        -DBUILD_TESTING=OFF -DWITH_MANPAGES=OFF \
        -DWITH_CLIENT=OFF -DWITH_CLIENT_COMMON=ON -DWITH_CLIENT_SDL=OFF -DWITH_SERVER=OFF \
        -DWITH_SAMPLE=OFF -DWITH_PROXY=OFF -DWITH_SHADOW=OFF -DWITH_PLATFORM_SERVER=OFF \
        -DWITH_CHANNELS=ON -DWITH_CLIENT_CHANNELS=ON -DCHANNEL_URBDRC=OFF -DCHANNEL_TSMF=OFF \
        -DWITH_WINPR_TOOLS=OFF -DWITH_FFMPEG=OFF -DWITH_SWSCALE=OFF \
        -DWITH_DSP_FFMPEG=OFF -DWITH_CAIRO=OFF -DWITH_X11=OFF -DWITH_WAYLAND=OFF -DWITH_FUSE=OFF \
        -DWITH_PCSC=ON -DWITH_SMARTCARD_EMULATE=OFF -DWITH_KRB5=OFF -DWITH_CUPS=ON \
        -DWITH_PULSE=OFF -DWITH_ALSA=OFF -DWITH_OSS=OFF -DWITH_OPENH264=OFF \
        -DWITH_JSON_DISABLED=ON -DWITH_AAD=OFF -DWITH_SSO_MIB=OFF -DWITH_WEBVIEW=OFF \
        -DWITH_URIPARSER=OFF -DUSE_UNWIND=OFF -DWITH_UNICODE_BUILTIN=ON \
        -DWITH_FDK_AAC=OFF -DWITH_LAME=OFF -DWITH_FAAD2=OFF -DWITH_FAAC=OFF -DWITH_SOXR=OFF \
        -DWITH_GSM=OFF -DWITH_OPUS=OFF
    cmake --build "${work}/freerdp/build"
    cmake --install "${work}/freerdp/build"
    keep_licences "${work}/freerdp" FreeRDP

    echo "==> LibVNCServer ${libvnc_version}"
    fetch "https://github.com/LibVNC/libvncserver/archive/refs/tags/LibVNCServer-${libvnc_version}.tar.gz" \
        "$(pin LIBVNC_SHA256)" "${work}/libvnc"
    for patch in "${PROJECT_DIR}"/packaging/libvncserver/patches/*.patch; do
        patch -d "${work}/libvnc" -p1 --forward --batch --fuzz=0 < "${patch}"
    done
    # Its cmake_minimum_required is older than CMake 4 accepts.
    cmake -S "${work}/libvnc" -B "${work}/libvnc/build" "${common[@]}" -DBUILD_SHARED_LIBS=ON \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
        -DWITH_ZLIB=ON -DWITH_JPEG=ON -DWITH_OPENSSL=ON -DWITH_GNUTLS=OFF -DWITH_GCRYPT=OFF \
        -DWITH_LZO=OFF -DWITH_PNG=OFF -DWITH_SDL=OFF -DWITH_GTK=OFF -DWITH_QT=OFF \
        -DWITH_LIBSSHTUNNEL=OFF -DWITH_SYSTEMD=OFF -DWITH_FFMPEG=OFF -DWITH_SASL=OFF \
        -DWITH_XCB=OFF -DWITH_WEBSOCKETS=OFF -DWITH_TIGHTVNC_FILETRANSFER=OFF \
        -DWITH_EXAMPLES=OFF -DWITH_TESTS=OFF
    cmake --build "${work}/libvnc/build"
    cmake --install "${work}/libvnc/build"
    keep_licences "${work}/libvnc" libvncserver
    rm -f "${PREFIX}"/.built-*
    touch "${stamp}"
    echo "==> Installed in ${PREFIX}"
}

main "$@"
