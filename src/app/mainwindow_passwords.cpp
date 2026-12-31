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
#include "yamlfile.h"

#include <QDateTime>
#include <QFileInfo>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

#include <algorithm>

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

// Sessions that were deleted, by id: their passwords stay. Which server they
// were for is shown in the list (no. 218), and a session made again for the
// same server and user gets its password back (no. 220). No passwords here.
struct DeletedSession
{
    QString name, protocol, host, username, store;
    int port = 0;
    qint64 when = 0;
};
constexpr QLatin1StringView DeletedFile("deleted-sessions.yaml");

QMap<QString, DeletedSession> loadDeletedSessions()
{
    QMap<QString, DeletedSession> sessions;
    try {
        const auto list = loadYamlFile(stateFilePath(DeletedFile))["deleted"];
        for (const YAML::Node &entry : list) {
            const auto text = [&entry](const char *key) { return QString::fromStdString(entry[key].as<std::string>("")); };
            if (const QString id = text("id"); !id.isEmpty())
                sessions.insert(id, {text("name"), text("protocol"), text("host"), text("username"), text("password_store"),
                                     entry["port"].as<int>(0), entry["deleted"].as<qint64>(0)});
        }
    } catch (const YAML::Exception &) {
        // None yet.
    }
    return sessions;
}

void saveDeletedSessions(const QMap<QString, DeletedSession> &sessions)
{
    const QString path = stateFilePath(DeletedFile);
    YAML::Node root;
    root["deleted"] = YAML::Node(YAML::NodeType::Sequence);
    for (auto at = sessions.cbegin(); at != sessions.cend(); ++at) {
        YAML::Node entry;
        entry["id"] = at.key().toStdString();
        entry["name"] = at->name.toStdString();
        entry["protocol"] = at->protocol.toStdString();
        entry["host"] = at->host.toStdString();
        entry["port"] = at->port;
        entry["username"] = at->username.toStdString();
        entry["password_store"] = at->store.toStdString();
        entry["deleted"] = at->when;
        root["deleted"].push_back(entry);
    }
    YAML::Emitter out;
    out << root;
    QString error;
    if (mayReplaceYaml(path) && !savePrivateFile(path, out.c_str(), &error))
        qWarning("The deleted sessions could not be saved: %s", qPrintable(error));
}

PasswordName nameOfDeleted(const QString &id, const DeletedSession &session)
{
    QString name = session.name;
    if (!session.host.isEmpty() && !name.contains(session.host))
        name = name.isEmpty() ? session.host : name + QStringLiteral(", ") + session.host;
    return {id, name, session.protocol, session.username, true};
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
        if (const auto gone = loadDeletedSessions(); gone.contains(key))
            return nameOfDeleted(key, gone.value(key));
        PasswordName name{key, QStringLiteral("unknown server"), QString(), QString(), true};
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

// Before the sessions go: what their passwords were for. Only of those that
// have one; while the vault is closed that is not known, and they stay.
void MainWindow::rememberDeleted(const QStringList &ids)
{
    auto sessions = loadDeletedSessions();
    bool changed = false;
    for (const auto &id : ids) {
        const auto session = m_sessions.constFind(id);
        if (session == m_sessions.cend() || !takesPassword(*session))
            continue;
        sessions.insert(id, {session->name, session->protocol, session->host, session->username, session->passwordStore, session->port, QDateTime::currentMSecsSinceEpoch()});
        changed = true;
    }
    if (m_vault.isUnlocked()) {
        const auto kept = m_vault.vaultKeys();
        // The Preferences' choice where it had none of its own.
        const bool vaultOnly = m_security.passwordStore != QStringLiteral("system") && m_security.passwordStore != QStringLiteral("both");
        changed = sessions.removeIf([&](const auto &at) {
            return !kept.contains(at.key()) && (at->store.isEmpty() ? vaultOnly : at->store == QStringLiteral("vault"));
        }) > 0 || changed;
    }
    if (changed)
        saveDeletedSessions(sessions);
}

// The id of a deleted session with the same protocol, server, port and user,
// the last one deleted: with its id the new session has its password too,
// wherever that is kept and also while the vault is closed. Empty: none.
// store: where the deleted one kept it.
QString MainWindow::takeDeletedTwin(const SessionDefinition &session, QString *store)
{
    if (session.host.isEmpty() || !takesPassword(session))
        return {};
    const auto portOf = [](const QString &protocol, int port) { return port == 0 ? usualPort(protocol) : port; };
    auto sessions = loadDeletedSessions();
    QString found;
    for (auto at = sessions.cbegin(); at != sessions.cend(); ++at)
        if (at->protocol == session.protocol && at->host.compare(session.host, Qt::CaseInsensitive) == 0
            && portOf(at->protocol, at->port) == portOf(session.protocol, session.port) && at->username == session.username && !m_sessions.contains(at.key())
            && (found.isEmpty() || at->when > sessions.value(found).when))
            found = at.key();
    if (found.isEmpty())
        return {};
    *store = sessions.take(found).store;
    saveDeletedSessions(sessions);
    return found;
}

// Whether one is saved for this key, as far as can be seen without asking for
// the master password: a closed vault tells nothing.
bool MainWindow::passwordSaved(const QString &key)
{
    const auto places = passwordSources().places();
    return std::any_of(places.cbegin(), places.cend(), [&key](const PasswordPlace &place) { return place.keys(nullptr).contains(key); });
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
