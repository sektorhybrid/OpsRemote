// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QList>
#include <QLocale>
#include <QString>

// What could grow without end stops somewhere, and says so.
//
// Preferences → Tools → Limits (settings.yaml, limits), 0: no limit. How much
// the session logs may take is with them (LoggingPreferences).
struct Limits
{
    int tableRows = 10000; // lines of a results table
    int textLines = 20000; // lines of a log or a program's output

    bool operator==(const Limits &) const = default;

    static Limits load();
    static void save(const Limits &limits);

    // A size that is not a setting; tests make it small
    // (OPSREMOTE_TEST_LIMIT_BYTES).
    static qint64 bytes(qint64 usual)
    {
        static const qint64 test = qEnvironmentVariableIntValue("OPSREMOTE_TEST_LIMIT_BYTES");
        return test > 0 ? qMin(usual, test) : usual;
    }
    // "10,000"
    static QString number(qint64 value) { return QLocale(QLocale::English).toString(value); }
};

// Input for a server that may have stopped taking it (remote desktops). While
// it does, only the newest mouse position is kept and, once full, no new
// key or button is taken; letting go of one still is, so none stays pressed.
namespace WaitingInput {

constexpr qsizetype Crowded = 100, Full = 1000;
enum class Kind { Press, Release, Move, Newest }; // Newest: only the last of its sort counts

// alike(a, b): of the same sort, and one of them can stand for both.
template <typename Event, typename Alike>
void add(QList<Event> &queue, const Event &event, Kind kind, Alike alike)
{
    const qsizetype size = queue.size();
    if (size >= Crowded && kind == Kind::Newest)
        queue.removeIf([&](const Event &one) { return alike(one, event); });
    // Not the first of a row of moves: a button may have gone down there.
    if (size >= Crowded && kind == Kind::Move && alike(queue.at(size - 1), event) && alike(queue.at(size - 2), event)) {
        queue.last() = event;
        return;
    }
    if (size >= (kind == Kind::Press ? Full : 2 * Full))
        return;
    queue.append(event);
}

}
