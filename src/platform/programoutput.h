// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QByteArray>
#include <QString>

// What another program printed, as text. OpsRemote itself works in UTF-8 on
// Windows (opsremote.manifest), but the system's tools print in the system's
// own code page; UTF-8 when the text is that.
QString programOutput(const QByteArray &bytes);
