// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// Tables for spreadsheets and scripts: commas, quotes where needed.
namespace Csv {

QString text(const QList<QStringList> &rows);
// The same as a file: UTF-8, marked as such, or Excel takes it for the
// system's old character set.
QByteArray file(const QList<QStringList> &rows);

}
