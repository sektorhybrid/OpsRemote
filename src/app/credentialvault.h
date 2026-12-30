// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

#include <array>
#include <functional>

// The vault entry for a private key's passphrase; keyPath as stored in the
// settings (relative to the program's folder, or absolute).
inline QString keyPassphraseVaultKey(const QString &keyPath)
{
    return QStringLiteral("key:") + keyPath;
}

// Where a password lives: this encrypted vault file (portable), the
// operating system's credential store (this computer only), or both
// (written to both, read from the system first).
enum class PasswordStore { Vault, System, Both };

// The Argon2id cost of the vault key: Standard (libsodium "interactive",
// 64 MB) or Strong ("moderate", 256 MB, about 1 s). Kept in the file.
enum class VaultStrength : unsigned char { Standard = 0, Strong = 1 };

class CredentialVault final
{
public:
    static constexpr int MinimumPasswordLength = 8;

    // Which store each entry uses (by default the vault); set by MainWindow
    // from the Preferences and each session's own choice.
    void setStoreRule(std::function<PasswordStore(const QString &key)> rule);
    PasswordStore storeFor(const QString &key) const;
    // Whether using this entry needs the master password now.
    bool needsUnlock(const QString &key) const;
    bool needsVault(const QString &key) const { return storeFor(key) != PasswordStore::System; }
    // The vault's own entries, whichever store each one uses.
    QStringList vaultKeys() const;
    QString vaultPassword(const QString &key) const;
    bool setVaultPassword(const QString &key, const QString &password, QString *error = nullptr);
    bool removeVaultPassword(const QString &key, QString *error = nullptr);

    explicit CredentialVault(QString filePath);
    ~CredentialVault();

    CredentialVault(const CredentialVault &) = delete;
    CredentialVault &operator=(const CredentialVault &) = delete;

    bool exists() const;
    bool isUnlocked() const;
    bool initialize(const QString &masterPassword, QString *error = nullptr);
    bool unlock(const QString &masterPassword, QString *error = nullptr);
    // Whether this is the master password; an open vault stays open, and a
    // locked one locked.
    bool isMasterPassword(const QString &masterPassword, QString *error = nullptr) const;
    bool setPassword(const QString &sessionId, const QString &password,
                     QString *error = nullptr);
    // For a connection that is not saved (typed with its password): kept in
    // memory until OpsRemote ends, never written anywhere.
    void useForNow(const QString &key, const QString &password);
    QString passwordForSession(const QString &sessionId) const;
    // Forgets an entry; true if there was none.
    bool removePassword(const QString &sessionId, QString *error = nullptr);
    // Re-encrypts the vault under a new master password (new salt and key).
    bool changeMasterPassword(const QString &currentPassword, const QString &newPassword,
                              QString *error = nullptr);
    void lock();
    // The cost for new keys; an unlocked vault with another one (or an old
    // PTVAULT1 file) is re-keyed with it at the next unlock.
    void setWantedStrength(VaultStrength strength) { m_wantedStrength = strength; }
    VaultStrength strength() const { return m_strength; }
    // Why the last unlock could not re-key the vault, which stays as it was
    // and opens as before; empty when it could, or there was nothing to do.
    QString upgradeProblem() const { return m_upgradeProblem; }

private:
    bool deriveKey(const QString &masterPassword, VaultStrength strength, QString *error);
    bool loadEncryptedData(const QString &masterPassword, QString *error);
    bool saveEncryptedData(QString *error);

    QString m_filePath;
    std::array<unsigned char, 32> m_key{};
    std::array<unsigned char, 16> m_salt{};
    QHash<QString, QString> m_passwords;
    QHash<QString, QString> m_forNow;
    bool m_unlocked = false;
    VaultStrength m_strength = VaultStrength::Strong; // of m_key
    VaultStrength m_wantedStrength = VaultStrength::Strong;
    QString m_upgradeProblem;
    std::function<PasswordStore(const QString &key)> m_storeRule;
    bool m_initializationError = false;
};
