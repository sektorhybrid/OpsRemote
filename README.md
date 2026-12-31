# OpsRemote

**Your whole remote-access toolkit in one portable folder, for Linux, Windows and macOS (Intel).**

[![Platforms: Linux, Windows, macOS (Intel)](https://img.shields.io/badge/platforms-Linux%20%7C%20Windows%20%7C%20macOS%20(Intel)-informational)](#download)
[![Latest release](https://img.shields.io/github/v/release/sektorhybrid/OpsRemote?include_prereleases&label=release)](https://github.com/sektorhybrid/OpsRemote/releases)
[![Licence: GPL-3.0-or-later](https://img.shields.io/badge/licence-GPL--3.0--or--later-blue)](LICENSE)

![OpsRemote on Linux, in Mojave Dark Orange: session tree with status dots and an SSH terminal running htop over a post-quantum connection](docs/screenshots/00-main-window-linux.png)

## What is OpsRemote?

OpsRemote puts local terminals, SSH with file transfer, remote desktop (RDP), VNC, SSH tunnels and network tools into one window. It runs straight from a folder or a USB stick: nothing to install, no administrator rights. One download holds the programs for **Linux, Windows and macOS (Intel)**, side by side, sharing one `settings/` folder: plug the same stick into a Linux laptop, a Windows workstation or an Intel Mac, and your sessions, preferences and encrypted passwords are already there.

- **One package, three systems.** Linux, Windows and macOS (Intel) in one folder; a session saved on one system opens on the others.
- **Everything in tabs.** SSH, SFTP, FTP, RDP, VNC, Telnet, serial, containers and local shells open next to each other and split into panes, with a files panel for the server you are on.
- **Your passwords stay yours.** An encrypted vault that travels with the folder (Argon2id + XChaCha20-Poly1305), or the system's own store: Windows Credential Manager, the macOS keychain or the Linux keyring.
- **Native and open.** A fast Qt program, not a web page in a window. Free software under the GPL, and every release ships its complete source.
- **Tested before every release.** On several operating systems, against real servers, with security reviews: [how OpsRemote is tested and released](docs/quality.md).

## Download

Download the package from the [releases](https://github.com/sektorhybrid/OpsRemote/releases): one archive for all three systems. Extract it anywhere you can write, such as a folder of your own or a USB stick (exFAT, the usual format for a stick shared by Windows and Mac, works), then start the program for your system:

| System | Start | Needs |
|---|---|---|
| **Linux** | `OpsRemote` | 64-bit, glibc 2.34 or newer (RHEL/Alma/Rocky 9 and 10, Ubuntu 22.04+, Debian 12+, current Fedora and Arch), an X11 or Wayland desktop |
| **Windows** | `OpsRemote.exe` | 64-bit Windows 10 (1809) or 11 |
| **macOS (Intel)** | `OpsRemote.app` | macOS 12 or newer on a Mac with an Intel processor. Tested on macOS 14 (Sonoma) and 15 (Sequoia); macOS 12 and 13 are expected to work but are untested. Apple silicon (M1 and later) is not supported yet: it may run through Rosetta 2, untested. |

**First start on macOS (Intel):** OpsRemote is not signed by an Apple developer account, so macOS says it cannot check it. Control-click `OpsRemote.app`, choose **Open**, then **Open** again (macOS 14 and newer: **System Settings → Privacy & Security → Open Anyway**). Keep the folder somewhere macOS does not ask about, such as `~/Applications/OpsRemote` or a USB stick, rather than Desktop, Documents or Downloads.

On Linux and Windows, OpsRemote unpacks its program when it starts, which takes a few seconds, and removes the unpacked copy when it closes. For quicker starts, turn off **Preferences → Data & backup → Backups → Remove the unpacked program when closing**. Your sessions, preferences and vault stay in the package's `settings/` folder, shared by all three systems.

**Upgrading from a version before 0.7.0:** the first time you unlock the password vault, it is upgraded to a stronger key. Update OpsRemote on every computer that uses the same `settings/` folder: an older version then says **"The credential vault file is invalid."** The vault is not damaged; that version simply cannot read the new format. The previous file is kept as `settings/credentials.v1.vault`, should you need it there (passwords saved after the upgrade are not in it).

## Features

- **One window for every connection:** SSH (with certificates, security keys and Kerberos), SFTP/SCP, FTP/FTPS, RDP, VNC, Telnet, serial, Mosh, Rlogin/RSH and XDMCP. All open in tabs, which can be split into panes.
- **Sessions in folders:** each host has a live status dot, plus search, Pinned and Recent. Import from `~/.ssh/config`, PuTTY, MobaXterm, mRemoteNG and Remmina.
- **Files pane:** browse the active SSH tab's server, drag and drop, sync folders, edit remote files, and use safe uploads.
- **SSH tunnels:** Local, Remote, SOCKS, Reverse SOCKS, Socket and HTTP proxy forwards. Each tunnel is shown as a diagram with live state, traffic and checks. Jump hosts can be chained.
- **Remote desktop:** dynamic resolution, high-DPI, clipboard and files, drives, sound, printers, RD Gateway and full screen.
- **Automation:** login scripts and triggers, saved scripts run in a tab or on many hosts, and Commands and Scripts tabs next to Sessions and Files.
- **Local and containers:** local shells, WSL, Docker and Kubernetes shells as saved sessions, here or on an SSH server.
- **Tools:** run a command or a saved script on many hosts, multi-exec and broadcast, recordings, SSH key and Kubernetes credential managers, local TFTP and HTTP servers. 26 network tools, from this computer or from a server you are connected to: ping, mtr, port scan, DNS, whois, certificates, SNMP, iperf3, HTTP requests and more.
- **Secure passwords:** an encrypted, portable vault (Argon2id + XChaCha20-Poly1305) or the system credential store.
- **Looks:** ready-made themes (light, dark, macOS-like WhiteSur and Mojave, Nord, Dracula and more), 89 terminal colour schemes and 24 icon themes. You can save looks of your own.
- **Portable:** Linux, Windows and macOS (Intel) in one folder, sharing the same `settings/`.

The full list, with what differs per system, is in **[docs/features.md](docs/features.md)**.

## Security

OpsRemote is built on established, open cryptography and tells you plainly how each connection is protected.

- **Post-quantum SSH.** SSH, SFTP and SCP prefer the hybrid post-quantum key exchanges ML-KEM (`mlkem768x25519-sha256`) and sntrup761 whenever the server offers them (OpenSSH 9.9 and newer for ML-KEM), so recorded traffic stays protected against future quantum computers. Older servers fall back to Curve25519.
- **Modern ciphers.** SSH sessions use authenticated encryption such as ChaCha20-Poly1305 or AES-256-GCM; RDP and FTPS use TLS with certificate checks you confirm before trusting a new server.
- **A 256-bit encrypted vault.** Saved passwords are encrypted with XChaCha20-Poly1305 under a 256-bit key derived from your master password with Argon2id, set by default to use 256 MB of memory so that guessing the password from a stolen copy is slow and costly. The master password is never stored. You can also use the system's own store instead (Windows Credential Manager, the macOS keychain, the Linux keyring).
- **See what you are connected with.** Each tab can show its key exchange, cipher, and host key or certificate, in the tab's tooltip, the status bar or a Connection Info window. Unencrypted protocols such as Telnet and plain FTP are marked as such.
- **Careful with secrets.** Passwords and scripts reach servers through private files, never in command lines other users could read; settings and secrets on disk are readable only by you. Security keys (FIDO), SSH certificates and Kerberos are supported.

Details are in [docs/features.md](docs/features.md#security). Found a vulnerability? [How to report it](SECURITY.md).

## Quality and testing

Testing is part of how OpsRemote is made, not a last step. Every version goes through the same in-depth procedure, on several operating systems, and **a failed check stops the release** until its cause is found and fixed. The aim is a version you can rely on for daily work, without surprises.

- **Real servers, not mocks.** Automated tests connect to real SSH, SFTP, FTP/FTPS, RDP, VNC, Telnet and Rlogin servers and check what a user would: file transfers with checksums, clipboard and keyboard handling, reconnecting after a network drop, and how each connection is protected.
- **Linux, Windows and macOS (Intel).** Each release build is checked on several operating systems before it is released, with the main scenarios run on each.
- **Tests that grow with every fix.** When a fault is found, we look for its cause and, wherever it can be checked automatically, add a test so that it does not come back.
- **Memory and undefined-behaviour checks.** The test suite also runs on a build instrumented with AddressSanitizer and UndefinedBehaviorSanitizer, so memory errors are caught where they happen.
- **Security reviews every release.** OpsRemote's own code is reviewed for security before each release, and every bundled library is checked against published vulnerabilities, with updates verified against their authors' signing keys before they are used.
- **Your settings keep working.** Every change to a saved setting comes with tested upgrade steps, and saved sessions, passwords and preferences carry over from earlier versions.

The whole path of a version, the systems it is tested on and the known limits: [How OpsRemote is tested and released](docs/quality.md).

## Screenshots

| | |
|---|---|
| ![Main window on Windows, in a light look](docs/screenshots/01-main-window-windows.png) Main window on Windows (light) | ![Split terminals in Nord](docs/screenshots/02-split-terminals-linux.png) Split terminals on one server (Nord) |
| ![Files of the server beside its terminal, on macOS](docs/screenshots/03-files-beside-terminal-macos.png) Files next to the terminal, on macOS (Mojave Orange) | ![Preferences, Looks: the list of themes with their flavors](docs/screenshots/04-looks-macos.png) Themes and their flavors: Preferences → Appearance → Looks (Mojave) |
| ![OpsRemote with a see-through window over a picture of mountains](docs/screenshots/05-see-through-linux.png) See-through windows | ![Remote desktop to Windows 11 in Mojave Dark Orange](docs/screenshots/06-rdp-windows-desktop-linux.png) Remote desktop to Windows 11 (Mojave Dark Orange) |
| ![VNC to a Linux desktop in Mojave Dark Orange](docs/screenshots/07-vnc-linux-desktop-linux.png) VNC to a Linux desktop (Mojave Dark Orange) | ![Network Tools: ping with a graph of the answer times](docs/screenshots/08-ping-macos.png) Network Tools: ping with a graph (WhiteSur) |
| ![SSH Tunnels window with the route of a tunnel, in OpsRemote Dark](docs/screenshots/09-ssh-tunnels-windows.png) SSH tunnels with live state (OpsRemote Dark) | ![Run Command on Hosts with the results of three servers, in Solarized](docs/screenshots/10-run-on-hosts-windows.png) One command on many hosts (Solarized) |
| ![Downloads from three servers, one paused and two done, in Arc Dark](docs/screenshots/11-downloads-dark-linux.png) Downloads from several servers at once, with pause (Arc Dark) | ![The same downloads in the light Arc look](docs/screenshots/12-downloads-light-linux.png) The same in a light look (Arc) |

## Documentation

| Page | What's in it |
|---|---|
| [What's new](docs/changes.md) | The changes of each version |
| [Features](docs/features.md) | Every feature in detail |
| [Testing and releases](docs/quality.md) | How each version is tested, checked for security and released |
| [Security](SECURITY.md) | How to report a vulnerability in private, and which versions are fixed |
| [Portable data](docs/portable-data.md) | Where sessions, preferences, the vault and host keys are kept |
| [Building](docs/building.md) | How to build OpsRemote from source |
| [Third-party components](THIRD_PARTY.md) | Bundled components and their licences |

## Licence

OpsRemote is © 2026 Thanos Athanasopoulos and is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License or (at your option) any later version. It comes with ABSOLUTELY NO WARRANTY, to the extent permitted by law. See [LICENSE](LICENSE).

It includes and bundles third-party components under their own compatible licences, including modified copies of QTermWidget and Kvantum. See [THIRD_PARTY.md](THIRD_PARTY.md). Release packages carry every component's licence text in `licenses/`, and `SOURCES.txt` says where the source of everything in them is.

---

[@sektorhybrid](https://github.com/sektorhybrid) with development assistance from Claude and Codex.
