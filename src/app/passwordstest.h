// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "passwordlist.h"

#include <optional>

class MainWindow;

namespace PasswordsTest {

// Instead of the system's store, which no test may touch: a place in memory
// with made-up entries, only with OPSREMOTE_TEST_PASSWORDS.
std::optional<PasswordPlace> memoryStore();

// OPSREMOTE_TEST_PASSWORDS=FOLDER (testhooks.cpp): makes a vault with made-up
// passwords for the sessions there are, uses the page of the passwords by
// mouse and prints "ok" or "FAULT" for each thing it should do; pictures of
// each state in FOLDER. Then OpsRemote ends.
void run(MainWindow *window, const QString &folder);

}
