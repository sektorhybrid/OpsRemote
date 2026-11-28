// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Through libproc and sysctl (macOS).

#include "processinfo.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <libproc.h>
#include <sys/sysctl.h>

#include <cstring>
#include <vector>

namespace ProcessInfo {

QString workingFolder(int pid)
{
    proc_vnodepathinfo info{};
    if (proc_pidinfo(pid, PROC_PIDVNODEPATHINFO, 0, &info, sizeof info) != int(sizeof info))
        return {};
    return QString::fromUtf8(info.pvi_cdir.vip_path);
}

QString commandLine(int pid)
{
    // KERN_PROCARGS2: argc, the program's path, padding, then argv[0..argc).
    int name[] = {CTL_KERN, KERN_PROCARGS2, pid};
    size_t size = 0;
    if (sysctl(name, 3, nullptr, &size, nullptr, 0) != 0 || size < sizeof(int))
        return {};
    std::vector<char> buffer(size);
    if (sysctl(name, 3, buffer.data(), &size, nullptr, 0) != 0 || size < sizeof(int))
        return {};
    int argc = 0;
    std::memcpy(&argc, buffer.data(), sizeof argc);
    const char *end = buffer.data() + size;
    const char *at = buffer.data() + sizeof argc;
    at += strnlen(at, size_t(end - at)); // the program's path
    while (at < end && *at == '\0')
        ++at;
    QStringList parts;
    for (; argc > 0 && at < end; --argc) {
        const size_t length = strnlen(at, size_t(end - at));
        parts.append(QString::fromLocal8Bit(at, qsizetype(length)));
        at += length + 1;
    }
    if (!parts.isEmpty())
        parts.first() = QFileInfo(parts.first()).fileName();
    return parts.join(QLatin1Char(' '));
}

bool otherProcessRunsFrom(const QString &folder)
{
    const QByteArray prefix = QFile::encodeName(QDir::cleanPath(folder) + QLatin1Char('/'));
    const int count = proc_listallpids(nullptr, 0);
    if (count <= 0)
        return true;
    std::vector<pid_t> pids(size_t(count) + 32);
    const int found = proc_listallpids(pids.data(), int(pids.size() * sizeof(pid_t)));
    if (found <= 0)
        return true;
    const pid_t own = pid_t(QCoreApplication::applicationPid());
    char path[PROC_PIDPATHINFO_MAXSIZE];
    for (int i = 0; i < found; ++i) {
        if (pids[size_t(i)] == own || proc_pidpath(pids[size_t(i)], path, sizeof path) <= 0)
            continue;
        if (std::strncmp(path, prefix.constData(), size_t(prefix.size())) == 0)
            return true;
    }
    return false;
}

}
