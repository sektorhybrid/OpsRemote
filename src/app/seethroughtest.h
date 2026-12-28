// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QString>

class MainWindow;

// Test help for see-through windows (seethrough.h).
namespace SeeThroughTest {

// OPSREMOTE_TEST_SEE_THROUGH=folder (testhooks.cpp): switches transparency on
// in Preferences as the user does, measures each part at 0 % and at 40 % while
// the others are at 40 %, switches it off again and compares with the start.
// Prints "part: name solid A see-through B", "FAULT …" and "see-through:
// done"; pictures of the windows go to the folder. OPSREMOTE_TEST_SEE_THROUGH_WAIT
// keeps all parts on for so many milliseconds. Then OpsRemote ends.
void run(MainWindow *window, const QString &folder);

}
