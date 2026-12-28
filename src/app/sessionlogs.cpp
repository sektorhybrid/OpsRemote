// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "sessionlogs.h"

#include "growthlimits.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

namespace {
constexpr qint64 Mb = 1024 * 1024;
constexpr qint64 InUseSeconds = 600;
}

QString SessionLogs::newPath(const QString &folder, const QString &name, const QString &ending)
{
    static const QRegularExpression unsafe(QStringLiteral("[^A-Za-z0-9._@-]+"));
    QString safe = name;
    safe.replace(unsafe, QStringLiteral("_"));
    return QDir(folder).filePath(QStringLiteral("%1_%2.%3")
                                     .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss")),
                                          safe.isEmpty() ? QStringLiteral("terminal") : safe, ending));
}

qint64 SessionLogs::partBytes(int limitMb)
{
    return limitMb <= 0 ? 0 : Limits::bytes(qBound(Mb, limitMb * Mb / 4, 100 * Mb));
}

SessionLogs::Result SessionLogs::fit(const QString &folder, qint64 limit, const QSet<QString> &open, bool deleting)
{
    static const QRegularExpression ours(QStringLiteral("^\\d{4}-\\d\\d-\\d\\d_\\d\\d-\\d\\d-\\d\\d_.+\\.log$"));
    Result result;
    QFileInfoList logs;
    // By name: the oldest first.
    for (const auto &file : QDir(folder).entryInfoList({QStringLiteral("*.log")}, QDir::Files | QDir::NoSymLinks, QDir::Name)) {
        if (!ours.match(file.fileName()).hasMatch())
            continue;
        logs << file;
        result.bytes += file.size();
    }
    if (!deleting || limit <= 0)
        return result;
    const auto recent = QDateTime::currentDateTime().addSecs(-InUseSeconds);
    for (const auto &file : std::as_const(logs)) {
        if (result.bytes - result.freed <= limit)
            break;
        if (open.contains(file.absoluteFilePath()) || file.lastModified() > recent || !QFile::remove(file.absoluteFilePath()))
            continue;
        ++result.deleted;
        result.freed += file.size();
    }
    return result;
}
