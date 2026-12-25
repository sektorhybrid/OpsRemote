// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "yamlfile.h"
#include "appdirs.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QStringList>

namespace {
std::function<void(const QString &)> handler;
QStringList waiting; // said before there is a handler

void report(const QString &problem)
{
    qWarning("Settings files: %s", qUtf8Printable(problem));
    if (handler)
        handler(problem);
    else
        waiting.append(problem);
}
}

void setYamlProblemHandler(const std::function<void(const QString &)> &newHandler)
{
    handler = newHandler;
    if (!handler)
        return;
    const QStringList problems = std::exchange(waiting, {});
    for (const auto &problem : problems)
        handler(problem);
}

bool mayReplaceYaml(const QString &path, bool notUsable)
{
    static QSet<QString> refused;       // said once per file
    static QHash<QString, size_t> kept; // the contents already copied
    const QFileInfo info(path);
    if (!info.exists())
        return true;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (!refused.contains(path)) {
            refused.insert(path);
            report(QStringLiteral("%1 cannot be opened (%2). It may be in use by another program. It is not "
                                  "replaced, so changes to it are not saved until it can be opened.")
                       .arg(QDir::toNativeSeparators(path), file.errorString()));
        }
        return false;
    }
    const QByteArray contents = file.readAll();
    if (contents.trimmed().isEmpty())
        return true;
    if (!notUsable) {
        try {
            // Text that is no YAML document of ours reads as one long value.
            notUsable = YAML::Load(contents.toStdString()).IsScalar();
        } catch (const YAML::Exception &) {
            notUsable = true;
        }
    }
    const size_t mark = qHash(contents);
    if (!notUsable || (kept.contains(path) && kept.value(path) == mark))
        return true;
    const auto stem = info.dir().filePath(QStringLiteral("%1-unreadable-%2").arg(
        info.completeBaseName(), QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"))));
    QString copy = stem + QStringLiteral(".yaml");
    for (int number = 2; QFile::exists(copy); ++number)
        copy = QStringLiteral("%1-%2.yaml").arg(stem).arg(number);
    QString error;
    if (!savePrivateFile(copy, contents, &error)) {
        report(QStringLiteral("%1 cannot be read, and a copy of it could not be kept (%2). It is not "
                              "replaced, so changes to it are not saved.")
                   .arg(QDir::toNativeSeparators(path), error));
        return false;
    }
    kept.insert(path, mark);
    report(QStringLiteral("%1 could not be read: it is damaged, or from a newer OpsRemote. OpsRemote starts a new "
                          "one; the old file is kept as %2. Preferences → Data & backup can restore an earlier backup.")
               .arg(QDir::toNativeSeparators(path), QFileInfo(copy).fileName()));
    return true;
}
