// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QSet>
#include <QString>

// The files of session logging, one for each tab and connection, named by
// when it began: yyyy-MM-dd_HH-mm-ss_name.log. Together they stay below the
// limit of LoggingPreferences: the oldest are deleted, whole files. Nothing
// else in the folder is touched, recordings (.cast) neither.
namespace SessionLogs {

QString newPath(const QString &folder, const QString &name, const QString &ending);

// A log goes on in a new file at this size, so that the old part can go;
// 0: it never does (no limit).
qint64 partBytes(int limitMb);

struct Result
{
    qint64 bytes = 0; // all logs, before
    int deleted = 0;
    qint64 freed = 0;
};
// Measures the logs; with deleting, removes the oldest until they fit. Not
// those in use: open ones, and any written in the last ten minutes (another
// OpsRemote may have them). May take long in a big folder: on a worker thread.
Result fit(const QString &folder, qint64 limit, const QSet<QString> &open, bool deleting);

}
