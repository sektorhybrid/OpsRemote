// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
//
// The credential vault file: PTVAULT1 files (before 0.7.0, written here the
// way that version did) still open and are re-keyed to PTVAULT2 with the
// wanted strength, keeping credentials.v1.vault; the strength byte is
// authenticated; both strengths round-trip. Run with ctest.

#include "credentialvault.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <sodium.h>

#include <cstdio>

#ifdef Q_OS_LINUX
#include <sys/resource.h>
#include <unistd.h>
#endif

// Only the vault store is used here.
namespace SystemCredentials {
bool isAvailable(QString *) { return false; }
QString read(const QString &, QString *) { return {}; }
bool write(const QString &, const QString &, QString *) { return false; }
bool remove(const QString &, QString *) { return true; }
QString name() { return QStringLiteral("none"); }
QStringList keys(QString *) { return {}; }
}

static int failures = 0;

static void check(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        ++failures;
}

static QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// A vault as OpsRemote 0.6.x / 0.7.0-rc wrote it: "PTVAULT1", salt, nonce,
// XChaCha20-Poly1305 with the magic as authenticated data, Argon2id interactive.
static void writeVersion1(const QString &path, const QByteArray &password, const QByteArray &yaml)
{
    unsigned char salt[crypto_pwhash_SALTBYTES];
    unsigned char nonce[crypto_aead_xchacha20poly1305_ietf_NPUBBYTES];
    unsigned char key[32];
    randombytes_buf(salt, sizeof salt);
    randombytes_buf(nonce, sizeof nonce);
    crypto_pwhash(key, sizeof key, password.constData(), password.size(), salt,
                  crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE,
                  crypto_pwhash_ALG_ARGON2ID13);
    QByteArray cipher(yaml.size() + crypto_aead_xchacha20poly1305_ietf_ABYTES, Qt::Uninitialized);
    unsigned long long length = 0;
    crypto_aead_xchacha20poly1305_ietf_encrypt(
        reinterpret_cast<unsigned char *>(cipher.data()), &length,
        reinterpret_cast<const unsigned char *>(yaml.constData()), yaml.size(),
        reinterpret_cast<const unsigned char *>("PTVAULT1"), 8, nullptr, nonce, key);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write("PTVAULT1");
    file.write(reinterpret_cast<const char *>(salt), sizeof salt);
    file.write(reinterpret_cast<const char *>(nonce), sizeof nonce);
    file.write(cipher.first(static_cast<qsizetype>(length)));
}

int main()
{
    if (sodium_init() < 0)
        return 2;
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("credentials.vault"));
    const auto copy = directory.filePath(QStringLiteral("credentials.v1.vault"));
    const auto password = QStringLiteral("correct horse");

    writeVersion1(path, password.toUtf8(), "session-a: secret-a\n");
    const auto original = readAll(path);
    {
        CredentialVault vault(path);
        vault.setWantedStrength(VaultStrength::Strong);
        check(!vault.unlock(QStringLiteral("wrong password")), "PTVAULT1: wrong password refused");
        check(readAll(path) == original, "PTVAULT1: untouched after a wrong password");
        check(vault.unlock(password), "PTVAULT1 opens");
        check(vault.passwordForSession(QStringLiteral("session-a")) == QStringLiteral("secret-a"),
              "PTVAULT1: entry read");
        check(vault.strength() == VaultStrength::Strong, "PTVAULT1: re-keyed to Strong");
    }
    check(readAll(copy) == original, "credentials.v1.vault is the old file");
#ifndef Q_OS_WIN
    // Qt adds the current user's bits to the owner's; group and others count.
    const auto others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
                        | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
    check((QFile::permissions(copy) & others) == 0, "credentials.v1.vault is owner-only (no group or others)");
#endif
    check(readAll(path).startsWith("PTVAULT2") && readAll(path).at(8) == 1,
          "saved as PTVAULT2, Strong");
    {
        CredentialVault vault(path);
        vault.setWantedStrength(VaultStrength::Strong);
        check(vault.unlock(password)
                  && vault.passwordForSession(QStringLiteral("session-a")) == QStringLiteral("secret-a"),
              "PTVAULT2 Strong reopens");
        vault.setWantedStrength(VaultStrength::Standard);
    }
    {
        CredentialVault vault(path);
        vault.setWantedStrength(VaultStrength::Standard);
        check(vault.unlock(password) && vault.strength() == VaultStrength::Standard,
              "Strong → Standard at unlock");
        check(readAll(path).at(8) == 0, "saved as Standard");
    }
    check(readAll(copy) == original, "credentials.v1.vault not overwritten later");

    // A changed strength byte: authenticated, so the vault does not open.
    auto tampered = readAll(path);
    tampered[8] = 1;
    {
        QFile file(path);
        if (file.open(QIODevice::WriteOnly))
            file.write(tampered);
    }
    {
        CredentialVault vault(path);
        check(!vault.unlock(password), "changed strength byte refused");
    }
    tampered[8] = 7;
    {
        QFile file(path);
        if (file.open(QIODevice::WriteOnly))
            file.write(tampered);
    }
    {
        QString error;
        CredentialVault vault(path);
        check(!vault.unlock(password, &error) && error.contains(QStringLiteral("invalid")),
              "unknown strength value: invalid file");
    }

#ifdef Q_OS_LINUX
    // Re-keying that fails says why, and the vault stays as it was.
    {
        QTemporaryDir other;
        const auto old = other.filePath(QStringLiteral("credentials.vault"));
        writeVersion1(old, password.toUtf8(), "session-a: secret-a\n");
        const auto before = readAll(old);
        const auto opensAsBefore = [&](CredentialVault &vault) {
            return vault.unlock(password) && vault.strength() == VaultStrength::Standard
                   && vault.passwordForSession(QStringLiteral("session-a")) == QStringLiteral("secret-a")
                   && readAll(old) == before;
        };
        CredentialVault vault(old);
        if (geteuid() != 0) { // root may write anywhere
            QFile::setPermissions(other.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner);
            check(opensAsBefore(vault), "no copy possible: opens as before");
            check(vault.upgradeProblem().contains(QStringLiteral("copy of the old vault")),
                  "no copy possible: says why");
            QFile::setPermissions(other.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                                    | QFileDevice::ExeOwner);
        }
        // Memory for Standard (64 MB) but not for Strong (256 MB).
        long pages = 0;
        if (std::FILE *statm = std::fopen("/proc/self/statm", "r")) {
            if (std::fscanf(statm, "%ld", &pages) != 1)
                pages = 0;
            std::fclose(statm);
        }
        rlimit limit{};
        getrlimit(RLIMIT_AS, &limit);
        const rlimit unlimited = limit;
        limit.rlim_cur = static_cast<rlim_t>(pages) * sysconf(_SC_PAGESIZE) + (160UL << 20);
        setrlimit(RLIMIT_AS, &limit);
        const bool opened = opensAsBefore(vault);
        const QString problem = vault.upgradeProblem();
        setrlimit(RLIMIT_AS, &unlimited);
        check(opened, "too little memory: opens as before");
        check(problem.contains(QStringLiteral("256 MB")), "too little memory: says why");
        check(vault.unlock(password) && vault.upgradeProblem().isEmpty()
                  && vault.strength() == VaultStrength::Strong,
              "enough memory again: upgraded, nothing to say");
    }
#endif

    // A new vault takes the wanted strength.
    const auto fresh = directory.filePath(QStringLiteral("new.vault"));
    {
        CredentialVault vault(fresh);
        vault.setWantedStrength(VaultStrength::Strong);
        check(vault.initialize(password) && vault.setPassword(QStringLiteral("b"), QStringLiteral("2")),
              "new vault");
        check(vault.changeMasterPassword(password, QStringLiteral("another password")),
              "master password changed");
    }
    {
        CredentialVault vault(fresh);
        check(vault.unlock(QStringLiteral("another password"))
                  && vault.passwordForSession(QStringLiteral("b")) == QStringLiteral("2")
                  && readAll(fresh).at(8) == 1,
              "new vault: Strong, entry kept after the password change");
    }

    // For Preferences → Passwords: the master password asked again, also of an
    // open vault, and one password taken out.
    {
        CredentialVault vault(fresh);
        QString error;
        check(vault.unlock(QStringLiteral("another password")) && vault.isMasterPassword(QStringLiteral("another password"), &error)
                  && !vault.isMasterPassword(password, &error) && !vault.isMasterPassword({}, &error) && vault.isUnlocked(),
              "open vault: only the master password is right, and it stays open");
        check(vault.setPassword(QStringLiteral("c"), QStringLiteral("3")) && vault.removeVaultPassword(QStringLiteral("b"), &error), "one password removed");
    }
    {
        CredentialVault vault(fresh);
        check(vault.unlock(QStringLiteral("another password")) && vault.passwordForSession(QStringLiteral("b")).isEmpty()
                  && vault.passwordForSession(QStringLiteral("c")) == QStringLiteral("3"),
              "the removed one is gone from the file, the other is there");
    }

    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
