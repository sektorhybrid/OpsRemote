# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Build environment for the portable Linux bundle. AlmaLinux 9 provides an old
# enough glibc (2.34) for the bundle to run on most current distributions,
# while still shipping Qt 6.6+ as QTermWidget requires.
FROM almalinux:9

# The distribution's updates, taken when the image is built. Docker reuses
# this layer until REFRESHED changes, so the date is raised on purpose (at
# least monthly) with the base image pulled again; every step below is then
# built again.
ARG REFRESHED=2026-12-26
RUN echo "distribution updates of ${REFRESHED}" && dnf -y upgrade --refresh && dnf clean all

RUN dnf -y install epel-release dnf-plugins-core \
    && dnf config-manager --set-enabled crb \
    && dnf -y install \
        gcc-c++ cmake make pkgconf-pkg-config binutils findutils file which tar gzip \
        qt6-qtbase-devel qt6-qtbase-gui qt6-qttools-devel qt6-qtwayland qt6-qtsvg \
        libssh-devel yaml-cpp-devel libsodium-devel \
        xcb-util-cursor openssl-devel zlib-devel ninja-build \
    && dnf clean all

# Sound (PulseAudio, which PipeWire also serves), printing (CUPS), and smart
# cards (PC/SC) for remote desktop redirection.
RUN dnf -y install pulseaudio-libs-devel cups-devel pcsc-lite-devel patchelf && dnf clean all

# Protections against faults in memory for every library built below, as
# AlmaLinux's own packages and OpsRemote (CMakeLists.txt) have them. Only while
# the image is built: CMake takes them from here. With -O2: checked copies warn
# without it, and the libraries' own questions about the compiler then fail.
ARG CFLAGS="-O2 -fstack-protector-strong -fstack-clash-protection -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2"
ARG CXXFLAGS="-O2 -fstack-protector-strong -fstack-clash-protection -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2"
ARG LDFLAGS="-Wl,-z,relro,-z,now"

# FreeRDP 3 (Apache-2.0) for remote desktop tabs: the core and client libraries
# with WinPR and the built-in channels, without client programs, servers, or
# media codecs. The pinned
# release tarball was verified against the maintainer's signing key
# 7703 B333 420E 0AEF 995E B4B3 A494 54A3 FC90 9FD5 when this pin was set.
ARG FREERDP_VERSION=3.34.2
ARG FREERDP_SHA256=190007b45a08cccc9a46cd1f792e7e67680a2c545398a3a9a3e99b142e64ba94
RUN curl -fsSLo /tmp/freerdp.tar.gz \
        "https://github.com/FreeRDP/FreeRDP/releases/download/${FREERDP_VERSION}/freerdp-${FREERDP_VERSION}.tar.gz" \
    && echo "${FREERDP_SHA256}  /tmp/freerdp.tar.gz" | sha256sum -c - \
    && mkdir /tmp/freerdp && tar -C /tmp/freerdp --strip-components=1 -xf /tmp/freerdp.tar.gz \
    && cmake -S /tmp/freerdp -B /tmp/freerdp/build -G Ninja \
        -DCMAKE_INSTALL_PREFIX=/usr/local -DCMAKE_INSTALL_LIBDIR=lib64 \
        -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DWITH_MANPAGES=OFF \
        -DWITH_CLIENT=OFF -DWITH_CLIENT_COMMON=ON -DWITH_CLIENT_SDL=OFF -DWITH_SERVER=OFF \
        -DWITH_SAMPLE=OFF -DWITH_PROXY=OFF -DWITH_SHADOW=OFF -DWITH_PLATFORM_SERVER=OFF \
        -DWITH_CHANNELS=ON -DWITH_CLIENT_CHANNELS=ON -DCHANNEL_URBDRC=OFF -DCHANNEL_TSMF=OFF \
        -DWITH_WINPR_TOOLS=OFF -DWITH_FFMPEG=OFF -DWITH_SWSCALE=OFF \
        -DWITH_DSP_FFMPEG=OFF -DWITH_CAIRO=OFF -DWITH_X11=OFF -DWITH_WAYLAND=OFF -DWITH_FUSE=OFF \
        -DWITH_PCSC=ON -DWITH_SMARTCARD_EMULATE=OFF -DWITH_KRB5=OFF -DWITH_CUPS=ON \
        -DWITH_PULSE=ON -DWITH_ALSA=OFF -DWITH_OSS=OFF -DWITH_OPENH264=OFF \
        -DWITH_JSON_DISABLED=ON -DWITH_AAD=OFF -DWITH_SSO_MIB=OFF -DWITH_WEBVIEW=OFF \
        -DWITH_URIPARSER=OFF -DWITH_LIBSYSTEMD=OFF -DUSE_UNWIND=OFF -DWITH_UNICODE_BUILTIN=ON \
        -DWITH_FDK_AAC=OFF -DWITH_LAME=OFF -DWITH_FAAD2=OFF -DWITH_FAAC=OFF -DWITH_SOXR=OFF \
        -DWITH_GSM=OFF -DWITH_OPUS=OFF \
    && cmake --build /tmp/freerdp/build \
    && cmake --install /tmp/freerdp/build \
    && rm -rf /tmp/freerdp /tmp/freerdp.tar.gz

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
    && cmake -S /tmp/zstd/build/cmake -B /tmp/zstd/out -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DZSTD_BUILD_PROGRAMS=ON -DZSTD_BUILD_SHARED=OFF \
        -DZSTD_BUILD_STATIC=ON -DZSTD_BUILD_TESTS=OFF -DZSTD_LEGACY_SUPPORT=OFF \
        -DZSTD_MULTITHREAD_SUPPORT=OFF -DZSTD_ZLIB_SUPPORT=OFF -DZSTD_LZMA_SUPPORT=OFF \
        -DZSTD_LZ4_SUPPORT=OFF\
    && cmake --build /tmp/zstd/out --target zstd \
    && install -D -m 0755 /tmp/zstd/out/programs/zstd /opt/portable-tools/zstd \
    && rm -rf /tmp/zstd /tmp/zstd.tar.gz
# LibVNCServer's client library (GPL-2.0-or-later) for VNC tabs, with TLS
# (VeNCrypt and anonymous TLS) through OpenSSL and JPEG for the Tight
# encoding. The project publishes no signed release files; this pin is the
# SHA-256 of the GitHub release archive as downloaded when it was set.
ARG LIBVNC_VERSION=0.9.15
ARG LIBVNC_SHA256=62352c7795e231dfce044beb96156065a05a05c974e5de9e023d688d8ff675d7
# Four upstream security fixes no LibVNCServer release has yet (Tight and
# UltraZip decoding), and our own for certificates checked by IP address; see
# libvncserver/OPSREMOTE-CHANGES.md. A patch that no longer applies stops the
# build.
COPY libvncserver/patches/ /tmp/libvnc-patches/
RUN dnf -y install libjpeg-turbo-devel patch && dnf clean all \
    && curl -fsSLo /tmp/libvnc.tar.gz \
        "https://github.com/LibVNC/libvncserver/archive/refs/tags/LibVNCServer-${LIBVNC_VERSION}.tar.gz" \
    && echo "${LIBVNC_SHA256}  /tmp/libvnc.tar.gz" | sha256sum -c - \
    && mkdir /tmp/libvnc && tar -C /tmp/libvnc --strip-components=1 -xf /tmp/libvnc.tar.gz \
    && for patch in /tmp/libvnc-patches/*.patch; do patch -d /tmp/libvnc -p1 --forward --batch --fuzz=0 < "${patch}" || exit 1; done \
    && cmake -S /tmp/libvnc -B /tmp/libvnc/build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON \
        -DWITH_ZLIB=ON -DWITH_JPEG=ON -DWITH_OPENSSL=ON -DWITH_GNUTLS=OFF -DWITH_GCRYPT=OFF \
        -DWITH_LZO=OFF -DWITH_PNG=OFF -DWITH_SDL=OFF -DWITH_GTK=OFF -DWITH_QT=OFF \
        -DWITH_LIBSSHTUNNEL=OFF -DWITH_SYSTEMD=OFF -DWITH_FFMPEG=OFF -DWITH_SASL=OFF \
        -DWITH_XCB=OFF -DWITH_WEBSOCKETS=OFF -DWITH_TIGHTVNC_FILETRANSFER=OFF \
        -DWITH_EXAMPLES=OFF -DWITH_TESTS=OFF \
    && cmake --build /tmp/libvnc/build \
    && cmake --install /tmp/libvnc/build \
    && rm -rf /tmp/libvnc /tmp/libvnc.tar.gz /tmp/libvnc-patches
RUN echo /usr/local/lib64 > /etc/ld.so.conf.d/usr-local.conf && ldconfig
ENV PKG_CONFIG_PATH=/usr/local/lib64/pkgconfig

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
    take "https://github.com/FreeRDP/FreeRDP/releases/download/${FREERDP_VERSION}/freerdp-${FREERDP_VERSION}.tar.gz" "${FREERDP_SHA256}" FreeRDP; \
    take "https://github.com/facebook/zstd/releases/download/v${ZSTD_VERSION}/zstd-${ZSTD_VERSION}.tar.gz" "${ZSTD_SHA256}" zstd; \
    take "https://github.com/LibVNC/libvncserver/archive/refs/tags/LibVNCServer-${LIBVNC_VERSION}.tar.gz" "${LIBVNC_SHA256}" libvncserver

# Qt SVG headers for the built-in Kvantum style (a separate step, so the
# layers above stay cached).
RUN dnf -y install qt6-qtsvg-devel && dnf clean all

# Qt Serial Port for serial console sessions (a separate step, so the
# layers above stay cached).
RUN dnf -y install qt6-qtserialport-devel && dnf clean all

# libssh 0.12 (LGPL-2.1-or-later), built here instead of AlmaLinux's 0.10, for
# FIDO2 security keys (sk-ed25519, sk-ecdsa, through libfido2) and Kerberos
# logons (GSSAPI, through MIT krb5). The pinned release tarball was verified
# against the libssh release key 88A2 28D8 9B07 C2C7 7D0C 7809 03D5 DF8C FDD3 E8E7
# when this pin was set. /usr/local comes first for the linker, pkg-config, and
# the bundle (ld.so.conf above). WITH_SERVER stays on: without it libssh
# 0.12.2 drops the server's GSSAPI token (message 61, shared with a server-side
# message), so Kerberos logons never finish.
ARG LIBSSH_VERSION=0.12.2
ARG LIBSSH_SHA256=49560f677d96e3706a904ac2de1116e25f3680937d51e5c92198fcba4a1c1e9f
RUN dnf -y remove libssh-devel && dnf -y install krb5-devel libfido2-devel && dnf clean all \
    && curl -fsSLo /tmp/libssh.tar.xz \
        "https://www.libssh.org/files/0.12/libssh-${LIBSSH_VERSION}.tar.xz" \
    && echo "${LIBSSH_SHA256}  /tmp/libssh.tar.xz" | sha256sum -c - \
    && mkdir /tmp/libssh && tar -C /tmp/libssh --strip-components=1 -xf /tmp/libssh.tar.xz \
    && mkdir -p /opt/licenses/libssh && cp /tmp/libssh/COPYING /opt/licenses/libssh/ \
    && cmake -S /tmp/libssh -B /tmp/libssh/build -G Ninja \
        -DCMAKE_INSTALL_PREFIX=/usr/local -DCMAKE_INSTALL_LIBDIR=lib64 \
        -DCMAKE_BUILD_TYPE=Release -DWITH_GSSAPI=ON -DWITH_FIDO2=ON -DWITH_EXAMPLES=OFF \
        -DUNIT_TESTING=OFF -DCLIENT_TESTING=OFF -DWITH_SERVER=ON \
    && cmake --build /tmp/libssh/build \
    && cmake --install /tmp/libssh/build \
    && ldconfig \
    && rm -rf /tmp/libssh /tmp/libssh.tar.xz

# yaml-cpp (MIT), built here instead of AlmaLinux's 0.6.3, which never finishes
# reading some short texts ("[a:]"): a settings or session file with one froze
# OpsRemote. The project publishes no checksums; this pin equals the one
# Homebrew has (compared 2026-12-25). build-deps-macos.sh takes it from here.
ARG YAML_VERSION=0.9.0
ARG YAML_SHA256=25cb043240f828a8c51beb830569634bc7ac603978e0f69d6b63558dadefd49a
RUN dnf -y remove yaml-cpp-devel yaml-cpp && dnf clean all \
    && curl -fsSLo /tmp/yaml.tar.gz \
        "https://github.com/jbeder/yaml-cpp/archive/refs/tags/yaml-cpp-${YAML_VERSION}.tar.gz" \
    && echo "${YAML_SHA256}  /tmp/yaml.tar.gz" | sha256sum -c - \
    && mkdir /tmp/yaml && tar -C /tmp/yaml --strip-components=1 -xf /tmp/yaml.tar.gz \
    && mkdir -p /opt/licenses/yaml-cpp && cp /tmp/yaml/LICENSE /opt/licenses/yaml-cpp/ \
    && cmake -S /tmp/yaml -B /tmp/yaml/build -G Ninja \
        -DCMAKE_INSTALL_PREFIX=/usr/local -DCMAKE_INSTALL_LIBDIR=lib64 \
        -DCMAKE_BUILD_TYPE=Release -DYAML_BUILD_SHARED_LIBS=ON \
        -DYAML_CPP_BUILD_TESTS=OFF -DYAML_CPP_BUILD_TOOLS=OFF \
    && cmake --build /tmp/yaml/build \
    && cmake --install /tmp/yaml/build \
    && ldconfig \
    && rm -rf /tmp/yaml /tmp/yaml.tar.gz

# libsecret for the system keyring (opened at run time), bundled so that it
# matches the bundle's GLib: a newer system's libsecret cannot load next to it.
RUN dnf -y install libsecret && dnf clean all
