// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "dnsclient.h"

#include "networktables.h"
#include "toollogic.h"
#include "toolplace.h"
#include "tooltasks.h"

#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QSslSocket>
#include <QTimer>
#include <QUdpSocket>

#include <memory>

namespace Dns {

namespace {

constexpr int TimeoutMs = 5000;

class Task final : public QObject
{
public:
    Task(ToolPlace *place, QObject *context, const Question &question, std::function<void(const Outcome &)> answer)
        : QObject(context), m_place(place), m_question(question), m_answer(std::move(answer))
    {
        m_id = quint16(QRandomGenerator::system()->bounded(65536));
        m_packet = query(m_id, question.name, question.type, question.recursion, question.chaos);
        const QString transport = place->remote() && question.transport != QStringLiteral("tls") ? QStringLiteral("tcp") : question.transport;
        QString problem;
        if (m_packet.isEmpty())
            problem = QStringLiteral("\"%1\" is not a name the DNS knows (parts of 1 to 63 characters).").arg(question.name);
        else if (question.server.isEmpty())
            problem = QStringLiteral("No DNS server is known here: enter one.");
        else
            ToolLogic::splitHostPort(question.server, transport == QStringLiteral("tls") ? 853 : 53, &m_host, &m_port, &problem);
        m_clock.start();
        if (!problem.isEmpty()) {
            QTimer::singleShot(0, this, [this, problem] { fail(problem); });
            return;
        }
        QTimer::singleShot(TimeoutMs + 1000, this, [this] { fail(QStringLiteral("%1 does not answer.").arg(m_question.server)); });
        if (transport == QStringLiteral("udp"))
            overUdp();
        else
            overTcp(transport == QStringLiteral("tls"));
    }

private:
    void done(const Message &message, const QString &transport, const QString &note = {})
    {
        Outcome outcome;
        outcome.message = message;
        outcome.transport = transport;
        outcome.note = note;
        tell(outcome);
    }
    void fail(const QString &error)
    {
        Outcome outcome;
        outcome.error = error;
        tell(outcome);
    }
    void tell(Outcome outcome)
    {
        if (!m_answer)
            return;
        outcome.milliseconds = double(m_clock.nsecsElapsed()) / 1e6;
        const auto answer = std::exchange(m_answer, nullptr);
        deleteLater();
        answer(outcome);
    }
    void overUdp()
    {
        ToolTasks::resolve(this, m_host, 0, [this](const QHostAddress &address, const QString &error) {
            if (address.isNull()) {
                fail(error);
                return;
            }
            // Connected: packets from anyone else never arrive.
            auto *socket = new QUdpSocket(this);
            socket->connectToHost(address, m_port);
            connect(socket, &QUdpSocket::readyRead, this, [this, socket] {
                if (!socket->hasPendingDatagrams()) { // woken by a refusal, which Qt keeps to itself
                    fail(refused());
                    return;
                }
                while (socket->hasPendingDatagrams()) {
                    QByteArray data(int(socket->pendingDatagramSize()), '\0');
                    socket->readDatagram(data.data(), data.size());
                    const auto message = parse(data);
                    if (!message.valid || message.id != m_id || !m_answer)
                        continue;
                    if (message.truncated) {
                        socket->disconnect(this);
                        overTcp(false);
                        return;
                    }
                    done(message, QStringLiteral("UDP"));
                    return;
                }
            });
            connect(socket, &QUdpSocket::errorOccurred, this, [this, socket](QAbstractSocket::SocketError code) {
                if (code == QAbstractSocket::ConnectionRefusedError)
                    fail(refused());
                else if (code != QAbstractSocket::DatagramTooLargeError)
                    fail(socket->errorString());
            });
            const auto send = [this, socket] { socket->write(m_packet); };
            if (socket->state() == QAbstractSocket::ConnectedState)
                send();
            else
                connect(socket, &QUdpSocket::connected, this, send);
            auto *again = new QTimer(this);
            connect(again, &QTimer::timeout, this, send);
            again->start(2000);
        });
    }
    QString refused() const { return QStringLiteral("%1 has no DNS server on port %2.").arg(m_host).arg(m_port); }
    void overTcp(bool tls)
    {
        openTcp(m_place, m_host, m_port, TimeoutMs, this, [this, tls](QSslSocket *socket, const QString &error, double) {
            if (!socket) {
                fail(error == QStringLiteral("Connection refused") ? refused() : error);
                return;
            }
            const auto send = [this, socket] {
                QByteArray sized;
                sized.append(char(m_packet.size() >> 8)).append(char(m_packet.size() & 0xff));
                socket->write(sized + m_packet);
            };
            auto note = std::make_shared<QString>();
            connect(socket, &QSslSocket::readyRead, this, [this, socket, tls, note] {
                m_buffer += socket->readAll();
                if (m_buffer.size() < 2)
                    return;
                const int size = quint8(m_buffer.at(0)) << 8 | quint8(m_buffer.at(1));
                if (m_buffer.size() < size + 2)
                    return;
                const auto message = parse(m_buffer.mid(2, size));
                if (message.valid && message.id == m_id)
                    done(message, tls ? QStringLiteral("TLS") : QStringLiteral("TCP"), *note);
                else
                    fail(QStringLiteral("%1 gave an answer that cannot be read.").arg(m_host));
            });
            connect(socket, &QSslSocket::disconnected, this, [this] { fail(QStringLiteral("%1 closed the connection without an answer.").arg(m_host)); });
            if (!tls) {
                send();
                return;
            }
            // Shown, not refused: this is a tool for looking.
            connect(socket, &QSslSocket::sslErrors, this, [socket, note](const QList<QSslError> &errors) {
                *note = QStringLiteral("certificate NOT trusted: %1").arg(errors.constFirst().errorString());
                socket->ignoreSslErrors();
            });
            connect(socket, &QSslSocket::encrypted, this, [note, send] {
                if (note->isEmpty())
                    *note = QStringLiteral("certificate trusted");
                send();
            });
            socket->setPeerVerifyName(m_host);
            socket->startClientEncryption();
        });
    }

    ToolPlace *m_place;
    Question m_question;
    std::function<void(const Outcome &)> m_answer;
    quint16 m_id = 0;
    QByteArray m_packet;
    QString m_host;
    quint16 m_port = 53;
    QElapsedTimer m_clock;
    QByteArray m_buffer;
};

}

void ask(ToolPlace *place, QObject *context, const Question &question, std::function<void(const Outcome &)> answer)
{
    new Task(place, context, question, std::move(answer));
}

QString systemServer(const ToolPlace *place)
{
    return place->remote() ? place->dnsServers().value(0) : NetworkTables::dnsServers().value(0);
}

QString lifeText(quint32 seconds)
{
    if (seconds < 120)
        return QStringLiteral("%1 s").arg(seconds);
    if (seconds < 7200)
        return QStringLiteral("%1 min").arg(seconds / 60);
    if (seconds < 172800)
        return QStringLiteral("%1 h").arg(seconds / 3600);
    return QStringLiteral("%1 days").arg(seconds / 86400);
}

}
