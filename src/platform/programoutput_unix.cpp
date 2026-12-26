// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "programoutput.h"

QString programOutput(const QByteArray &bytes)
{
    return QString::fromLocal8Bit(bytes);
}
