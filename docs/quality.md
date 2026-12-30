# How OpsRemote is tested and released

OpsRemote holds your passwords and opens your servers, so every version follows the same path before it is released. **A failed check stops the release** until its cause is found and fixed.

## The path of a version

```
 Change → Tests → Reviews → Build → Package check → Tests on several systems → Release
   ↑        |        |                    |                    |
   └────────┴────────┴── a fault: find ───┴────────────────────┘
                         the cause, fix
```

A fix goes back to the start and takes the whole path again. The finished package is never patched by hand.

## Tested systems

| Family | Tested on | Expected to work, untested |
|---|---|---|
| **Linux** | Arch, Rocky Linux 9 and 10 | Other 64-bit distributions with glibc 2.34 or newer (Ubuntu 22.04+, Debian 12+, Fedora, RHEL, Alma) |
| **Windows** | Windows 11 | Windows 10 (1809 or newer) |
| **macOS (Intel)** | macOS 14 and 15 | macOS 12 and 13. Macs with Apple silicon (M1 and later) may run it through Rosetta 2 |

Rosetta 2 is Apple's layer for running Intel apps on Apple silicon. macOS offers to install it the first time you open an Intel app.

## What is tested

The largest set of automated tests runs on Linux. The main scenarios are then repeated on Windows and macOS (Intel) with the finished package.

- **Connections:** real SSH, SFTP, FTP/FTPS, RDP, VNC, Telnet and Rlogin servers, not simulated ones. Also connections through a proxy or a jump host.
- **When things go wrong:** refused connections, servers that never answer, network drops and reconnecting, unknown or wrong certificates.
- **Files:** transfers are compared by checksum.
- **Daily use:** keyboard, clipboard, copy and paste, session list, saved passwords.
- **Windows and dialogs:** checked for cut-off text and missing icons, in light, dark and custom looks.
- **Starting:** first start, damaged or missing program files, a full disk.
- **Your settings:** settings from earlier versions are upgraded in tests, so your sessions and preferences carry over.

**In numbers (version 0.7.1):** more than 200 automated checks on Linux, repeated with memory-error detection, and more than 130 on the finished package on each of Linux, Windows 11, macOS 14 and macOS 15. One check can cover a lot: the layout check alone goes through every Preferences page and session type, about 1,800 fields.

## Security checks

- **Our own code** is reviewed for security before a release: how passwords are handled, how certificates are checked, and what a server could send to do harm.
- **Three analysis programs** (Clang's analyzer, Clazy and the compiler's own warnings) read all of the code; every message is looked at.
- **Made-up answers:** the parts that read what a server sends (DNS, SNMP, TLS, SSH) are fed millions of damaged and forged messages.
- **Bundled libraries** are checked against published vulnerabilities, from a complete list of what each package contains. Each one found is judged for whether it affects OpsRemote, then handled by an update or a patch where needed.
- **Library updates** are verified with their authors' signing keys before they are used.
- **Memory errors:** the automated tests also run on a build with AddressSanitizer and UndefinedBehaviorSanitizer, which report memory errors where they happen.
- **Found something?** [How to report it](../SECURITY.md).
- **Changes to other projects' code** are public, with the reason for each: see [Third-party components](../THIRD_PARTY.md).

## The package

The package you download is the one that was tested. Before those tests, it is checked that:

- every system's program comes from the same build,
- each program carries the intended library versions,
- the macOS app's signature is intact.

Every release lists SHA-256 checksums. To check your download on Linux, in the folder that holds it and the release's `.sha256` file:

```bash
sha256sum -c --ignore-missing OpsRemote-*.sha256
```

On Windows, run `Get-FileHash <file>` in PowerShell and compare the result with the release page.

## When a fault is found

1. We look for the cause before changing anything.
2. We fix the cause, not only what was visible.
3. Wherever it can be checked automatically, we add a test so that it does not come back.

## Known limits

- No test covers every server, desktop and network. The systems listed as untested above really are untested.
- The macOS app is not signed by an Apple developer account, so macOS warns at the first start. The [README](../README.md#download) shows how to open it.

## Report a problem

Open an [issue on GitHub](https://github.com/sektorhybrid/OpsRemote/issues) with your OpsRemote version, your system and what you did. Please leave out passwords, server names and addresses.

A **security problem** goes into a [private report](https://github.com/sektorhybrid/OpsRemote/security/advisories/new) instead, which only you and the maintainer see: [how to report it](../SECURITY.md).
