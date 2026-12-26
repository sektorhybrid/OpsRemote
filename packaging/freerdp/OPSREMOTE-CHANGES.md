# OpsRemote changes to FreeRDP

OpsRemote builds FreeRDP from its official 3.34.2 release (Apache-2.0;
version and checksum in `packaging/linux/Dockerfile` and
`packaging/windows/Dockerfile`). For Windows, one fix from upstream's own
repository is applied, because it is only in a later release. Modified for
OpsRemote by Thanos Athanasopoulos in 2026, as the licence requires changed
files to state. The Linux and macOS packages use the release unchanged: the
file concerned is only compiled for Windows. The patch is in `patches/`.

| Patch | Upstream commit | Fixes |
|---|---|---|
| `0001-media-foundation-wait-for-picture.patch` | `d69285e30e` and `97a99e79bd` (2026-12-14, in 3.35.0), carried over by hand | Windows' H.264 decoder answers "need more input" while it is still decoding. FreeRDP took that for "no picture": a remote desktop could stay white until something changed on it, or show every change one update late. It now waits for the picture, up to 200 ms |

The file changed is `libfreerdp/codec/h264_mf.c`. The patch is dropped when
OpsRemote moves to FreeRDP 3.35.0 or later.
