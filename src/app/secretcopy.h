// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QString>

namespace SecretCopy {

// A password on the clipboard: clipboard managers are asked not to keep it,
// and it leaves after the time in Preferences (Tools → Network Tools), or when
// OpsRemote ends. Returns what happened, for the window's status.
QString copy(const QString &text);

}
