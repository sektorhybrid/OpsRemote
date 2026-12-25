// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "clipboard.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QTimer>

namespace Clipboard {

namespace {

MouseClipboardPreferences current;

// When each source last changed, for "newest": a selection made in
// OpsRemote (with its text), the clipboard (any program), and on Linux the
// selection of another program.
struct Memory
{
    QString ownText;
    qint64 ownAt = 0;
    qint64 clipboardAt = 0;
    qint64 otherSelectionAt = 0;
};

Memory &memory()
{
    static Memory value;
    static const bool watching = [] {
        auto *clipboard = QApplication::clipboard();
        QObject::connect(clipboard, &QClipboard::dataChanged, qApp, [] {
            value.clipboardAt = QDateTime::currentMSecsSinceEpoch();
            emit notifier()->newestChanged();
        });
        // Another program's selection changes with every move of a drag:
        // announced once it has rested a moment.
        auto *settled = new QTimer(qApp);
        settled->setSingleShot(true);
        settled->setInterval(300);
        QObject::connect(settled, &QTimer::timeout, qApp, [] { emit notifier()->newestChanged(); });
        QObject::connect(clipboard, &QClipboard::selectionChanged, qApp, [clipboard, settled] {
            if (clipboard->ownsSelection())
                return;
            value.otherSelectionAt = QDateTime::currentMSecsSinceEpoch();
            if (current.otherProgramsSelection)
                settled->start();
        });
        return true;
    }();
    Q_UNUSED(watching);
    return value;
}

} // namespace

const MouseClipboardPreferences &preferences()
{
    return current;
}

void setPreferences(const MouseClipboardPreferences &value)
{
    memory(); // watching from the start
    if (value == current)
        return;
    current = value;
    emit notifier()->changed();
}

Notifier *notifier()
{
    static auto *instance = new Notifier;
    return instance;
}

QString wordCharacters()
{
    return current.doubleClick == QStringLiteral("letters") ? QString() : current.wordCharacters;
}

bool isWordCharacter(QChar c)
{
    return c.isLetterOrNumber() || wordCharacters().contains(c);
}

void selectionFinished(const QString &text)
{
    if (text.isEmpty())
        return;
    auto &remembered = memory();
    remembered.ownText = text;
    remembered.ownAt = QDateTime::currentMSecsSinceEpoch();
    if (current.copyOnSelect)
        QApplication::clipboard()->setText(text); // announced as a clipboard change
    else
        emit notifier()->newestChanged();
}

QString textToPaste(bool middleClick)
{
    auto *clipboard = QApplication::clipboard();
    const bool selections = clipboard->supportsSelection();
    if (current.paste == QStringLiteral("clipboard"))
        return clipboard->text();
    if (current.paste == QStringLiteral("system"))
        return clipboard->text(middleClick && selections ? QClipboard::Selection : QClipboard::Clipboard);
    // The newest; copy on select puts a selection on the clipboard too, so
    // either way it is what was picked last.
    const auto &remembered = memory();
    const qint64 other = selections && current.otherProgramsSelection ? remembered.otherSelectionAt : 0;
    if (other > remembered.ownAt && other > remembered.clipboardAt)
        return clipboard->text(QClipboard::Selection);
    if (!remembered.ownText.isEmpty() && remembered.ownAt > remembered.clipboardAt)
        return remembered.ownText;
    return clipboard->text();
}


} // namespace Clipboard
