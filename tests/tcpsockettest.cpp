// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
// Connections opened by src/platform/tcpsocket: an open port, a closed one, one
// that never answers, a name with several addresses, a name that is not there;
// and that a program started meanwhile gets no copy of the connection.
// Only this computer's own addresses are used.

#include "tcpsocket.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#ifndef Q_OS_WIN
#include <QProcess>
#endif
#include <QTcpServer>
#include <QTcpSocket>

#include <cstdio>
#include <memory>
#include <vector>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

static int failures = 0;

static void check(const char *name, bool good, const QString &seen)
{
    std::printf("%s %s: %s\n", good ? "ok  " : "FAIL", name, qPrintable(seen));
    std::fflush(stdout);
    failures += good ? 0 : 1;
}

struct Attempt
{
    bool connected;
    QString error;
    qint64 milliseconds;
    QString text() const
    {
        return QStringLiteral("%1 after %2 ms").arg(connected ? QStringLiteral("connected") : error).arg(milliseconds);
    }
};

static Attempt attempt(const QString &host, quint16 port, int milliseconds)
{
    QString error;
    QElapsedTimer timer;
    timer.start();
    const auto socket = TcpSocket::connectTo(host, port, milliseconds, &error);
    const Attempt result {socket != TcpSocket::Invalid, error, timer.elapsed()};
    if (result.connected)
        TcpSocket::close(socket);
    return result;
}

// Whether a program started now would hold the connection open too.
static bool inherited(TcpSocket::Handle socket)
{
#ifdef Q_OS_WIN
    DWORD flags = HANDLE_FLAG_INHERIT;
    return !GetHandleInformation(HANDLE(socket), &flags) || (flags & HANDLE_FLAG_INHERIT);
#else
    QProcess shell;
    shell.start(QStringLiteral("/bin/sh"),
                {QStringLiteral("-c"), QStringLiteral("test -e /dev/fd/%1 && echo there || echo gone").arg(socket)});
    return !shell.waitForFinished(5000) || shell.readAllStandardOutput().trimmed() != "gone";
#endif
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString here = QStringLiteral("127.0.0.1");

    QTcpServer server;
    if (!server.listen(QHostAddress(here), 0)) {
        check("listen", false, server.errorString());
        return 1;
    }
    const quint16 open = server.serverPort();
    auto seen = attempt(here, open, 10000);
    check("open port", seen.connected && seen.milliseconds < 2000, seen.text());

    {
        QString error;
        const auto socket = TcpSocket::connectTo(here, open, 10000, &error);
        const bool copied = socket == TcpSocket::Invalid || inherited(socket);
        check("no copy for started programs", !copied, copied ? QStringLiteral("inherited") : QStringLiteral("not inherited"));
        if (socket != TcpSocket::Invalid)
            TcpSocket::close(socket);
    }

    // Only 127.0.0.1 listens; where localhost is ::1 too, that one refuses first.
    seen = attempt(QStringLiteral("localhost"), open, 10000);
    check("a name with several addresses", seen.connected && seen.milliseconds < 6000, seen.text());

    quint16 closed = 0;
    {
        QTcpServer brief;
        brief.listen(QHostAddress(here), 0);
        closed = brief.serverPort();
    }
    // Windows itself tries again for about 2 s.
    seen = attempt(here, closed, 10000);
    check("closed port", !seen.connected && seen.error == QStringLiteral("Connection refused") && seen.milliseconds < 5000,
          seen.text());

    seen = attempt(QStringLiteral("no-such-host.invalid"), open, 10000);
    check("unknown name", !seen.connected && seen.error == QStringLiteral("Host not found"), seen.text());

#ifndef Q_OS_WIN
    // A server whose queue is full does not answer (Windows refuses instead).
    QTcpServer full;
    full.setListenBacklogSize(1);
    full.listen(QHostAddress(here), 0);
    full.pauseAccepting();   // only once it listens
    std::vector<std::unique_ptr<QTcpSocket>> waiting;
    for (int count = 0; count < 8; ++count) {
        waiting.push_back(std::make_unique<QTcpSocket>());
        waiting.back()->connectToHost(here, full.serverPort());
        waiting.back()->waitForConnected(200);
    }
    seen = attempt(here, full.serverPort(), 1500);
    check("no answer", !seen.connected && seen.error == QStringLiteral("Connection timed out")
                           && seen.milliseconds >= 1400 && seen.milliseconds < 3000,
          seen.text());
#endif
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
