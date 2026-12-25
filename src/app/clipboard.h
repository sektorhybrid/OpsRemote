// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "preferences.h"

#include <QObject>
#include <QString>

// Selecting, copying and pasting with the mouse in terminals (Preferences →
// Workspace → Mouse and clipboard), on every system. Every other field of
// OpsRemote behaves as the system does (user, 2026-12-10: selecting the old
// path in the Files path box copied it over the path to paste).
namespace Clipboard {

const MouseClipboardPreferences &preferences();
// The settings in use (MainWindow, after loading or a change; not saved here).
void setPreferences(const MouseClipboardPreferences &value);

// Emits changed() when the settings change (terminals take the new word
// characters and link settings), and newestChanged() when what a paste
// pastes may have changed: a copy in any program, a selection finished in
// OpsRemote, or (when counted) another program's selection. Remote desktops
// share that text (textToPaste(false)).
class Notifier final : public QObject
{
    Q_OBJECT

signals:
    void changed();
    void newestChanged();
};
Notifier *notifier();

// The characters double-click keeps in a word besides letters and digits.
QString wordCharacters();
bool isWordCharacter(QChar c);

// A selection made in a terminal was finished: remembered as the newest,
// and on the clipboard with copy on select.
void selectionFinished(const QString &text);

// What a paste pastes: from a middle-click, or from anything else (right-
// click, Ctrl+Shift+V, a menu), by the paste rule.
QString textToPaste(bool middleClick);


} // namespace Clipboard
