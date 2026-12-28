# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Cross-build environment for the portable Windows bundle: Fedora's MinGW-w64
# packages provide Qt and most dependencies as Windows (x86_64) libraries.
# Fedora 45 is supported until 2027-12-08: move on before it ends.
FROM fedora:45

# The distribution's updates, taken when the image is built. Docker reuses
# this layer until REFRESHED changes, so the date is raised on purpose (at
# least monthly) with the base image pulled again; every step below is then
# built again.
ARG REFRESHED=2026-12-26
RUN echo "distribution updates of ${REFRESHED}" && dnf -y upgrade --refresh && dnf clean all

RUN dnf -y install \
        cmake ninja-build make xz curl findutils file zip \
        mingw64-gcc-c++ mingw64-pkg-config mingw64-winpthreads-static \
        mingw64-qt6-qtbase mingw64-qt6-qttools mingw64-qt6-qtsvg mingw64-qt6-qtimageformats \
        mingw64-openssl mingw64-zlib mingw64-libsodium mingw64-yaml-cpp \
        qt6-qtbase-devel qt6-qttools-devel perl \
    && dnf clean all

# Protections against faults in memory for every library built below:
# Fedora's own flags for mingw64-cmake, with stack protection for all functions
# that need it. Only while the image is built; OpsRemote's are in
# CMakeLists.txt.
ARG MINGW64_CFLAGS="-O2 -g -pipe -Wall -Wp,-D_FORTIFY_SOURCE=2 -fexceptions -fstack-protector-strong"
ARG MINGW64_CXXFLAGS="-O2 -g -pipe -Wall -Wp,-D_FORTIFY_SOURCE=2 -fexceptions -fstack-protector-strong"

# OpenSSL from its long-term-support series (3.5, supported until 2030-04),
# built here because Fedora's MinGW OpenSSL has had no update since 3.2.4
# (February 2025), a series OpenSSL no longer maintains. It is installed over
# Fedora's copy (the same DLL names), before everything that links it: Qt
# loads it at run time, and libfido2, libssh, FreeRDP and LibVNC link it.
# Signature verified against the OpenSSL release key
# B146 647E 45A7 B339 47AB 226B 2A2C 87D1 6169 2D40 when this pin was set.
ARG OPENSSL_VERSION=3.5.9
ARG OPENSSL_SHA256=603f5602e2eef00d77fbd429d34dcd5822bb301757a1bc9cdb24c670f1eb859a
RUN curl -fsSLo /tmp/openssl.tar.gz \
        "https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VERSION}/openssl-${OPENSSL_VERSION}.tar.gz" \
    && echo "${OPENSSL_SHA256}  /tmp/openssl.tar.gz" | sha256sum -c - \
    && mkdir /tmp/openssl && tar -C /tmp/openssl --strip-components=1 -xf /tmp/openssl.tar.gz \
    && cd /tmp/openssl \
    && ./Configure mingw64 --cross-compile-prefix=x86_64-w64-mingw32- \
        --prefix=/usr/x86_64-w64-mingw32/sys-root/mingw --libdir=lib shared no-tests no-docs \
        -fstack-protector-strong -D_FORTIFY_SOURCE=2 \
    && make -j"$(nproc)" \
    && make install_sw \
    && cd / && rm -rf /tmp/openssl /tmp/openssl.tar.gz

# libcbor (MIT) and libfido2 (BSD-2-Clause) give libssh FIDO2 security keys
# (sk-ed25519, sk-ecdsa): USB keys directly, and Windows Hello (webauthn.dll),
# which needs no administrator rights. libfido2 was verified against its
# maintainer's key 78D9 97D5 3E9C 0A2A 2053 92ED 14A1 9784 723C 9988 when
# this pin was set; libcbor publishes no signed release files, so its pin is
# the SHA-256 of the GitHub release archive as downloaded when it was set.
ARG LIBCBOR_VERSION=0.14.1
ARG LIBCBOR_SHA256=a8f3aa5c75a4e1e2c639a4928036a3a53fd1682037033db0964935965bd5f5da
ARG LIBFIDO2_VERSION=1.17.0
ARG LIBFIDO2_SHA256=c1012c8871d71b65872fd5ff1a9d6b0838a55683a03e85ba97479ce57129c736
RUN curl -fsSLo /tmp/libcbor.tar.gz \
        "https://github.com/PJK/libcbor/archive/refs/tags/v${LIBCBOR_VERSION}.tar.gz" \
    && echo "${LIBCBOR_SHA256}  /tmp/libcbor.tar.gz" | sha256sum -c - \
    && mkdir /tmp/libcbor && tar -C /tmp/libcbor --strip-components=1 -xf /tmp/libcbor.tar.gz \
    && mingw64-cmake -S /tmp/libcbor -B /tmp/libcbor/build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DWITH_EXAMPLES=OFF \
    && cmake --build /tmp/libcbor/build \
    && cmake --install /tmp/libcbor/build \
    && curl -fsSLo /tmp/libfido2.tar.gz \
        "https://developers.yubico.com/libfido2/Releases/libfido2-${LIBFIDO2_VERSION}.tar.gz" \
    && echo "${LIBFIDO2_SHA256}  /tmp/libfido2.tar.gz" | sha256sum -c - \
    && mkdir /tmp/libfido2 && tar -C /tmp/libfido2 --strip-components=1 -xf /tmp/libfido2.tar.gz \
    && mingw64-cmake -S /tmp/libfido2 -B /tmp/libfido2/build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DBUILD_STATIC_LIBS=OFF -DBUILD_TESTS=OFF \
        -DBUILD_EXAMPLES=OFF -DBUILD_MANPAGES=OFF -DBUILD_TOOLS=OFF -DUSE_WINHELLO=ON \
    && cmake --build /tmp/libfido2/build \
    && cmake --install /tmp/libfido2/build \
    && rm -rf /tmp/libcbor /tmp/libcbor.tar.gz /tmp/libfido2 /tmp/libfido2.tar.gz

# libssh is not packaged for MinGW. Build the pinned release from its
# official tarball (signature verified against the libssh release key
# 88A2 28D8 9B07 C2C7 7D0C 7809 03D5 DF8C FDD3 E8E7 when this pin was set),
# with FIDO2. Kerberos (GSSAPI) needs MIT krb5, which has no MinGW build.
# libfido2's MinGW build has no logging (FIDO_NO_DIAGNOSTIC), so the one call
# that routes its debug output to libssh's trace log is left out.
ARG LIBSSH_VERSION=0.12.2
ARG LIBSSH_SHA256=49560f677d96e3706a904ac2de1116e25f3680937d51e5c92198fcba4a1c1e9f
RUN curl -fsSLo /tmp/libssh.tar.xz \
        "https://www.libssh.org/files/0.12/libssh-${LIBSSH_VERSION}.tar.xz" \
    && echo "${LIBSSH_SHA256}  /tmp/libssh.tar.xz" | sha256sum -c - \
    && mkdir /tmp/libssh && tar -C /tmp/libssh --strip-components=1 -xf /tmp/libssh.tar.xz \
    && sed -i 's/^\( *\)fido_set_log_handler(fido_log_handler);/\1(void)fido_log_handler;/' \
        /tmp/libssh/src/sk_usbhid.c \
    && grep -q '(void)fido_log_handler;' /tmp/libssh/src/sk_usbhid.c \
    && mingw64-cmake -S /tmp/libssh -B /tmp/libssh/build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DWITH_GSSAPI=OFF -DWITH_FIDO2=ON -DWITH_EXAMPLES=OFF \
        -DUNIT_TESTING=OFF -DCLIENT_TESTING=OFF -DWITH_SERVER=OFF \
    && cmake --build /tmp/libssh/build \
    && cmake --install /tmp/libssh/build \
    && rm -rf /tmp/libssh /tmp/libssh.tar.xz

# utf8proc (MIT) gives QTermWidget character widths; Windows has no wcwidth().
ARG UTF8PROC_VERSION=2.12.0
ARG UTF8PROC_SHA256=f564011d38b2888d583d510b08e69ffa15aa117155db1b9b49ef1dfe1fa25111
RUN curl -fsSLo /tmp/utf8proc.tar.gz \
        "https://github.com/JuliaStrings/utf8proc/archive/refs/tags/v${UTF8PROC_VERSION}.tar.gz" \
    && echo "${UTF8PROC_SHA256}  /tmp/utf8proc.tar.gz" | sha256sum -c - \
    && mkdir /tmp/utf8proc && tar -C /tmp/utf8proc --strip-components=1 -xf /tmp/utf8proc.tar.gz \
    && mingw64-cmake -S /tmp/utf8proc -B /tmp/utf8proc/build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DUTF8PROC_ENABLE_TESTING=OFF \
    && cmake --build /tmp/utf8proc/build \
    && cmake --install /tmp/utf8proc/build \
    && rm -rf /tmp/utf8proc /tmp/utf8proc.tar.gz

# FreeRDP 3 (Apache-2.0) for remote desktop tabs: the core and client libraries
# with WinPR and the built-in channels, without client programs, servers, or
# bundled media codecs. H.264 for the graphics pipeline uses Windows' own
# Media Foundation decoder (mfplat.dll, loaded at run time; editions without
# it fall back to RemoteFX). The pinned
# release tarball was verified against the maintainer's signing key
# 7703 B333 420E 0AEF 995E B4B3 A494 54A3 FC90 9FD5 when this pin was set.
# MinGW's C library has no C11 <threads.h>; __STDC_NO_THREADS__ makes WinPR
# use __thread for its thread-local storage instead. FreeRDP 3.32.2 passes
# DWORD* for UINT32* in deprecated keyboard code; both are 32-bit on Windows,
# but GCC 14 rejects it unless that check is only a warning.
# One upstream fix from a later release (a remote desktop that stayed white);
# see freerdp/OPSREMOTE-CHANGES.md. A patch that no longer applies stops the
# build.
COPY freerdp/patches/ /tmp/freerdp-patches/
ARG FREERDP_VERSION=3.34.2
ARG FREERDP_SHA256=190007b45a08cccc9a46cd1f792e7e67680a2c545398a3a9a3e99b142e64ba94
RUN dnf -y install patch && dnf clean all \
    && curl -fsSLo /tmp/freerdp.tar.gz \
        "https://github.com/FreeRDP/FreeRDP/releases/download/${FREERDP_VERSION}/freerdp-${FREERDP_VERSION}.tar.gz" \
    && echo "${FREERDP_SHA256}  /tmp/freerdp.tar.gz" | sha256sum -c - \
    && mkdir /tmp/freerdp && tar -C /tmp/freerdp --strip-components=1 -xf /tmp/freerdp.tar.gz \
    && for patch in /tmp/freerdp-patches/*.patch; do patch -d /tmp/freerdp -p1 --forward --batch --fuzz=0 < "${patch}" || exit 1; done \
    && mingw64-cmake -S /tmp/freerdp -B /tmp/freerdp/build -G Ninja \
        -DCMAKE_C_FLAGS="${MINGW64_CFLAGS} -D__STDC_NO_THREADS__ -Wno-error=incompatible-pointer-types" \
        -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DWITH_MANPAGES=OFF \
        -DWITH_CLIENT=OFF -DWITH_CLIENT_COMMON=ON -DWITH_CLIENT_SDL=OFF -DWITH_SERVER=OFF \
        -DWITH_SAMPLE=OFF -DWITH_PROXY=OFF -DWITH_SHADOW=OFF -DWITH_PLATFORM_SERVER=OFF \
        -DWITH_CHANNELS=ON -DWITH_CLIENT_CHANNELS=ON -DCHANNEL_URBDRC=OFF -DCHANNEL_TSMF=OFF \
        -DWITH_WINPR_TOOLS=OFF -DWITH_FFMPEG=OFF -DWITH_SWSCALE=OFF \
        -DWITH_DSP_FFMPEG=OFF -DWITH_CAIRO=OFF -DWITH_X11=OFF -DWITH_WAYLAND=OFF -DWITH_FUSE=OFF \
        -DWITH_PCSC=OFF -DWITH_SMARTCARD_EMULATE=OFF -DWITH_KRB5=OFF -DWITH_CUPS=OFF \
        -DWITH_PULSE=OFF -DWITH_ALSA=OFF -DWITH_OSS=OFF -DWITH_OPENH264=OFF -DWITH_WINMM=ON \
        -DWITH_JSON_DISABLED=ON -DWITH_AAD=OFF -DWITH_SSO_MIB=OFF -DWITH_WEBVIEW=OFF \
        -DWITH_URIPARSER=OFF -DWITH_LIBSYSTEMD=OFF -DUSE_UNWIND=OFF -DWITH_UNICODE_BUILTIN=ON \
        -DWITH_FDK_AAC=OFF -DWITH_LAME=OFF -DWITH_FAAD2=OFF -DWITH_FAAC=OFF -DWITH_SOXR=OFF \
        -DWITH_GSM=OFF -DWITH_OPUS=OFF -DWITH_MEDIA_FOUNDATION=ON \
    && cmake --build /tmp/freerdp/build \
    && cmake --install /tmp/freerdp/build \
    && rm -rf /tmp/freerdp /tmp/freerdp.tar.gz /tmp/freerdp-patches

# zstd (BSD) decompresses the packaged program at startup, so hosts need no
# zstd of their own. Built from the release tarball, verified against the
# Zstandard release key 4EF4 AC63 455F C9F4 545D 9B7D EF8F E995 28B5 2FFD
# when this pin was set.
ARG ZSTD_VERSION=1.5.7
ARG ZSTD_SHA256=eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3
RUN curl -fsSLo /tmp/zstd.tar.gz \
        "https://github.com/facebook/zstd/releases/download/v${ZSTD_VERSION}/zstd-${ZSTD_VERSION}.tar.gz" \
    && echo "${ZSTD_SHA256}  /tmp/zstd.tar.gz" | sha256sum -c - \
    && mkdir /tmp/zstd && tar -C /tmp/zstd --strip-components=1 -xf /tmp/zstd.tar.gz \
    && mingw64-cmake -S /tmp/zstd/build/cmake -B /tmp/zstd/out -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DZSTD_BUILD_PROGRAMS=ON -DZSTD_BUILD_SHARED=OFF \
        -DZSTD_BUILD_STATIC=ON -DZSTD_BUILD_TESTS=OFF -DZSTD_LEGACY_SUPPORT=OFF \
        -DZSTD_MULTITHREAD_SUPPORT=OFF -DZSTD_ZLIB_SUPPORT=OFF -DZSTD_LZMA_SUPPORT=OFF \
        -DZSTD_LZ4_SUPPORT=OFF \
        -DCMAKE_EXE_LINKER_FLAGS="-static"\
    && cmake --build /tmp/zstd/out --target zstd \
    && install -D -m 0755 /tmp/zstd/out/programs/zstd.exe /opt/portable-tools/zstd.exe \
    && rm -rf /tmp/zstd /tmp/zstd.tar.gz

# LibVNCServer's client library (GPL-2.0-or-later) for VNC tabs, with TLS
# (VeNCrypt and anonymous TLS) through OpenSSL and JPEG for the Tight
# encoding. The project publishes no signed release files; this pin is the
# SHA-256 of the GitHub release archive as downloaded when it was set.
ARG LIBVNC_VERSION=0.9.15
ARG LIBVNC_SHA256=62352c7795e231dfce044beb96156065a05a05c974e5de9e023d688d8ff675d7
# CMAKE_POLICY_VERSION_MINIMUM: LibVNC 0.9.15 asks for a CMake older than
# 3.5, which CMake 4 (Fedora 45) refuses without it.
# Four upstream security fixes no LibVNCServer release has yet (Tight and
# UltraZip decoding), and our own for certificates checked by IP address; see
# libvncserver/OPSREMOTE-CHANGES.md. A patch that no longer applies stops the
# build.
COPY libvncserver/patches/ /tmp/libvnc-patches/
RUN dnf -y install mingw64-libjpeg-turbo patch && dnf clean all \
    && curl -fsSLo /tmp/libvnc.tar.gz \
        "https://github.com/LibVNC/libvncserver/archive/refs/tags/LibVNCServer-${LIBVNC_VERSION}.tar.gz" \
    && echo "${LIBVNC_SHA256}  /tmp/libvnc.tar.gz" | sha256sum -c - \
    && mkdir /tmp/libvnc && tar -C /tmp/libvnc --strip-components=1 -xf /tmp/libvnc.tar.gz \
    && for patch in /tmp/libvnc-patches/*.patch; do patch -d /tmp/libvnc -p1 --forward --batch --fuzz=0 < "${patch}" || exit 1; done \
    && mingw64-cmake -S /tmp/libvnc -B /tmp/libvnc/build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON \
        -DWITH_ZLIB=ON -DWITH_JPEG=ON -DWITH_OPENSSL=ON -DWITH_GNUTLS=OFF -DWITH_GCRYPT=OFF \
        -DWITH_LZO=OFF -DWITH_PNG=OFF -DWITH_SDL=OFF -DWITH_GTK=OFF -DWITH_QT=OFF \
        -DWITH_LIBSSHTUNNEL=OFF -DWITH_SYSTEMD=OFF -DWITH_FFMPEG=OFF -DWITH_SASL=OFF \
        -DWITH_XCB=OFF -DWITH_WEBSOCKETS=OFF -DWITH_TIGHTVNC_FILETRANSFER=OFF \
        -DWITH_EXAMPLES=OFF -DWITH_TESTS=OFF \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    && cmake --build /tmp/libvnc/build \
    && cmake --install /tmp/libvnc/build \
    && rm -rf /tmp/libvnc /tmp/libvnc.tar.gz /tmp/libvnc-patches

# Licence texts of the libraries built from source above, for the licenses/
# folder of the packages: taken from the same pinned, verified archives.
# cpio, bzip2, and xz unpack source packages for licence texts the image lacks
# (collect-licenses.sh).
RUN set -e; \
    dnf -y install cpio bzip2 xz && dnf clean all; \
    take() { \
        curl -fsSLo /tmp/lic.archive "$1"; \
        echo "$2  /tmp/lic.archive" | sha256sum -c -; \
        mkdir -p /tmp/lic "/opt/licenses/$3"; \
        tar -C /tmp/lic --strip-components=1 -xf /tmp/lic.archive; \
        find /tmp/lic -maxdepth 1 -type f \( -name 'LICENSE*' -o -name 'COPYING*' -o -name 'NOTICE*' \) \
            -exec cp {} "/opt/licenses/$3/" \; ; \
        rm -rf /tmp/lic /tmp/lic.archive; \
    }; \
    take "https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VERSION}/openssl-${OPENSSL_VERSION}.tar.gz" "${OPENSSL_SHA256}" OpenSSL; \
    take "https://www.libssh.org/files/0.12/libssh-${LIBSSH_VERSION}.tar.xz" "${LIBSSH_SHA256}" libssh; \
    take "https://github.com/PJK/libcbor/archive/refs/tags/v${LIBCBOR_VERSION}.tar.gz" "${LIBCBOR_SHA256}" libcbor; \
    take "https://developers.yubico.com/libfido2/Releases/libfido2-${LIBFIDO2_VERSION}.tar.gz" "${LIBFIDO2_SHA256}" libfido2; \
    take "https://github.com/JuliaStrings/utf8proc/archive/refs/tags/v${UTF8PROC_VERSION}.tar.gz" "${UTF8PROC_SHA256}" utf8proc; \
    take "https://github.com/FreeRDP/FreeRDP/releases/download/${FREERDP_VERSION}/freerdp-${FREERDP_VERSION}.tar.gz" "${FREERDP_SHA256}" FreeRDP; \
    take "https://github.com/facebook/zstd/releases/download/v${ZSTD_VERSION}/zstd-${ZSTD_VERSION}.tar.gz" "${ZSTD_SHA256}" zstd; \
    take "https://github.com/LibVNC/libvncserver/archive/refs/tags/LibVNCServer-${LIBVNC_VERSION}.tar.gz" "${LIBVNC_SHA256}" libvncserver

# Qt Serial Port for serial console sessions (a separate step, so the
# layers above stay cached). The same version as the image's Qt: a newer one
# needs functions that Qt does not have, and OpsRemote would not start.
RUN dnf -y install "mingw64-qt6-qtserialport-$(rpm -q --qf '%{VERSION}' mingw64-qt6-qtbase)" && dnf clean all

# Our OpenSSL is still the one installed (a later package could have put
# Fedora's back over it).
RUN grep -aq "OpenSSL ${OPENSSL_VERSION:-3.5.9}" /usr/x86_64-w64-mingw32/sys-root/mingw/bin/libcrypto-3-x64.dll \
    || { echo "libcrypto-3-x64.dll is not OpenSSL ${OPENSSL_VERSION:-3.5.9}" >&2; exit 1; }
