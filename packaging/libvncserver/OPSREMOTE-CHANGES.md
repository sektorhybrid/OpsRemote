# OpsRemote changes to LibVNCServer

OpsRemote builds libvncclient from the official LibVNCServer 0.9.15 release
(GPL-2.0-or-later; version and checksum in `packaging/linux/Dockerfile` and
`packaging/windows/Dockerfile`), with nine security fixes from upstream's
own repository applied, because no release contains them yet. Modified for
OpsRemote by Thanos Athanasopoulos in 2026, as the GPL requires changed
files to state. The fourth patch is OpsRemote's own; the others are
upstream commits, unchanged except the eighth. All are in `patches/`.

| Patch | Upstream commit | Fixes |
|---|---|---|
| `0001-libvncclient-ultrazip-subrectangle-bounds.patch` | `009008e` (2026-03-22) | Heap out-of-bounds read in UltraZip decoding (GHSA-87q7-v983-qwcj) |
| `0002-libvncclient-tight-gradient-overflow.patch` | `5b27054` (2026-05-06) | Heap and stack out-of-bounds writes in Tight gradient decoding (CVE-2026-44988, GHSA-jcc5-8wj4-7c58) |
| `0003-libvncclient-tight-too-many-rows.patch` | `540332b` (2026-05-29) | Heap out-of-bounds write when Tight decompresses more rows than the rectangle has (CVE-2026-50538, GHSA-v9pm-47h4-jcq8) |
| `0004-libvncclient-certificate-by-address.patch` | none (OpsRemote, 2026-12-25) | A server reached by IP address was refused even when its certificate names that address: the address was compared as a host name. It is now compared with the certificate's addresses; names are checked as before |
| `0005-libvncclient-ultrazip-size-overflow.patch` | `f4c8796` (2026-11-05) | A size that overflows in UltraZip decoding: the program crashes (GHSA-jmjf-v7xp-2m4f, GHSA-q4cx-772p-wppx) |
| `0006-libvncclient-zrle-raw-tile-length.patch` | `ce30cef` (2026-12-07) | A raw ZRLE tile longer than what the server sent is read out of bounds |
| `0007-libvncclient-clipboard-length.patch` | `eb17538` (2026-12-11) | The length of a clipboard text could be used without having been received; the same commit's change to the server part is not built |
| `0008-libvncclient-tight-jpeg-16bit.patch` | `8783602` (2026-12-14), backported | Heap out-of-bounds write with a large JPEG rectangle in 16-bit colour; one logging call named as in 0.9.15 |
| `0009-libvncclient-zrle-palette-size.patch` | `4d7ec8c` (2026-12-19) | A ZRLE palette size that does not exist is read out of bounds |
| `0010-libvncclient-trle-run-lengths.patch` | `583c971` (2026-12-18) | Heap out-of-bounds write in TRLE decoding (GHSA-rf6f-xrv2-9p7h) |

A malicious VNC server could trigger each of the nine. The files
changed are `src/libvncclient/ultra.c`, `src/libvncclient/tight.c`,
`src/libvncclient/zrle.c`, `src/libvncclient/trle.c`,
`src/libvncclient/rfbclient.c`, `src/libvncserver/rfbserver.c`,
`include/rfb/rfbclient.h` (a named constant only) and
`src/libvncclient/tls_openssl.c`. When a LibVNCServer release includes a
fix, its patch is dropped.
