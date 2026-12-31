// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QObject>

#include <functional>

class QWidget;

// One change of look, from the first setting to the last (user, 2026-12-31).
// Qt tells every part by itself that the style changed, one after the other,
// and nobody that all are done: what was measured in between was wrong and
// stayed (nos. 229, 230, 233). While one of these exists, no open window is
// painted; the last one to go gives every part its place, lets those that
// asked measure, and only then are the windows painted, once.
class LookChange final
{
public:
    LookChange();
    ~LookChange();
    Q_DISABLE_COPY_MOVE(LookChange)

    // Work that measures other parts: once the look is complete, a single time
    // however often it is asked for (id: which work of this part). Outside a
    // change (a new font of the system): after the events under way.
    static void whenSettled(QObject *part, const void *id, const std::function<void()> &work);

    // The one way to set a size that is worked out from a font, a style or
    // other parts: now, and again after every change of the part's style or
    // font. what: its name; asked again for the same one, the new work counts.
    static void follow(QWidget *part, const char *what, const std::function<void()> &size);

    // Called when a change is complete, before anything is painted: what the
    // styles measured on the way is forgotten.
    static void setForget(void (*forget)());

    // Called when a change is complete and its windows may be painted again:
    // for OpsRemote's own test (onesteptest.cpp).
    static void setEnded(void (*ended)());
};
