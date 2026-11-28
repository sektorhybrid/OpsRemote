#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# Makes a self-signed code-signing certificate ("OpsRemote Local Signing",
# 10 years) for test builds on this Mac, in a keychain of its own whose
# random password is kept in ~/.opsremote-signing-pass (owner-only), so
# make-bundle-macos.sh can sign over SSH. No Apple account: the builds are
# not notarized, but every build has the same identity, so macOS keeps the
# keychain and privacy permissions given to an earlier one. Run once, on the
# Mac.
# Undo: security delete-keychain ~/Library/Keychains/opsremote-signing.keychain-db
#       && rm ~/.opsremote-signing-pass
set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=lib/errors.sh
source "${PROJECT_DIR}/scripts/internal/lib/errors.sh"
KEYCHAIN="${HOME}/Library/Keychains/opsremote-signing.keychain-db"
PASSWORD_FILE="${HOME}/.opsremote-signing-pass"

main() {
    local work password
    if [[ -e "${KEYCHAIN}" ]]; then
        echo "Already made: ${KEYCHAIN}"
        return 0
    fi
    work="$(mktemp -d)"
    on_exit_remove "${work}"
    (umask 077 && openssl rand -hex 24 > "${PASSWORD_FILE}")
    password="$(cat "${PASSWORD_FILE}")"
    cat > "${work}/cert.cnf" <<EOF
[req]
distinguished_name=dn
x509_extensions=ext
prompt=no
[dn]
CN=OpsRemote Local Signing
[ext]
basicConstraints=critical,CA:false
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,codeSigning
EOF
    # macOS's own openssl (LibreSSL): its PKCS#12 files are the ones
    # security import reads.
    /usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -days 3650 -config "${work}/cert.cnf" \
        -keyout "${work}/key.pem" -out "${work}/cert.pem" 2>/dev/null
    /usr/bin/openssl pkcs12 -export -inkey "${work}/key.pem" -in "${work}/cert.pem" \
        -out "${work}/identity.p12" -passout pass:import 2>/dev/null
    security create-keychain -p "${password}" "${KEYCHAIN}"
    security set-keychain-settings "${KEYCHAIN}" # never locks by itself
    security unlock-keychain -p "${password}" "${KEYCHAIN}"
    security import "${work}/identity.p12" -k "${KEYCHAIN}" -P import -T /usr/bin/codesign
    # codesign may use the key without asking (no one answers over SSH).
    security set-key-partition-list -S apple-tool:,apple: -s -k "${password}" "${KEYCHAIN}" >/dev/null
    # codesign finds identities only in the user's keychain search list.
    local list=()
    while IFS= read -r line; do
        line="${line#"${line%%[![:space:]]*}"}"
        list+=("${line//\"/}")
    done < <(security list-keychains -d user)
    security list-keychains -d user -s ${list[@]+"${list[@]}"} "${KEYCHAIN}"
    security find-identity -p codesigning "${KEYCHAIN}"
}

main "$@"
