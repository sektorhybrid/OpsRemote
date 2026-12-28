// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "toolplace.h"

#include "growthlimits.h"

#include "hostlookup.h"
#include "tcpconnected.h"

#include <QElapsedTimer>
#include <QHostAddress>
#include <QHostInfo>
#include <QSslSocket>
#include <QTcpServer>
#include <QMetaMethod>
#include <QTimer>

#include <memory>
#include <utility>

namespace {

constexpr qsizetype MaximumOutput = 8 * 1024 * 1024;

// Where the programs are that an ordinary user's search path may leave out.
const QString Path = QStringLiteral("PATH=\"$PATH:/usr/sbin:/sbin:/usr/local/sbin\"; LC_ALL=C; export PATH LC_ALL; ");

// One connection made by the server, as a socket of ours: both ends of a
// connection within this computer, which nobody else can join.
class SshStream final : public QObject
{
public:
    SshStream(SshSession *ssh, const QString &host, quint16 port, int timeoutMs, QObject *context, TcpAnswer answer)
        : QObject(context), m_ssh(ssh), m_answer(std::move(answer))
    {
        m_clock.start();
        connect(ssh, &SshSession::sideOpened, this, [this](int id) {
            if (id == m_id)
                join();
        });
        connect(ssh, &SshSession::sideData, this, [this](int id, const QByteArray &data) {
            if (id != m_id)
                return;
            if (m_inner)
                m_inner->write(data);
            else
                m_early += data;
        });
        connect(ssh, &SshSession::sideClosed, this, [this](int id, int, const QString &error) {
            if (id != m_id)
                return;
            m_id = 0;
            if (m_answer)
                fail(error.isEmpty() ? QStringLiteral("The server closed the connection.") : error);
            else if (m_inner)
                m_inner->disconnectFromHost(); // after what is still to be written
        });
        QTimer::singleShot(timeoutMs, this, [this, timeoutMs] {
            if (m_answer)
                fail(QStringLiteral("No answer within %1 s.").arg(timeoutMs / 1000.0));
        });
        m_id = ssh->openStream(host, port);
    }
    ~SshStream() override
    {
        if (m_id && m_ssh)
            m_ssh->closeSide(m_id);
    }

private:
    void fail(const QString &error)
    {
        const auto answer = std::exchange(m_answer, nullptr);
        const double took = double(m_clock.nsecsElapsed()) / 1e6;
        deleteLater();
        answer(nullptr, error, took);
    }
    void join()
    {
        m_took = double(m_clock.nsecsElapsed()) / 1e6;
        auto *server = new QTcpServer(this);
        if (!server->listen(QHostAddress::LocalHost, 0)) {
            fail(server->errorString());
            return;
        }
        m_outer = new QSslSocket(parent());
        // Either side may be told first that the connection is made.
        const auto pair = [this, server] {
            if (m_inner || m_outer->state() != QAbstractSocket::ConnectedState)
                return;
            while (auto *socket = server->nextPendingConnection()) {
                // Only our own end, should another program be quicker.
                if (m_inner || socket->peerPort() != m_outer->localPort()) {
                    socket->abort();
                    socket->deleteLater();
                    continue;
                }
                m_inner = socket;
            }
            if (!m_inner)
                return;
            server->close();
            connect(m_inner, &QTcpSocket::readyRead, this, [this] {
                if (m_ssh && m_id)
                    m_ssh->writeSide(m_id, m_inner->readAll());
            });
            connect(m_inner, &QTcpSocket::disconnected, this, &QObject::deleteLater);
            m_inner->write(std::exchange(m_early, {}));
            if (const auto answer = std::exchange(m_answer, nullptr))
                answer(m_outer, {}, m_took);
        };
        connect(server, &QTcpServer::newConnection, this, pair);
        onTcpConnected(m_outer, this, pair);
        m_outer->connectToHost(QHostAddress(QHostAddress::LocalHost), server->serverPort());
    }

    QPointer<SshSession> m_ssh;
    TcpAnswer m_answer;
    QElapsedTimer m_clock;
    double m_took = 0;
    int m_id = 0;
    QByteArray m_early;
    QPointer<QTcpSocket> m_inner;
    QSslSocket *m_outer = nullptr;
};

}

bool forwardingRefused(const QString &error)
{
    // libssh gives the reason's number (RFC 4254, 5.1): 1, prohibited.
    return error.contains(QStringLiteral("prohibited"), Qt::CaseInsensitive) || error.contains(QStringLiteral("error (1)"));
}

void openTcp(ToolPlace *place, const QString &host, quint16 port, int timeoutMs, QObject *context, TcpAnswer answer)
{
    if (place->remote()) {
        new SshStream(place->ssh(), host, port, timeoutMs, context, [answer = std::move(answer), name = place->name()](QSslSocket *socket, const QString &error, double took) {
            answer(socket,
                   forwardingRefused(error) ? QStringLiteral("%1 does not allow connections through it (AllowTcpForwarding).").arg(name)
                   : error.contains(QStringLiteral("error (2)")) ? QStringLiteral("%1 could not connect to it: refused, or not reachable from there.").arg(name) : error,
                   took);
        });
        return;
    }
    // Tried in turn: IPv4 first, as elsewhere in OpsRemote.
    struct Try
    {
        QList<QHostAddress> addresses;
        TcpAnswer answer;
        QElapsedTimer clock;
    };
    auto *owner = new QObject(context);
    auto state = std::make_shared<Try>();
    state->answer = std::move(answer);
    auto *deadline = new QTimer(owner);
    deadline->setSingleShot(true);
    const auto finish = [state, owner](QSslSocket *socket, const QString &error) {
        if (!state->answer)
            return;
        const auto tell = std::exchange(state->answer, nullptr);
        const double took = double(state->clock.nsecsElapsed()) / 1e6;
        owner->deleteLater();
        tell(socket, error, took);
    };
    QObject::connect(deadline, &QTimer::timeout, owner, [finish, timeoutMs] {
        finish(nullptr, QStringLiteral("No answer within %1 s.").arg(timeoutMs / 1000.0));
    });
    deadline->start(timeoutMs);
    auto next = std::make_shared<std::function<void()>>();
    *next = [state, owner, context, port, finish, weak = std::weak_ptr(next)] {
        auto *socket = new QSslSocket(owner);
        state->clock.start();
        onTcpConnected(socket, owner, [socket, owner, context, finish] {
            socket->disconnect(owner);
            socket->setParent(context);
            finish(socket, {});
        });
        QObject::connect(socket, &QAbstractSocket::errorOccurred, owner, [state, socket, finish, weak] {
            const QString error = socket->errorString();
            socket->disconnect();
            socket->deleteLater();
            const auto again = weak.lock();
            if (state->addresses.isEmpty() || !again)
                finish(nullptr, error);
            else
                (*again)();
        });
        socket->connectToHost(state->addresses.takeFirst(), port);
    };
    // The owner keeps the function alive.
    QObject::connect(owner, &QObject::destroyed, [next] {});
    QHostInfo::lookupHost(host, owner, [state, finish, next, host](const QHostInfo &info) {
        for (const bool v4 : {true, false})
            for (const auto &address : info.addresses())
                if ((address.protocol() == QAbstractSocket::IPv4Protocol) == v4)
                    state->addresses << address;
        if (state->addresses.isEmpty())
            finish(nullptr, lookupProblem(host, info));
        else
            (*next)();
    });
}

ServerProgram::ServerProgram(ToolPlace *place, QObject *parent) : QObject(parent), m_ssh(place->ssh()) {}

ServerProgram::~ServerProgram()
{
    if (m_id && m_ssh)
        m_ssh->closeSide(m_id);
}

QString ServerProgram::quote(const QString &argument)
{
    QString quoted = argument;
    quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

void ServerProgram::start(const QStringList &arguments, const QString &prefix)
{
    QStringList quoted;
    for (const QString &argument : arguments)
        quoted << quote(argument);
    startScript(prefix + QStringLiteral("exec ") + quoted.join(QLatin1Char(' ')) + QStringLiteral(" 2>&1"));
}

void ServerProgram::startScript(const QString &script)
{
    if (!m_ssh) {
        QTimer::singleShot(0, this, [this] { emit finished(-1, {}, QStringLiteral("The SSH connection ended.")); });
        return;
    }
    connect(m_ssh, &SshSession::sideData, this, [this](int id, const QByteArray &data) {
        if (id != m_id)
            return;
        if (m_output.size() > Limits::bytes(MaximumOutput)) {
            if (!isSignalConnected(QMetaMethod::fromSignal(&ServerProgram::line))) {
                m_cut = true;
                return;
            }
            m_output.remove(0, m_told > 0 ? m_told : m_output.size());
            m_told = 0;
        }
        m_output += data;
        const QPointer<ServerProgram> alive(this);
        for (qsizetype end; (end = m_output.indexOf('\n', m_told)) >= 0;) {
            const QString text = QString::fromUtf8(m_output.mid(m_told, end - m_told));
            m_told = end + 1;
            emit line(text);
            if (!alive)
                return;
        }
    });
    connect(m_ssh, &SshSession::sideClosed, this, [this](int id, int status, const QString &error) {
        if (id != m_id)
            return;
        m_id = 0;
        emit finished(status, QString::fromUtf8(m_output), error);
    });
    m_id = m_ssh->startProgram(Path + script);
}

void ToolPlace::choose(SshSession *ssh, const QString &name)
{
    if (ssh == m_ssh && (ssh || m_name.isEmpty()))
        return;
    if (m_ssh)
        disconnect(m_ssh, nullptr, this, nullptr);
    delete std::exchange(m_check, nullptr);
    m_ssh = ssh;
    m_name = ssh ? name : QString();
    m_programs.clear();
    m_problem.clear();
    m_dnsServers.clear();
    m_checking = false;
    if (ssh) {
        const auto gone = [this, ssh] {
            const QString was = m_name;
            disconnect(ssh, nullptr, this, nullptr); // once: it may be destroyed after this
            m_ssh = nullptr;
            choose(nullptr, {});
            emit lost(was);
        };
        connect(ssh, &SshSession::disconnected, this, gone);
        connect(ssh, &QObject::destroyed, this, gone);
        checkPrograms();
    }
    emit changed();
}

void ToolPlace::checkPrograms()
{
    if (!m_ssh)
        return;
    delete std::exchange(m_check, nullptr);
    m_checking = true;
    auto *program = new ServerProgram(this, this);
    m_check = program;
    connect(program, &ServerProgram::finished, this, [this, program](int, const QString &output, const QString &error) {
        program->deleteLater();
        m_check = nullptr;
        m_checking = false;
        m_problem = error;
        readPrograms(output);
        emit changed();
    });
    // A server that never answers must not leave us waiting.
    QTimer::singleShot(15000, program, [this, program] {
        program->deleteLater();
        m_check = nullptr;
        m_checking = false;
        m_problem = QStringLiteral("The server did not answer within 15 s.");
        emit changed();
    });
    program->startScript(QStringLiteral(
        "echo \"kind $(uname -s)\"; for p in ping mtr traceroute tracepath ss netstat ip; do command -v $p > /dev/null 2>&1 && echo \"has $p\"; done; "
        "case \"$(ping --help 2>&1)\" in *BusyBox*) echo simple;; esac; "
        "sed -n -e 's/^ID=/id /p' -e 's/^ID_LIKE=/id /p' -e 's/^PRETTY_NAME=/name /p' /etc/os-release 2> /dev/null; "
        "sed -n 's/^nameserver /dns /p' /etc/resolv.conf 2> /dev/null; echo end"));
    emit changed();
}

void ToolPlace::readPrograms(const QString &answer)
{
    m_programs.clear();
    m_dnsServers.clear();
    m_simplePing = false;
    m_family.clear();
    m_system.clear();
    QString kind, ids;
    bool complete = false;
    for (const QString &line : answer.split(QLatin1Char('\n'))) {
        QString value = line.section(QLatin1Char(' '), 1).trimmed();
        value.remove(QLatin1Char('"'));
        const QString key = line.section(QLatin1Char(' '), 0, 0);
        if (key == QStringLiteral("kind"))
            kind = value;
        else if (key == QStringLiteral("has"))
            m_programs.insert(value);
        else if (key == QStringLiteral("simple"))
            m_simplePing = true;
        else if (key == QStringLiteral("id"))
            ids += QLatin1Char(' ') + value;
        else if (key == QStringLiteral("name"))
            m_system = value.left(60);
        else if (key == QStringLiteral("dns") && !QHostAddress(value).isNull())
            m_dnsServers << value;
        else if (key == QStringLiteral("end"))
            complete = true;
    }
    if (!m_problem.isEmpty())
        return;
    if (!complete)
        m_problem = QStringLiteral("The server did not run our question (no shell for commands?).");
    else if (kind != QStringLiteral("Linux"))
        m_problem = QStringLiteral("Only Linux servers can do this so far; this one runs %1.").arg(kind.isEmpty() ? QStringLiteral("something else") : kind.left(40));
    const std::pair<const char *, const char *> families[] = {{"debian", "debian"}, {"ubuntu", "debian"}, {"fedora", "fedora"}, {"rhel", "fedora"},
                                                               {"centos", "fedora"}, {"alpine", "alpine"}, {"arch", "arch"}, {"suse", "suse"}};
    for (const auto &[id, family] : families)
        if (m_family.isEmpty() && ids.contains(QLatin1String(id)))
            m_family = QString::fromLatin1(family);
}

void ToolPlace::forget(const QString &program)
{
    if (m_programs.remove(program))
        emit changed();
}

QString ToolPlace::installCommand(const QString &program) const
{
    const bool debian = m_family == QStringLiteral("debian");
    QString package = program;
    if (program == QStringLiteral("ping") || program == QStringLiteral("tracepath"))
        package = debian ? (program == QStringLiteral("ping") ? QStringLiteral("iputils-ping") : QStringLiteral("iputils-tracepath"))
                  : m_family == QStringLiteral("alpine") ? QStringLiteral("iputils-") + program : QStringLiteral("iputils");
    else if (program == QStringLiteral("mtr") && debian)
        package = QStringLiteral("mtr-tiny");
    else if (program == QStringLiteral("ss") || program == QStringLiteral("ip"))
        package = m_family == QStringLiteral("fedora") ? QStringLiteral("iproute") : QStringLiteral("iproute2");
    const char *command = debian ? "sudo apt install %1"
                          : m_family == QStringLiteral("fedora") ? "sudo dnf install %1"
                          : m_family == QStringLiteral("alpine") ? "sudo apk add %1"
                          : m_family == QStringLiteral("arch") ? "sudo pacman -S %1"
                          : m_family == QStringLiteral("suse") ? "sudo zypper install %1" : "";
    return QString::fromLatin1(command).arg(package);
}
