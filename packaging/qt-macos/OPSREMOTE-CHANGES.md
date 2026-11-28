# OpsRemote changes to Qt base (macOS)

The macOS build uses Qt 6.8.5 LTS (LGPL-3.0), built from Qt's source
(`scripts/internal/build-qt-macos.sh`): the newest Qt line that builds with
the macOS 14 SDK and runs on macOS 12 and newer. Qt 6.8.5 has none of
Qt's 2026 security fixes, so the build adds the same patches as the Linux
package (`packaging/qt-linux/patches`, described in
`packaging/qt-linux/OPSREMOTE-CHANGES.md`). Where a patch does not apply to
6.8, a backport with the same file name is in `patches/` here and is used
instead. Modified for OpsRemote by Thanos Athanasopoulos in 2026, as the
licence requires changed files to state.

| Patch | From | Fixes |
|---|---|---|
| `0001-CVE-2026-76151-network-cache-control.patch` | Linux's 0001, backported | Over-read of a `Cache-Control` header from a web server (CVE-2026-76151). The same `int` → `qsizetype` changes; in 6.8 `nextField()` returns `QPair`, so the cookie hunks' context differs |

The other seven Linux patches apply to 6.8.5 unchanged. This folder goes
when the macOS build moves to a Qt that contains the fixes.
