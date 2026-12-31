# Portable data

Back to the [README](../README.md).

Everything of yours (sessions, preferences, the vault and known hosts) is kept in the `settings/` folder next to the program. On macOS (Intel) it is next to `OpsRemote.app`, never inside it: that would break the app's signature. The three programs share this folder, so it can travel on a USB stick and be used on each system.

## What is in `settings/`

| File or folder | Holds |
|---|---|
| `sessions.yaml` | Your sessions and folders. Never contains passwords |
| `settings.yaml` | Preferences |
| `credentials.vault` | Saved passwords, encrypted |
| `known_hosts` | Trusted SSH host keys |
| `rdp/` | Trusted remote desktop certificates |
| `keys/` | SSH keys |
| `scripts/` | Saved scripts, one file each, with `# OpsRemote-…` lines at the top |
| `kube/` | Kubernetes credentials kept as files, listed in `credentials.yaml` (encrypted ones are in the vault or the system's store) |
| `tunnels.yaml`, `looks.yaml`, `http-requests.yaml` | SSH tunnels, looks of your own, saved HTTP requests |
| `quick-connect.yaml`, `recent-sessions.yaml` | Recent targets and sessions |
| `deleted-sessions.yaml` | Name, protocol, server, port and user of deleted sessions whose password is still kept: shown on the Passwords page, and a session made again gets its password back; no passwords |
| `color-schemes/`, `Kvantum/` | Colour schemes and themes you added |
| `logs/` | Logs, including problems at start (`launcher.log`) |

Some of these appear only once you use the feature. Backups made in **Preferences → Data & backup** go to the `backups/` folder beside `settings/`.

**The vault** is encrypted with XChaCha20-Poly1305 under a 256-bit key derived from your master password by Argon2id (256 MB of memory by default; see [Security](features.md#security)). Copying the folder copies it still encrypted. Since 0.7.0 the file records its key strength. Versions before 0.7.0 cannot open it; the first upgrade keeps the old file as `credentials.v1.vault`.

**Files from older versions** are taken over by themselves: `settings/sessions.json` and older session files are imported on the first start (the JSON file stays as a backup). Exported sessions never include passwords. Temporary kubeconfigs for a token or certificate log-on are private files, removed once kubectl has read them.

## How the program starts

On Linux and Windows the program is stored compressed, in the `compressed/` folder, to keep the package small. Start `OpsRemote` (Linux) or `OpsRemote.exe` (Windows): it unpacks the program into the `runtime/` folder next to it, which takes a few seconds. The scripts in `legacy/` do the same and are kept as fallbacks.

When OpsRemote closes, the unpacked copy is removed, also after a crash, unless another OpsRemote window still runs from it. Turn off **Preferences → Data & backup → Backups → Remove the unpacked program when closing** to keep it for quicker starts. A copy left behind, after a power cut for example, is checked at the next start and repaired or unpacked again. `settings/` is never touched by any of this.

`OpsRemote.app` (macOS, Intel) is stored as it is, since macOS checks an app's signature where it lies. When macOS runs a downloaded copy from a temporary place of its own (it does so until the first **Open**), OpsRemote still finds the folder the app was unpacked in.
