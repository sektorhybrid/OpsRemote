#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Builds libjpeg-turbo, libsodium, yaml-cpp, OpenSSL, libssh, FreeRDP and
# LibVNCServer for macOS into a prefix
# (default ~/opsremote-deps), with the options of packaging/*/Dockerfile: no
# ffmpeg, codecs or X11, which Homebrew's formulas pull in (and build from
# source on Intel Macs). OpenSSL is the one pinned for Windows (3.5 LTS):
# one OpenSSL in the program, the same on all systems (dependency-check D9b,
# 2026-12-09: with Homebrew's OpenSSL 4 the RDP certificate check failed;
# macos-port-todo.md). Qt does not use it: TLS through SecureTransport.
# Versions, checksums and patches come from the Dockerfiles, so they stay
# pinned in one place; the first three, which Linux and Windows take from
# their distributions, are pinned here. Run on the Mac, from the project
# folder, with build-tools-macos.sh's tools in the PATH.
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=lib/errors.sh
source "${PROJECT_DIR}/scripts/internal/lib/errors.sh"
# shellcheck source=lib/macos-target.sh
source "${PROJECT_DIR}/scripts/internal/lib/macos-target.sh"
PREFIX="${1:-${HOME}/opsremote-deps}"
DOCKERFILE="${PROJECT_DIR}/packaging/linux/Dockerfile"
WINDOWS_DOCKERFILE="${PROJECT_DIR}/packaging/windows/Dockerfile"
# SHA-256 as published by libsodium and libjpeg-turbo.
JPEG_VERSION=3.2.2
JPEG_SHA256=6d47c2b56790451c118a7a5d6a905c7a0f0ca51ba7adeaf5321f576d95ed385a
SODIUM_VERSION=1.0.22
SODIUM_SHA256=adbdd8f16149e81ac6078a03aca6fc03b592b89ef7b5ed83841c086191be3349

pin() { sed -n "s/^ARG $1=//p" "${DOCKERFILE}"; }
windows_pin() { sed -n "s/^ARG $1=//p" "${WINDOWS_DOCKERFILE}"; }

# Keeps a source's licence texts in PREFIX/licenses/NAME (the package's
# licences/ folder takes them from there; collect-licenses.sh).
keep_licences() {
    local source="$1" name="$2"
    mkdir -p "${PREFIX}/licenses/${name}"
    find "${source}" -maxdepth 1 -type f \( -name 'LICENSE*' -o -name 'COPYING*' -o -name 'NOTICE*' -o -name 'README.ijg' \) \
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
    local work freerdp_version libvnc_version openssl_version libssh_version yaml_version patch stamp
    work="$(mktemp -d)"
    on_exit_remove "${work}"
    export PKG_CONFIG_PATH="${PREFIX}/lib/pkgconfig"
    # Against faults in memory, as in the Dockerfiles; libsodium's own
    # configure sets them itself.
    local protections="-fstack-protector-strong -D_FORTIFY_SOURCE=2"
    local common=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${PREFIX}"
        -DCMAKE_PREFIX_PATH="${PREFIX}" -DOPENSSL_ROOT_DIR="${PREFIX}"
        -DCMAKE_INSTALL_NAME_DIR="${PREFIX}/lib"
        # Our headers first: compilers search /usr/local/include before the
        # prefix path (2026-12-09: a Mac with Homebrew's OpenSSL 4 there).
        -DCMAKE_C_FLAGS="-I${PREFIX}/include ${protections}" -DCMAKE_CXX_FLAGS="-I${PREFIX}/include ${protections}")

    openssl_version="$(windows_pin OPENSSL_VERSION)"
    libssh_version="$(pin LIBSSH_VERSION)"
    freerdp_version="$(pin FREERDP_VERSION)"
    libvnc_version="$(pin LIBVNC_VERSION)"
    yaml_version="$(pin YAML_VERSION)"
    # Built before with the same pins and patches: nothing to do (the
    # package build runs this every time).
    stamp="${PREFIX}/.built-$(cat "${DOCKERFILE}" "${WINDOWS_DOCKERFILE}" "${PROJECT_DIR}"/packaging/libvncserver/patches/*.patch \
        "${PROJECT_DIR}/scripts/internal/lib/macos-target.sh" "${BASH_SOURCE[0]}" | shasum -a 256 | cut -c1-16)"
    if [[ -f "${stamp}" && -d "${PREFIX}/licenses" ]]; then
        echo "==> libjpeg-turbo ${JPEG_VERSION}, libsodium ${SODIUM_VERSION}, yaml-cpp ${yaml_version}, OpenSSL ${openssl_version}, libssh ${libssh_version}, FreeRDP ${freerdp_version}, LibVNCServer ${libvnc_version}: already built"
        return 0
    fi
    # A prefix from before holds libraries built against another OpenSSL.
    rm -rf "${PREFIX}"
    mkdir -p "${PREFIX}/lib/pkgconfig"

    # macOS has zlib but no description of it for pkgconf.
    cat > "${PREFIX}/lib/pkgconfig/zlib.pc" <<PC
Name: zlib
Description: the zlib of macOS
Version: $(sed -n 's/^#define ZLIB_VERSION "\([0-9.]*\).*/\1/p' "$(xcrun --show-sdk-path)/usr/include/zlib.h")
Libs: -lz
Cflags:
PC

    echo "==> libjpeg-turbo ${JPEG_VERSION}"
    fetch "https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/${JPEG_VERSION}/libjpeg-turbo-${JPEG_VERSION}.tar.gz" \
        "${JPEG_SHA256}" "${work}/jpeg"
    # Its fast code for Intel processors (SIMD) needs the assembler nasm,
    # which these Macs do not have.
    cmake -S "${work}/jpeg" -B "${work}/jpeg/build" "${common[@]}" -DCMAKE_INSTALL_LIBDIR=lib \
        -DENABLE_STATIC=OFF -DWITH_TURBOJPEG=OFF -DWITH_SIMD=OFF
    cmake --build "${work}/jpeg/build"
    cmake --install "${work}/jpeg/build"
    keep_licences "${work}/jpeg" jpeg-turbo

    echo "==> libsodium ${SODIUM_VERSION}"
    fetch "https://download.libsodium.org/libsodium/releases/libsodium-${SODIUM_VERSION}.tar.gz" \
        "${SODIUM_SHA256}" "${work}/sodium"
    (cd "${work}/sodium" && ./configure --prefix="${PREFIX}" --disable-static > /dev/null \
        && make -j"$(sysctl -n hw.ncpu)" > /dev/null && make install > /dev/null)
    keep_licences "${work}/sodium" libsodium

    echo "==> yaml-cpp ${yaml_version}"
    fetch "https://github.com/jbeder/yaml-cpp/archive/refs/tags/yaml-cpp-${yaml_version}.tar.gz" \
        "$(pin YAML_SHA256)" "${work}/yaml"
    cmake -S "${work}/yaml" -B "${work}/yaml/build" "${common[@]}" -DYAML_BUILD_SHARED_LIBS=ON \
        -DYAML_CPP_BUILD_TESTS=OFF -DYAML_CPP_BUILD_TOOLS=OFF
    cmake --build "${work}/yaml/build"
    cmake --install "${work}/yaml/build"
    keep_licences "${work}/yaml" yaml-cpp

    echo "==> OpenSSL ${openssl_version}"
    fetch "https://github.com/openssl/openssl/releases/download/openssl-${openssl_version}/openssl-${openssl_version}.tar.gz" \
        "$(windows_pin OPENSSL_SHA256)" "${work}/openssl"
    (cd "${work}/openssl" \
        && ./Configure darwin64-x86_64-cc shared no-tests --prefix="${PREFIX}" --libdir=lib --openssldir="${PREFIX}/ssl" ${protections} > /dev/null \
        && make -j"$(sysctl -n hw.ncpu)" > /dev/null && make install_sw > /dev/null)
    keep_licences "${work}/openssl" openssl

    echo "==> libssh ${libssh_version}"
    fetch "https://www.libssh.org/files/${libssh_version%.*}/libssh-${libssh_version}.tar.xz" \
        "$(pin LIBSSH_SHA256)" "${work}/libssh"
    # GSSAPI through the system's Kerberos, no FIDO2.
    cmake -S "${work}/libssh" -B "${work}/libssh/build" "${common[@]}" \
        -DWITH_GSSAPI=ON -DWITH_FIDO2=OFF -DWITH_EXAMPLES=OFF -DUNIT_TESTING=OFF \
        -DCLIENT_TESTING=OFF -DWITH_SERVER=ON
    cmake --build "${work}/libssh/build"
    cmake --install "${work}/libssh/build"
    keep_licences "${work}/libssh" libssh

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
