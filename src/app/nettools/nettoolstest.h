// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QString>

#include <functional>

class NetworkToolsWindow;

// Test help for Network Tools (OPSREMOTE_TEST_NETTOOLS, testhooks.cpp).
namespace NetToolsTest {

// Fills a field of a tool's page by its object name; false: no such field, or
// it does not take the value. Lists take an entry's text or its beginning.
bool setField(NetworkToolsWindow *tools, const QString &tool, const QString &field, const QString &value);
bool press(NetworkToolsWindow *tools, const QString &tool, const QString &button);

// Runs the cases of a JSON file, an array of
//   {"name", "tool", "from" (an open session's name), "fields": {…},
//    "press": ["start", …], "seconds" (limit, 30), "stop_after" (seconds),
//    "until" (text in the results that ends it), "send" (a line, once
//    connected), "send_after" (not before this is in the results), "picture", "find" (typed in Find a tool), "answer" (to the
//    name or file asked for), "then" (a button of the
//    status panel, pressed once it shows), "clipboard" (printed), "put" (on the clipboard
//    after the buttons)}
// one after the other, printing for each "== name", "| " before each line of
// its results, "status: …", "problem: yes|no", "note: …", "works: yes|no",
// first of all every field ("FIELD…"), then each one set ("SET…"),
// "ended: finished|stopped|until|TIME LIMIT". Then done().
void run(NetworkToolsWindow *tools, const QString &file, const std::function<void()> &done);

}
