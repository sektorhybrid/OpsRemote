// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "credentialvault.h"
#include "systemcredentials.h"

#include "appdirs.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QScopeGuard>

#include <sodium.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>

namespace {
// PTVAULT1: magic, salt, nonce, data (key always Standard).
// PTVAULT2: magic, one strength byte, salt, nonce, data. The magic (and the
// strength byte) are the authenticated data, so a changed byte fails.
constexpr char VaultMagicV1[] = "PTVAULT1";
constexpr char VaultMagic[] = "PTVAULT2";
constexpr qsizetype VaultMagicSize = sizeof(VaultMagic) - 1;

void setError(QString *error, const QString &message)
{
    if (error)
        *error = message;
}
}

CredentialVault::CredentialVault(QString filePath)
    : m_filePath(std::move(filePath))
{
    const int sodiumStatus = sodium_init();
    if (sodiumStatus < 0)
        m_initializationError = true;
}

CredentialVault::~CredentialVault()
{
    lock();
}

bool CredentialVault::exists() const
{
    return QFile::exists(m_filePath);
}

// Another vault on the same file does the work.
bool CredentialVault::isMasterPassword(const QString &masterPassword, QString *error) const
{
    CredentialVault other(m_filePath);
    if (!other.exists()) {
        setError(error, QStringLiteral("No credential vault exists yet."));
        return false;
    }
    return !other.m_initializationError && other.loadEncryptedData(masterPassword, error);
}

bool CredentialVault::isUnlocked() const
{
    return m_unlocked;
}

bool CredentialVault::initialize(const QString &masterPassword, QString *error)
{
    if (m_initializationError) {
        setError(error, QStringLiteral("Could not initialize the cryptographic library."));
        return false;
    }
    if (exists()) {
        setError(error, QStringLiteral("A credential vault already exists."));
        return false;
    }
    if (masterPassword.size() < MinimumPasswordLength) {
        setError(error, QStringLiteral("Use a master password with at least %1 characters.")
                            .arg(MinimumPasswordLength));
        return false;
    }

    randombytes_buf(m_salt.data(), m_salt.size());
    if (!deriveKey(masterPassword, m_wantedStrength, error))
        return false;
    m_passwords.clear();
    m_unlocked = true;
    if (!saveEncryptedData(error)) {
        lock();
        return false;
    }
    return true;
}

bool CredentialVault::unlock(const QString &masterPassword, QString *error)
{
    if (m_initializationError) {
        setError(error, QStringLiteral("Could not initialize the cryptographic library."));
        return false;
    }
    if (!exists()) {
        setError(error, QStringLiteral("No credential vault exists yet."));
        return false;
    }
    lock();
    m_upgradeProblem.clear();
    bool oldFormat = false;
    {
        QFile file(m_filePath);
        oldFormat = file.open(QIODevice::ReadOnly) && file.read(VaultMagicSize) == VaultMagicV1;
    }
    if (!loadEncryptedData(masterPassword, error))
        return false;
    if (!oldFormat && m_strength == m_wantedStrength)
        return true;
    // Re-key with the wanted strength. The first PTVAULT1 file is kept as
    // credentials.v1.vault: older OpsRemote versions cannot open PTVAULT2.
    if (oldFormat) {
        // Written like the vault itself: owner-only on every system (S8).
        const auto copy = QFileInfo(m_filePath).dir().filePath(QStringLiteral("credentials.v1.vault"));
        QFile old(m_filePath);
        QString problem;
        if (!QFile::exists(copy)
            && (!old.open(QIODevice::ReadOnly) || !savePrivateFile(copy, old.readAll(), &problem))) {
            // No copy, no upgrade.
            m_upgradeProblem = QStringLiteral("A copy of the old vault could not be saved (%1).")
                                   .arg(problem.isEmpty() ? old.errorString() : problem);
            return true;
        }
    }
    const auto previousSalt = m_salt;
    auto previousKey = m_key;
    const auto previousStrength = m_strength;
    // The old key's copy is wiped however this ends (S10).
    const auto wipe = qScopeGuard([&previousKey] { sodium_memzero(previousKey.data(), previousKey.size()); });
    randombytes_buf(m_salt.data(), m_salt.size());
    if (!deriveKey(masterPassword, m_wantedStrength, &m_upgradeProblem)
        || !saveEncryptedData(&m_upgradeProblem)) {
        // Still unlocked with the old key; the file is as it was.
        m_salt = previousSalt;
        m_key = previousKey;
        m_strength = previousStrength;
    }
    return true;
}

void CredentialVault::setStoreRule(std::function<PasswordStore(const QString &key)> rule)
{
    m_storeRule = std::move(rule);
}

PasswordStore CredentialVault::storeFor(const QString &key) const
{
    return m_storeRule ? m_storeRule(key) : PasswordStore::Vault;
}

bool CredentialVault::needsUnlock(const QString &key) const
{
    return !m_forNow.contains(key) && needsVault(key) && exists() && !m_unlocked;
}

QStringList CredentialVault::vaultKeys() const
{
    return m_unlocked ? m_passwords.keys() : QStringList();
}

QString CredentialVault::vaultPassword(const QString &key) const
{
    return m_unlocked ? m_passwords.value(key) : QString();
}

bool CredentialVault::removePassword(const QString &sessionId, QString *error)
{
    // Gone from the system store too, when it was used for this entry.
    if (storeFor(sessionId) != PasswordStore::Vault && SystemCredentials::isAvailable()
        && !SystemCredentials::remove(sessionId, error))
        return false;
    if (!needsVault(sessionId) && !m_unlocked)
        return true;
    return removeVaultPassword(sessionId, error);
}

bool CredentialVault::removeVaultPassword(const QString &sessionId, QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Unlock the credential vault first."));
        return false;
    }
    if (!m_passwords.contains(sessionId))
        return true;
    const auto previous = m_passwords.take(sessionId);
    if (!saveEncryptedData(error)) {
        m_passwords.insert(sessionId, previous);
        return false;
    }
    return true;
}

bool CredentialVault::setPassword(const QString &sessionId, const QString &password,
                                  QString *error)
{
    const PasswordStore store = storeFor(sessionId);
    if (store != PasswordStore::Vault && !SystemCredentials::write(sessionId, password, error))
        return false;
    if (store == PasswordStore::System) {
        // Only one copy: an older one in the vault goes.
        if (m_unlocked && m_passwords.contains(sessionId)) {
            m_passwords.remove(sessionId);
            saveEncryptedData(nullptr);
        }
        return true;
    }
    return setVaultPassword(sessionId, password, error);
}

bool CredentialVault::setVaultPassword(const QString &sessionId, const QString &password,
                                       QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("Unlock the credential vault first."));
        return false;
    }
    const bool hadPrevious = m_passwords.contains(sessionId);
    const auto previous = m_passwords.value(sessionId);
    m_passwords.insert(sessionId, password);
    if (!saveEncryptedData(error)) {
        if (hadPrevious)
            m_passwords.insert(sessionId, previous);
        else
            m_passwords.remove(sessionId);
        return false;
    }
    return true;
}

void CredentialVault::useForNow(const QString &key, const QString &password)
{
    m_forNow.insert(key, password);
}

QString CredentialVault::passwordForSession(const QString &sessionId) const
{
    if (const auto given = m_forNow.constFind(sessionId); given != m_forNow.cend())
        return *given;
    const PasswordStore store = storeFor(sessionId);
    if (store != PasswordStore::Vault) {
        const QString stored = SystemCredentials::read(sessionId);
        if (!stored.isNull() || store == PasswordStore::System)
            return stored;
    }
    return vaultPassword(sessionId);
}

bool CredentialVault::changeMasterPassword(const QString &currentPassword,
                                           const QString &newPassword, QString *error)
{
    if (newPassword.size() < MinimumPasswordLength) {
        setError(error, QStringLiteral("Use a master password with at least %1 characters.")
                            .arg(MinimumPasswordLength));
        return false;
    }
    if (!unlock(currentPassword, error))
        return false;
    const auto previousSalt = m_salt;
    auto previousKey = m_key;
    const auto previousStrength = m_strength;
    const auto wipe = qScopeGuard([&previousKey] { sodium_memzero(previousKey.data(), previousKey.size()); });
    randombytes_buf(m_salt.data(), m_salt.size());
    if (!deriveKey(newPassword, m_wantedStrength, error) || !saveEncryptedData(error)) {
        m_salt = previousSalt;
        m_key = previousKey;
        m_strength = previousStrength;
        return false;
    }
    return true;
}

void CredentialVault::lock()
{
    sodium_memzero(m_key.data(), m_key.size());
    for (auto iterator = m_passwords.begin(); iterator != m_passwords.end(); ++iterator)
        iterator.value().fill(QChar(0));
    m_passwords.clear();
    m_unlocked = false;
}

bool CredentialVault::deriveKey(const QString &masterPassword, VaultStrength strength,
                                QString *error)
{
    const bool strong = strength == VaultStrength::Strong;
    QByteArray passwordBytes = masterPassword.toUtf8();
    const int result = crypto_pwhash(m_key.data(), m_key.size(),
                                     passwordBytes.constData(),
                                     static_cast<unsigned long long>(passwordBytes.size()),
                                     m_salt.data(),
                                     strong ? crypto_pwhash_OPSLIMIT_MODERATE
                                            : crypto_pwhash_OPSLIMIT_INTERACTIVE,
                                     strong ? crypto_pwhash_MEMLIMIT_MODERATE
                                            : crypto_pwhash_MEMLIMIT_INTERACTIVE,
                                     crypto_pwhash_ALG_ARGON2ID13);
    if (!passwordBytes.isEmpty())
        sodium_memzero(passwordBytes.data(), static_cast<size_t>(passwordBytes.size()));
    if (result != 0) {
        sodium_memzero(m_key.data(), m_key.size());
        setError(error, strong ? QStringLiteral("Could not derive the vault encryption key; "
                                                "Strong needs 256 MB of free memory (Preferences → "
                                                "Security & vault → Vault key strength).")
                               : QStringLiteral("Could not derive the vault encryption key."));
        return false;
    }
    m_strength = strength;
    return true;
}

bool CredentialVault::loadEncryptedData(const QString &masterPassword, QString *error)
{
    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(error, file.errorString());
        return false;
    }
    const QByteArray data = file.readAll();
    const bool version1 = data.first(std::min<qsizetype>(data.size(), VaultMagicSize)) == VaultMagicV1;
    const qsizetype prefixSize = VaultMagicSize + (version1 ? 0 : 1);
    const qsizetype headerSize = prefixSize + crypto_pwhash_SALTBYTES
                                 + crypto_aead_xchacha20poly1305_ietf_NPUBBYTES;
    const bool known = version1
                       || (data.size() > VaultMagicSize && data.first(VaultMagicSize) == VaultMagic
                           && static_cast<unsigned char>(data.at(VaultMagicSize)) <= 1);
    if (!known || data.size() < headerSize + crypto_aead_xchacha20poly1305_ietf_ABYTES) {
        setError(error, QStringLiteral("The credential vault file is invalid."));
        return false;
    }
    const auto strength = version1 ? VaultStrength::Standard
                                   : static_cast<VaultStrength>(data.at(VaultMagicSize));
    const QByteArray prefix = data.first(prefixSize);

    qsizetype offset = prefixSize;
    std::copy_n(reinterpret_cast<const unsigned char *>(data.constData() + offset),
                m_salt.size(), m_salt.data());
    offset += m_salt.size();
    std::array<unsigned char, crypto_aead_xchacha20poly1305_ietf_NPUBBYTES> nonce{};
    std::copy_n(reinterpret_cast<const unsigned char *>(data.constData() + offset),
                nonce.size(), nonce.data());
    offset += nonce.size();

    if (!deriveKey(masterPassword, strength, error))
        return false;

    const auto *ciphertext = reinterpret_cast<const unsigned char *>(data.constData() + offset);
    const auto ciphertextSize = static_cast<unsigned long long>(data.size() - offset);
    QByteArray plaintext(static_cast<qsizetype>(ciphertextSize
                              - crypto_aead_xchacha20poly1305_ietf_ABYTES), Qt::Uninitialized);
    unsigned long long plaintextSize = 0;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(
            reinterpret_cast<unsigned char *>(plaintext.data()), &plaintextSize, nullptr,
            ciphertext, ciphertextSize,
            reinterpret_cast<const unsigned char *>(prefix.constData()),
            static_cast<unsigned long long>(prefix.size()),
            nonce.data(), m_key.data()) != 0) {
        if (!plaintext.isEmpty())
            sodium_memzero(plaintext.data(), static_cast<size_t>(plaintext.size()));
        sodium_memzero(m_key.data(), m_key.size());
        setError(error, QStringLiteral("The master password is incorrect or the vault is damaged."));
        return false;
    }

    try {
        const auto document = YAML::Load(std::string(plaintext.constData(),
                                                     static_cast<size_t>(plaintextSize)));
        if (!document.IsMap())
            throw YAML::Exception(YAML::Mark::null_mark(), "expected a credential map");
        for (const auto &entry : document) {
            const auto id = QString::fromStdString(entry.first.as<std::string>());
            const auto secret = QString::fromStdString(entry.second.as<std::string>());
            m_passwords.insert(id, secret);
        }
    } catch (const YAML::Exception &) {
        if (!plaintext.isEmpty())
            sodium_memzero(plaintext.data(), static_cast<size_t>(plaintext.size()));
        sodium_memzero(m_key.data(), m_key.size());
        m_passwords.clear();
        setError(error, QStringLiteral("The decrypted credential data is invalid."));
        return false;
    }
    if (!plaintext.isEmpty())
        sodium_memzero(plaintext.data(), static_cast<size_t>(plaintext.size()));
    m_unlocked = true;
    return true;
}

bool CredentialVault::saveEncryptedData(QString *error)
{
    if (!m_unlocked) {
        setError(error, QStringLiteral("The credential vault is locked."));
        return false;
    }

    YAML::Node document(YAML::NodeType::Map);
    for (auto iterator = m_passwords.cbegin(); iterator != m_passwords.cend(); ++iterator)
        document[iterator.key().toStdString()] = iterator.value().toStdString();
    YAML::Emitter emitter;
    emitter << document;
    QByteArray plaintext(emitter.c_str());

    QByteArray prefix(VaultMagic, VaultMagicSize);
    prefix.append(static_cast<char>(m_strength));
    std::array<unsigned char, crypto_aead_xchacha20poly1305_ietf_NPUBBYTES> nonce{};
    randombytes_buf(nonce.data(), nonce.size());
    QByteArray ciphertext(plaintext.size() + crypto_aead_xchacha20poly1305_ietf_ABYTES,
                          Qt::Uninitialized);
    unsigned long long ciphertextSize = 0;
    const int encrypted = crypto_aead_xchacha20poly1305_ietf_encrypt(
        reinterpret_cast<unsigned char *>(ciphertext.data()), &ciphertextSize,
        reinterpret_cast<const unsigned char *>(plaintext.constData()),
        static_cast<unsigned long long>(plaintext.size()),
        reinterpret_cast<const unsigned char *>(prefix.constData()),
        static_cast<unsigned long long>(prefix.size()),
        nullptr, nonce.data(), m_key.data());
    if (!plaintext.isEmpty())
        sodium_memzero(plaintext.data(), static_cast<size_t>(plaintext.size()));
    if (encrypted != 0) {
        setError(error, QStringLiteral("Could not encrypt the credential vault."));
        return false;
    }
    ciphertext.resize(static_cast<qsizetype>(ciphertextSize));

    QByteArray contents = prefix;
    contents.append(reinterpret_cast<const char *>(m_salt.data()), m_salt.size());
    contents.append(reinterpret_cast<const char *>(nonce.data()), nonce.size());
    contents.append(ciphertext);

    QString problem;
    if (!savePrivateFile(m_filePath, contents, &problem)) {
        setError(error, problem);
        return false;
    }
    return true;
}
