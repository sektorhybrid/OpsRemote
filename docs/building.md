# Building OpsRemote

Back to the [README](../README.md). Licences: [THIRD_PARTY.md](../THIRD_PARTY.md). Where settings are kept: [Portable data](portable-data.md).

## What you need

- Linux with **Docker**. The Linux and Windows programs are built in containers, so they run on many Linux distributions and on Windows.
- For the macOS (Intel) program: an Intel Mac reachable over SSH with key login, with the Command Line Tools (`xcode-select --install`). Everything else is fetched or built in the home folder there. Put its `user@host`, and the SSH key's file if it is not a default one, in `scripts/macos-host.local` (not part of the repository). Without a Mac, `OPSREMOTE_SKIP_MACOS=<reason>` builds the package without macOS.
- For a quick local build only: CMake 3.21+, a C++20 compiler, Qt 6.4+ (Widgets, Network, SVG, Serial Port), yaml-cpp, libsodium, zlib, OpenSSL 3+, libssh 0.12+, FreeRDP 3.5+ and libvncclient 0.9.14+.

## Build

```sh
./scripts/build-and-run.sh package-all         # Linux, Windows and macOS (Intel), into dist/OpsRemote/
./scripts/build-and-run.sh package-macos       # only the macOS program, built on the Mac
./scripts/build-and-run.sh run-package         # start the Linux version
./scripts/build-and-run.sh dev-build-and-run   # a quick local build in build/dev (not portable)
```

`./scripts/build-and-run.sh --help` lists every command.

The result, `dist/OpsRemote/`, is one folder with the three programs and one shared `settings/` folder. It runs on:
- 64-bit Linux with glibc 2.34 or newer: RHEL, Alma and Rocky 9 and 10, Ubuntu 22.04+, Debian 12+, and current Fedora and Arch;
- 64-bit Windows 10 (1809) or 11;
- macOS (Intel) 12 or newer: built for Macs with an Intel processor, on an Intel Mac.

On the Mac, the package build copies this source to `~/opsremote`, fetches CMake, Ninja and pkgconf (`scripts/internal/build-tools-macos.sh`), builds Qt and the libraries once (`build-qt-macos.sh`, up to an hour on a slow Mac; `build-deps-macos.sh`; all three skip what is already there), then the program and `OpsRemote.app` (`make-bundle-macos.sh`: its own copies of every library, signed), and fetches it. The app is signed ad hoc, or with a certificate of your own made by `scripts/internal/make-signing-cert-macos.sh` (no Apple account needed), so that macOS keeps the permissions you give it from one build to the next.

## Libraries and their sources

Some libraries are built from their official releases inside the build images. Their versions and checksums are in `packaging/linux/Dockerfile` and `packaging/windows/Dockerfile`; the macOS build takes the same OpenSSL, libssh, FreeRDP and LibVNCServer versions from there, and builds Qt (`scripts/internal/build-qt-macos.sh`), libsodium, yaml-cpp and libjpeg-turbo (`build-deps-macos.sh`) from their official archives. Where OpsRemote changes another project's code, the change is listed in that project's `third_party/<name>/OPSREMOTE-CHANGES.md` (with the full diff) or in `packaging/qt/patches/` (Qt for Windows), `packaging/qt-linux/` (Qt for Linux), `packaging/qt-macos/` (Qt for macOS: backports of the Linux patches), `packaging/freerdp/` (FreeRDP for Windows) and `packaging/libvncserver/` (LibVNC). Rebuilding Qt (`./scripts/build-and-run.sh build-qt-windows` or `build-qt-linux`) is only needed after changing those patches or the build images' Qt version; the package build warns when it is. Each release also has a source archive with all of these sources.
