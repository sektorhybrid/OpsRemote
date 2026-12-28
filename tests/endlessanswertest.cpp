// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
// A web server that never ends its status line or its headers must be given up,
// not read until the memory is full (CVE-2026-116337). This tests the Qt it
// runs with, so it is not part of ctest: a system's Qt may not have the fix.
// Run it with the libraries we build (private/2-change/patches.md).

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <cstdio>

static constexpr qint64 Enough = 32 * 1024 * 1024; // sent without being refused: not limited
static constexpr int TimeoutMs = 30000;

// Whether the answer that starts with start and goes on with filler for ever
// was refused; how much was sent until then.
static bool refused(const char *what, const QByteArray &start, const QByteArray &filler)
{
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost)) {
        std::printf("FAIL %s: no port to listen on\n", what);
        return false;
    }
    qint64 sent = 0;
    bool answered = false;
    QEventLoop loop;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            socket->readAll();
            answered = true;
            // Once for each connection: Qt tries again before it gives up.
            if (!socket->property("answered").toBool()) {
                socket->setProperty("answered", true);
                socket->write(start);
            }
        });
        QObject::connect(socket, &QTcpSocket::bytesWritten, socket, [&, socket](qint64 bytes) {
            sent += bytes;
            if (sent > Enough)
                loop.quit();
            else if (socket->bytesToWrite() < filler.size())
                socket->write(filler);
        }, Qt::QueuedConnection); // written from inside the signal, the sending can stop
    });
    QNetworkAccessManager network;
    auto *reply = network.get(QNetworkRequest(QUrl(QStringLiteral("http://127.0.0.1:%1/").arg(server.serverPort()))));
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(TimeoutMs, &loop, &QEventLoop::quit);
    loop.exec();
    const bool good = answered && reply->isFinished() && reply->error() != QNetworkReply::NoError && sent <= Enough;
    std::printf("%s %s: %s after %lld KB sent (%s)\n", good ? "ok  " : "FAIL", what, good ? "refused" : "still read",
                static_cast<long long>(sent / 1024), qPrintable(reply->isFinished() ? reply->errorString() : QStringLiteral("not finished")));
    std::fflush(stdout);
    reply->abort();
    return good;
}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    std::printf("Qt %s\n", qVersion());
    const QByteArray filler(64 * 1024, 'a');
    const bool line = refused("status line without an end", "HTTP/1.1 200 ", filler);
    const bool header = refused("header without an end", "HTTP/1.1 200 OK\r\nX-Long: ", filler);
    return line && header ? 0 : 1;
}
