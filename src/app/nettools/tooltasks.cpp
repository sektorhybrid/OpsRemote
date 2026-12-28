// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "tooltasks.h"

#include "hostlookup.h"

#include "programoutput.h"
#include "toolplace.h"

#include <QCoreApplication>
#include <QFuture>
#include <QHostInfo>
#include <QProcess>
#include <QPromise>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>

#include <memory>

namespace ToolTasks {

void probe(QObject *context, const Icmp::Probe &probe, std::function<void(const Icmp::Reply &)> answer)
{
    static QThreadPool *pool = [] {
        auto *created = new QThreadPool(qApp);
        created->setMaxThreadCount(96); // they only wait
        created->setObjectName(QStringLiteral("icmp"));
        return created;
    }();
    auto promise = std::make_shared<QPromise<Icmp::Reply>>();
    promise->future().then(context, std::move(answer));
    pool->start([promise, probe] {
        promise->start();
        promise->addResult(Icmp::send(probe));
        promise->finish();
    });
}

void resolve(QObject *context, const QString &host, int family, std::function<void(const QHostAddress &, const QString &)> answer)
{
    QHostInfo::lookupHost(host, context, [host, family, answer = std::move(answer)](const QHostInfo &info) {
        for (const int wanted : {4, 6}) {
            if (family != 0 && family != wanted)
                continue;
            for (const auto &address : info.addresses()) {
                if ((address.protocol() == QAbstractSocket::IPv4Protocol) == (wanted == 4)) {
                    answer(address, {});
                    return;
                }
            }
        }
        answer({}, info.addresses().isEmpty() ? lookupProblem(host, info)
                                              : QStringLiteral("%1 has no IPv%2 address.").arg(host).arg(family));
    });
}

void nameOf(QObject *context, const QString &address, std::function<void(const QString &)> answer)
{
    QHostInfo::lookupHost(address, context, [address, answer = std::move(answer)](const QHostInfo &info) {
        answer(info.hostName() == address ? QString() : info.hostName());
    });
}

void runProgram(ToolPlace *place, QObject *context, const QStringList &arguments, std::function<void(const QString &)> line,
                std::function<void(int, const QString &)> finished)
{
    if (place->remote()) {
        auto *program = new ServerProgram(place, context);
        QObject::connect(program, &ServerProgram::line, context, std::move(line));
        QObject::connect(program, &ServerProgram::finished, context, [program, finished = std::move(finished)](int status, const QString &, const QString &error) {
            program->deleteLater();
            finished(status, error);
        });
        program->start(arguments);
        return;
    }
    // By its full path from the system's search path, never from the folder
    // OpsRemote was started in.
    const QString path = QStandardPaths::findExecutable(arguments.constFirst());
    if (path.isEmpty()) {
        QTimer::singleShot(0, context, [finished = std::move(finished), name = arguments.constFirst()] {
            finished(-1, QStringLiteral("%1 is not installed on this computer.").arg(name));
        });
        return;
    }
    auto *process = new QProcess(context);
    process->setProcessChannelMode(QProcess::MergedChannels);
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process->setProcessEnvironment(environment);
    QObject::connect(process, &QProcess::readyRead, context, [process, line] {
        while (process->canReadLine())
            line(programOutput(process->readLine()).remove(QLatin1Char('\r')).remove(QLatin1Char('\n')));
    });
    QObject::connect(process, &QProcess::finished, context, [process, finished](int status) {
        process->deleteLater();
        finished(status, {});
    });
    process->start(path, arguments.mid(1));
}

}
