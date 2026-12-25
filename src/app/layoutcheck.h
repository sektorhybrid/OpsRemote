// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

class MainWindow;
class QStyle;

// For automated tests (OPSREMOTE_TEST_LAYOUT_CHECK=folder): opens every
// Preferences page and every tab of the New Session window for every session
// type, saves a picture of each in the folder, and prints the fields that got
// no size ("layout EMPTY") or whose text does not fit ("layout CUT"). Pages
// added later are covered without a change here. Ends with a line that says
// how much was opened, then closes the program.
void startLayoutCheck(MainWindow &window);

// OPSREMOTE_TEST_FORM_RULE=mac: forms lay out their fields as macOS does (at
// the width they suggest, not stretched), so faults of that rule show on any
// system. Returns style itself without it.
QStyle *withTestFormRule(QStyle *style);
