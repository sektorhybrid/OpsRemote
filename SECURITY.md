# Security

OpsRemote holds passwords and opens servers. If you find a way to abuse it, please tell us before you tell everybody.

## Reporting a vulnerability

Open a [private report](https://github.com/sektorhybrid/OpsRemote/security/advisories/new) (or choose **Report a vulnerability** on the [Security tab of the repository](https://github.com/sektorhybrid/OpsRemote/security)). It needs a GitHub account. Only you and the maintainer see the report until it is published. Please do not open a public issue for it.

What helps:

- the version of OpsRemote (**Help → About OpsRemote**) and your system,
- what an attacker needs (a hostile server, a file you are asked to open, another user on the same computer) and what they get,
- the steps to repeat it, or a file or script that shows it. Leave out real passwords, keys and addresses.

You will be told whether it is confirmed and when a fixed version is out. If you wish, the release notes name you.

## Which versions are fixed

The newest release. Fixes are not made for older ones; your sessions and settings carry over when you update.

## What counts

- Yes: anything a server, a file, a web page or another user of the computer can make OpsRemote do against you. Passwords or keys that can be read by others. Checks of certificates or host keys that can be avoided.
- Yes: a vulnerability in a bundled library that OpsRemote really uses. The bundled libraries are in [THIRD_PARTY.md](THIRD_PARTY.md).
- No: what somebody can do who already controls your user account, and servers that are themselves badly configured.

How OpsRemote is checked before each release: [How OpsRemote is tested and released](docs/quality.md).
