// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// What Preferences → Security & vault → Passwords shows: which things of
// OpsRemote can have a password, and the places that keep them.

#include "mainwindow.h"
#include "mainwindow_p.h"

#include "kubecredentials.h"
#include "localsessions.h"
#include "passwordspanel.h"
#include "passwordstest.h"
#include "proxy.h"
#include "systemcredentials.h"
#include "tunnels.h"

#include <QFileInfo>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

using namespace mainwindow_p;

namespace {

constexpr QLatin1StringView KeyPrefix("key:"), ProxyPrefix("proxy:"), TunnelPrefix("tunnel:"), KubePrefix("kube:");

PasswordName nameOfSession(const SessionDefinition &session)
{
    return {session.id, session.name, session.protocol, session.username};
}

PasswordName nameOfProxy(const ProxySettings &proxy)
{
    return {proxy.vaultKey(), QStringLiteral("%1:%2").arg(proxy.host).arg(proxy.port), QStringLiteral("Proxy"), proxy.user};
}

PasswordName nameOfKey(const QString &file)
{
    return {keyPassphraseVaultKey(file), QFileInfo(file).fileName(), QStringLiteral("SSH key"), QString()};
}

// Those that never ask for one are listed only if they have one.
bool takesPassword(const SessionDefinition &session)
{
    static const QStringList none{QStringLiteral("Serial"), QStringLiteral("XDMCP"), QStringLiteral("RSH"), QStringLiteral("Local"), QStringLiteral("WSL"), dockerProtocol()};
    if (session.protocol == kubernetesProtocol())
        return session.local.kubeAuth == QStringLiteral("token");
    return !none.contains(session.protocol);
}

}

PasswordSources MainWindow::passwordSources()
{
    PasswordSources sources;
    sources.places = [this] {
        QList<PasswordPlace> places;
        places.append({QStringLiteral("Vault"), QStringLiteral("the vault"), false,
                       [this](QString *) { return m_vault.vaultKeys(); },
                       [this](const QString &key, QString *) { return m_vault.vaultPassword(key); },
                       [this](const QString &key, const QString &password, QString *error) { return m_vault.setVaultPassword(key, password, error); },
                       [this](const QString &key, QString *error) { return m_vault.removeVaultPassword(key, error); }});
        if (const auto made = PasswordsTest::memoryStore())
            places.append(*made);
        else if (SystemCredentials::isAvailable())
            places.append({QStringLiteral("System"), QStringLiteral("the system store"), true, SystemCredentials::keys, SystemCredentials::read,
                           SystemCredentials::write, SystemCredentials::remove});
        return places;
    };
    sources.known = [this] {
        QList<PasswordName> known;
        QStringList proxies{loadSshPreferences().proxy}, keys{loadSshPreferences().identityFile};
        for (const auto &session : std::as_const(m_sessions)) {
            if (takesPassword(session))
                known << nameOfSession(session);
            proxies << session.proxy;
            keys << session.ssh.identityFile;
        }
        for (QTreeWidgetItemIterator it(m_sessionTree); *it; ++it)
            proxies << (*it)->data(0, FolderProxyRole).toString();
        // Several tunnels to one server share its password.
        QMap<QString, PasswordName> servers;
        for (const auto &tunnel : loadTunnels()) {
            keys << tunnel.identityFile;
            const QString key = tunnelPasswordKey(tunnel.server);
            if (!key.startsWith(TunnelPrefix))
                continue;
            auto &server = servers[key];
            server = {key, server.name.isEmpty() ? tunnel.name : server.name + QStringLiteral(", ") + tunnel.name, QStringLiteral("SSH tunnel"), key.mid(TunnelPrefix.size()).section(QLatin1Char('@'), 0, 0)};
        }
        known += servers.values();
        for (const auto &value : std::as_const(proxies))
            if (const auto proxy = ProxySettings::parse(value); proxy.isSet() && !proxy.user.isEmpty())
                known << nameOfProxy(proxy);
        for (const auto &file : std::as_const(keys))
            if (!file.isEmpty())
                known << nameOfKey(file);
        for (const auto &credential : loadKubeCredentials())
            if (credential.encrypted)
                known << PasswordName{kubeCredentialKey(credential.name), credential.name, QStringLiteral("Kubernetes"), QString()};
        return known;
    };
    sources.describe = [this](const QString &key) {
        if (const auto session = m_sessions.constFind(key); session != m_sessions.cend())
            return nameOfSession(*session);
        if (key.startsWith(KeyPrefix))
            return nameOfKey(key.mid(KeyPrefix.size())); // saved in Tools → SSH Keys, whoever uses it
        PasswordName name{key, key, QString(), QString(), true};
        if (key.startsWith(ProxyPrefix)) {
            name = nameOfProxy(ProxySettings::parse(key.mid(ProxyPrefix.size())));
            name.deleted = true;
        } else if (key.startsWith(TunnelPrefix)) {
            const QString server = key.mid(TunnelPrefix.size());
            name = {key, server.section(QLatin1Char('@'), 1), QStringLiteral("SSH tunnel"), server.section(QLatin1Char('@'), 0, 0), true};
        } else if (key.startsWith(KubePrefix)) {
            name = {key, key.mid(KubePrefix.size()), QStringLiteral("Kubernetes"), QString(), true};
        }
        return name;
    };
    sources.newPlaces = [this](const QString &key) {
        const auto store = m_vault.storeFor(key);
        const bool system = SystemCredentials::isAvailable();
        return store == PasswordStore::Vault || !system ? QList<int>{0} : store == PasswordStore::System ? QList<int>{1} : QList<int>{0, 1};
    };
    sources.ask = [this](QWidget *over) { return enterMasterPassword(over); };
    sources.vaultExists = [this] { return m_vault.exists(); };
    sources.vaultOpen = [this] { return m_vault.isUnlocked(); };
    sources.changed = [this](const QString &key, bool saved) { passwordChanged(key, saved); };
    return sources;
}

// A tunnel knows whether a password is saved for it.
void MainWindow::passwordChanged(const QString &key, bool saved)
{
    if (!key.startsWith(TunnelPrefix))
        return;
    if (m_tunnelsWindow) {
        m_tunnelsWindow->passwordChanged(key, saved);
        return;
    }
    auto tunnels = loadTunnels();
    for (auto &tunnel : tunnels)
        if (tunnelPasswordKey(tunnel.server) == key)
            tunnel.savedSecret = saved;
    saveTunnels(tunnels);
}
