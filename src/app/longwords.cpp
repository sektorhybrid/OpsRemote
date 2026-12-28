// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "longwords.h"

#include <QPlainTextEdit>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextEdit>

#include <memory>
#include <utility>

namespace LongWords {

namespace {

constexpr int LongWord = 4096;
constexpr char WatchedProperty[] = "opsremoteLongWords";

// Whether a paragraph touched by the change holds such a word.
bool hasLongWord(const QTextDocument *document, int from, int count)
{
    for (auto block = document->findBlock(from); block.isValid() && block.position() <= from + count; block = block.next()) {
        if (block.length() <= LongWord)
            continue;
        int letters = 0;
        const QString text = block.text();
        for (const QChar letter : text) {
            letters = letter.isSpace() ? 0 : letters + 1;
            if (letters > LongWord)
                return true;
        }
    }
    return false;
}

template <typename Box>
void watchBox(Box *box)
{
    if (box->property(WatchedProperty).toBool())
        return;
    box->setProperty(WatchedProperty, true);
    auto usual = std::make_shared<QTextOption::WrapMode>(box->wordWrapMode());
    auto broken = std::make_shared<bool>(false);
    auto wasEmpty = std::make_shared<bool>(false);
    const auto changed = [box, usual, broken, wasEmpty](int from, int, int added) {
        const auto *document = box->document();
        // An empty box breaks anywhere already: setPlainText() empties the box,
        // then lays the new text out before it tells about it. Reacting to the
        // new text alone was too late for every long word but the first.
        const bool empty = document->characterCount() <= 1;
        const bool all = std::exchange(*wasEmpty, empty) || (from == 0 && added >= document->characterCount() - 1);
        const bool found = empty || hasLongWord(document, from, added);
        // Back to breaking at words only with a new text: another long word
        // may be elsewhere in this one.
        if (found == *broken || (!found && !all))
            return;
        if (found)
            *usual = box->wordWrapMode();
        *broken = found;
        box->setWordWrapMode(found ? QTextOption::WrapAnywhere : *usual);
    };
    QObject::connect(box->document(), &QTextDocument::contentsChange, box, changed);
    changed(0, 0, box->document()->characterCount());
}

} // namespace

void watch(QObject *object)
{
    if (auto *plain = qobject_cast<QPlainTextEdit *>(object))
        watchBox(plain);
    else if (auto *formatted = qobject_cast<QTextEdit *>(object))
        watchBox(formatted);
}

}
