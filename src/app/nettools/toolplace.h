// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "sshsession.h"

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

class QSslSocket;

// Where the network tools run: on this computer, or from the server of an
// open SSH session. From a server, connections go through the SSH connection
// (as with a jump host), and ping and the like are the server's own programs,
// run as the user logged on there. Nothing is installed or copied to it.
class ToolPlace final : public QObject
{
    Q_OBJECT

public:
    explicit ToolPlace(QObject *parent) : QObject(parent) {}

    // ssh null: this computer.
    void choose(SshSession *ssh, const QString &name);
    bool remote() const { return !m_ssh.isNull(); }
    SshSession *ssh() const { return m_ssh; }
    QString name() const { return remote() ? m_name : QStringLiteral("This computer"); }

    // What the server has, asked when it is chosen and with Check again.
    void checkPrograms();
    bool checking() const { return m_checking; }
    // Why nothing can be run there at all; empty: it can.
    QString problem() const { return m_problem; }
    bool has(const QString &program) const { return m_programs.contains(program); }
    // A program is there but does not work for this user.
    void forget(const QString &program);
    // Its ping is BusyBox's, which knows fewer options.
    bool simplePing() const { return m_simplePing; }
    QStringList dnsServers() const { return m_dnsServers; }
    // "On Debian and Ubuntu: " and the command that installs one of them.
    QString system() const { return m_system; }
    QString installCommand(const QString &program) const;

signals:
    void changed();
    // The chosen server's connection ended: back on this computer.
    void lost(const QString &name);

private:
    void readPrograms(const QString &answer);

    QPointer<SshSession> m_ssh;
    QString m_name;
    bool m_checking = false;
    QString m_problem;
    QSet<QString> m_programs;
    bool m_simplePing = false;
    QStringList m_dnsServers;
    QString m_system;
    QString m_family; // debian, fedora, alpine, arch, suse
    QObject *m_check = nullptr;
};

// Opens a TCP connection to host:port from the place, as a socket that can
// start TLS. Answers once: with the socket (a child of context), or null and
// the reason. milliseconds: how long the connection took. Deleting context
// ends all.
using TcpAnswer = std::function<void(QSslSocket *socket, const QString &error, double milliseconds)>;
void openTcp(ToolPlace *place, const QString &host, quint16 port, int timeoutMs, QObject *context, TcpAnswer answer);
// The server's administrator switched forwarding off.
bool forwardingRefused(const QString &error);

// One of the server's own programs. Deleting it ends the program.
class ServerProgram final : public QObject
{
    Q_OBJECT

public:
    ServerProgram(ToolPlace *place, QObject *parent);
    ~ServerProgram() override;
    // arguments are quoted here; prefix: shell text before them, never typed
    // by the user.
    void start(const QStringList &arguments, const QString &prefix = {});
    void startScript(const QString &script); // never with text typed by the user
    // It said more than is kept (8 MB); one that is read line by line goes on.
    bool cut() const { return m_cut; }
    static QString quote(const QString &argument);

signals:
    void line(const QString &text);
    // error: it could not be started, or the connection ended.
    void finished(int exitStatus, const QString &output, const QString &error);

private:
    QPointer<SshSession> m_ssh;
    int m_id = 0;
    QByteArray m_output;
    bool m_cut = false;
    qsizetype m_told = 0;
};
