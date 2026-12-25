// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QFile>
#include <QString>

#include <yaml-cpp/yaml.h>

#include <functional>

// Reads a YAML file; throws YAML::Exception when it cannot be opened or
// is not valid. Use this, never
// YAML::LoadFile: on Windows that opens the path in the system's code page,
// so in a folder with other letters (a Greek name on an English Windows, and
// the UTF-8 path even on a Greek one) no settings or sessions were found,
// and the next save replaced them.
inline YAML::Node loadYamlFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw YAML::Exception(YAML::Mark::null_mark(), "cannot be opened: " + path.toStdString());
    return YAML::Load(file.readAll().toStdString());
}

// Asked before a YAML file of settings/ is replaced: whether it may be. One
// that cannot be read is what the user has left of it, so a dated copy is
// kept beside it first; one that cannot even be opened (in use, no
// permission) may be fine and is not replaced. notUsable: the caller could
// not use it although it is YAML. The user is told, once per file.
bool mayReplaceYaml(const QString &path, bool notUsable = false);
// Who tells the user (the main window's Messages); nullptr when it is gone.
// What was found before there was one is passed on at once.
void setYamlProblemHandler(const std::function<void(const QString &)> &handler);
