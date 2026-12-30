# Third-party components

OpsRemote is © 2026 Thanos Athanasopoulos and licensed under the
[GNU General Public License, version 3 or later](LICENSE). It uses the
components below, each under its own licence. All of them are compatible with
GPL-3.0-or-later.

## In this repository

These are kept in `third_party/` and built into OpsRemote or shipped with it.

| Component | Version | Licence | Authors | Notes |
|---|---|---|---|---|
| [QTermWidget](https://github.com/lxqt/qtermwidget) | commit `0a6d829` | GPL-2.0-or-later; some files LGPL-2.0-or-later or BSD-3-Clause | Konsole and QTermWidget authors ([AUTHORS](third_party/qtermwidget/AUTHORS)) | **Modified** for OpsRemote by Thanos Athanasopoulos (2026): Windows support and an external-transport API. See [OPSREMOTE-CHANGES.md](third_party/qtermwidget/OPSREMOTE-CHANGES.md) and the full diff in [OPSREMOTE-CHANGES.patch](third_party/qtermwidget/OPSREMOTE-CHANGES.patch). |
| [lxqt-build-tools](https://github.com/lxqt/lxqt-build-tools) | commit `4d1ab7d` | BSD-3-Clause | LXQt team ([AUTHORS](third_party/lxqt-build-tools/AUTHORS)) | Used only to build QTermWidget; not shipped. Unmodified. |
| [iTerm2-Color-Schemes](https://github.com/mbadolato/iTerm2-Color-Schemes) | commit `27cbbb5` | MIT | Mark Badolato and contributors | 75 schemes in Konsole format, unmodified ([LICENSE](third_party/iterm2-color-schemes/LICENSE)). |
| [Kvantum](https://github.com/tsujan/Kvantum) style engine and 13 of its themes | 1.1.8 | GPL-3.0-or-later | Pedram Pourang (Tsu Jan) and contributors | **Modified** for OpsRemote by Thanos Athanasopoulos (2026): compiled in instead of loaded as a plugin, builds without X11 and KDE Frameworks, reads its folders from OpsRemote, and orange variants of the Mojave themes. See [OPSREMOTE-CHANGES.md](third_party/kvantum/OPSREMOTE-CHANGES.md) and the full diff in [OPSREMOTE-CHANGES.patch](third_party/kvantum/OPSREMOTE-CHANGES.patch). |
| [WhiteSur](https://github.com/vinceliuice/WhiteSur-kde) Kvantum themes (WhiteSur-opaque, WhiteSur-opaqueDark) | commit `cf4df59` (2026-08-07) | GPL-3.0 | Vince Liu (vinceliuice) ([AUTHORS](third_party/kvantum/vendor/WhiteSur-opaque/AUTHORS)) | As published in `third_party/kvantum/vendor/`, ours in `themes/`: the opaque variants, as OpsRemote draws no translucency; `WhiteSur-opaqueDark` unmodified, `WhiteSur-opaque` **modified** by Thanos Athanasopoulos (2026): the text of a window that is not in front at 75 % instead of 45 % (`text.normal.inactive.color`), and the selected row of a list there in the theme's own dark grey instead of the buttons' white (`[ItemView]` `text.toggle.inactive.color`); and their orange variants (`WhiteSur-opaqueOrange`, `WhiteSur-opaqueDarkOrange`), **modified** by Thanos Athanasopoulos (2026) with `scripts/internal/make-kvantum-orange.py` (blue accents made orange). |
| Icon themes: Breeze, Papirus, Papirus Dark, Adwaita, Yaru, Tela, Fluent, Colloid, Qogir, WhiteSur, elementary, Papirus Orange, WhiteSur Dark, WhiteSur Orange, WhiteSur Dark Orange, and Readable versions of nine of them | see [the list](third_party/icon-themes/README.md) | LGPL-3.0-or-later, GPL-3.0, CC-BY-SA (per theme) | Each theme's authors (files in each theme folder) | Subsets of unmodified icons, except Papirus Orange: a copy of the Papirus subset recoloured to a pale orange by `scripts/internal/update-icon-themes.py` (modified by Thanos Athanasopoulos, 2026; same licence as Papirus), and WhiteSur Dark: the WhiteSur subset with its action icons recoloured as WhiteSur's own installer does for its dark variant (`#363636` to `#dedede`; same licence as WhiteSur), and WhiteSur Orange and WhiteSur Dark Orange: those two recoloured like Papirus Orange, and the Readable versions (folders ending in `-Readable`): copies whose dark one-colour icons are a middle grey, a few of them with a pale filling or a paler front, made by the same script (modified by Thanos Athanasopoulos, 2026; same licence as their originals). Each folder keeps its upstream licence and author files; `index.theme` is generated for the subset. |
| [BIP 39 English word list](https://github.com/trezor/python-mnemonic) | 2048 words | MIT | Pavol Rusnak and contributors | In `third_party/bip39-words/`, unmodified ([LICENSE](third_party/bip39-words/LICENSE)): the words of generated passphrases (**Network Tools → Passwords and UUIDs**). |

The OpsRemote application icon (`packaging/icons/opsremote.svg` and the files
made from it) is original artwork by Thanos Athanasopoulos, under the same
GPL-3.0-or-later licence as the program.

## In the release packages

The packages also include these libraries, dynamically linked. They are
unmodified, except Qt, FreeRDP on Windows and LibVNCServer, as marked below.
They are built from the pinned sources in `packaging/*/Dockerfile`, or taken
from the AlmaLinux 9 (Linux) and Fedora MinGW (Windows) packages; for macOS (Intel),
everything is built from the projects' own archives (`scripts/internal/build-qt-macos.sh`,
`build-deps-macos.sh`). Every package carries the full licence
texts in `licenses/<platform>/`.

| Component | Licence | Use |
|---|---|---|
| [Qt 6](https://www.qt.io) (Base, SVG, Serial Port, Wayland, image formats) | LGPL-3.0 | User interface. On Windows, `Qt6Core.dll` is **modified** by Thanos Athanasopoulos (2026): Fedora's MinGW Qt base package rebuilt with the patches in [packaging/qt/patches](packaging/qt/patches) (a fix for a fault each time a thread ends; see the patch). On Linux, `libQt6Core` and `libQt6Network` are **modified** the same way: AlmaLinux's Qt base package rebuilt with Qt's published security fixes, listed in [packaging/qt-linux/OPSREMOTE-CHANGES.md](packaging/qt-linux/OPSREMOTE-CHANGES.md). On macOS, Qt 6.8.5 is built from Qt's archives with the same fixes (one backported to 6.8: [packaging/qt-macos/OPSREMOTE-CHANGES.md](packaging/qt-macos/OPSREMOTE-CHANGES.md)), so `QtCore` and `QtNetwork` are **modified** there too. |
| [FreeRDP](https://www.freerdp.com) 3.34.2, on Windows **modified**: one upstream fix from 3.35.0 applied ([packaging/freerdp](packaging/freerdp/OPSREMOTE-CHANGES.md)) | Apache-2.0 | Remote desktop (RDP) |
| [LibVNCServer](https://libvnc.github.io)'s libvncclient 0.9.15, **modified**: four upstream security fixes applied, and certificates checked by IP address too ([packaging/libvncserver](packaging/libvncserver/OPSREMOTE-CHANGES.md)) | GPL-2.0-or-later | VNC |
| [libssh](https://www.libssh.org) 0.12.2 | LGPL-2.1-or-later | SSH and SFTP |
| [libfido2](https://developers.yubico.com/libfido2/) (1.17.0 on Windows) | BSD-2-Clause | FIDO2 security keys for SSH |
| [libcbor](https://github.com/PJK/libcbor) (0.14.1 on Windows) | MIT | Used by libfido2 |
| [MIT Kerberos](https://web.mit.edu/kerberos/) (Linux) | MIT-style (see `licenses/`) | Kerberos (GSSAPI) logons for SSH |
| [OpenSSL](https://www.openssl.org) (3.5.9 on Windows and macOS, built from the release; Linux: AlmaLinux's 3) | Apache-2.0 | TLS and cryptography |
| [libsodium](https://libsodium.org) | ISC | Credential vault encryption |
| [yaml-cpp](https://github.com/jbeder/yaml-cpp) 0.9.0 | MIT | Settings files |
| [zstd](https://facebook.github.io/zstd/) 1.5.7 | BSD-3-Clause | Unpacking the program at startup |
| [libglvnd](https://gitlab.freedesktop.org/glvnd/libglvnd)'s libOpenGL (Linux) | MIT-style (see `licenses/`) | Used only where the system has none |
| [zlib](https://zlib.net) | Zlib | Compression |
| [libjpeg-turbo](https://libjpeg-turbo.org) | IJG, BSD-3-Clause, Zlib | VNC JPEG decoding |
| [utf8proc](https://github.com/JuliaStrings/utf8proc) (Windows) | MIT | Character widths in the terminal |
| [ICU](https://icu.unicode.org) (Linux) | Unicode-3.0 | Text handling for Qt |
| GCC runtime and MinGW-w64 libraries (Windows) | GPL-3.0 with the GCC Runtime Library Exception; MIT and ZPL-2.1 | C/C++ runtime |
| Further dependencies of the above (for example FreeType, HarfBuzz, libpng, PCRE2, GLib, D-Bus, xkbcommon) | Various open-source licences | See `licenses/<platform>/` in the package |

## Source code

- **OpsRemote:** the complete source, including the modified QTermWidget and Kvantum, is
  in this repository. Each release is built from a tagged commit.
- **Libraries built from source** (FreeRDP, LibVNCServer, zstd, libssh; on
  Linux also yaml-cpp; on Windows also OpenSSL, libcbor, libfido2 and utf8proc): the Dockerfiles in `packaging/` list the exact
  upstream archives with their SHA-256 checksums, and each release's source
  archive (`OpsRemote-<version>-source.tar.xz`, made by
  `scripts/internal/make-source-archive.sh`) contains them.
- **Patched Qt (Windows):** Fedora's source package for the Qt version shown
  in `DISTRIBUTION-PACKAGES.txt`, plus the patches in `packaging/qt/patches`,
  rebuilt by `scripts/internal/build-qt-windows.sh`.
- **Patched Qt (Linux):** AlmaLinux's source package for the Qt version shown
  in `DISTRIBUTION-PACKAGES.txt`, plus the patches in `packaging/qt-linux/patches`,
  rebuilt by `scripts/internal/build-qt-linux.sh`.
- **Patched Qt (macOS):** Qt's own source archives (versions and checksums in
  `scripts/internal/build-qt-macos.sh`), plus the patches in
  `packaging/qt-linux/patches`, replaced by `packaging/qt-macos/patches` where
  Qt 6.8 needs a backport, built by that script.
- **Other libraries on macOS** (OpenSSL, libssh, libsodium, yaml-cpp, libjpeg-turbo):
  `scripts/internal/build-deps-macos.sh` lists the archives, versions and
  checksums, partly from the Dockerfiles, and builds them unmodified.
- **Libraries from distribution packages** (Qt, OpenSSL on Linux, and the rest): each
  package lists them with their exact source packages in
  `licenses/<platform>/DISTRIBUTION-PACKAGES.txt`. Their sources are published
  by AlmaLinux and Fedora. `SOURCES.txt` in the package also carries a written
  offer to provide any of these sources for at least three years.
- **Replacing libraries:** Qt and the other LGPL libraries are separate shared
  libraries in the package (`lib/` on Linux, next to `OpsRemote.exe` on
  Windows, `OpsRemote.app/Contents/Frameworks` on macOS), so you can replace
  them with your own builds.
