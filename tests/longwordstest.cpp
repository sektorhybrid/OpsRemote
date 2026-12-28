// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// A very long word does not hold up the window, whichever way it comes into a
// text box and whatever was in it before. Until 2026-12-27 only the first one
// was quick: a second one took 26 s for 1 MB. Usual: about 0.1 s for each step
// here, without the guard over 4 s.

#include "longwords.h"

#include <QApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <QPlainTextEdit>
#include <QTextEdit>

#include <cstdio>
#include <functional>
#include <type_traits>

namespace {

int failures = 0;

template <typename Box>
void tryAll(const char *kind, const QString &before)
{
    const QString word(400000, QLatin1Char('A'));
    const QString lines = QStringLiteral("plain words of a text\n").repeated(20000);
    Box box;
    box.resize(600, 400);
    LongWords::watch(&box);
    const auto usual = box.wordWrapMode() == QTextOption::WrapAnywhere ? QTextOption::WrapAtWordBoundaryOrAnywhere : box.wordWrapMode();
    if (!before.isEmpty())
        box.setPlainText(before);
    box.show();
    QCoreApplication::processEvents();
    QApplication::clipboard()->setText(word);
    // broken: whether lines break anywhere afterwards.
    const auto step = [&](const char *name, bool broken, const std::function<void()> &act) {
        QElapsedTimer clock;
        clock.start();
        act();
        QCoreApplication::processEvents();
        const qint64 ms = clock.elapsed();
        const bool good = ms < 2000 && box.wordWrapMode() == (broken ? QTextOption::WrapAnywhere : usual);
        std::printf("%s %s, %s: %s (%lld ms)\n", good ? "ok  " : "FAIL", kind, before.isEmpty() ? "empty at first" : "with a text", name, static_cast<long long>(ms));
        failures += good ? 0 : 1;
    };
    const auto small = [&] { box.setPlainText(QStringLiteral("a b")); };
    step("a word", true, [&] { box.setPlainText(word); });
    step("the word again", true, [&] { box.setPlainText(word); });
    step("a usual text", false, [&] { box.setPlainText(lines); });
    step("the word after it", true, [&] { box.setPlainText(word); });
    step("a short text", false, small);
    step("the word pasted", true, [&] { box.paste(); });
    step("all replaced by pasting", true, [&] { box.selectAll(); box.paste(); });
    step("undo", true, [&] { box.undo(); });
    step("redo", true, [&] { box.redo(); });
    step("a short text again", false, small);
    step("the word appended", true, [&] {
        if constexpr (std::is_same_v<Box, QPlainTextEdit>)
            box.appendPlainText(word);
        else
            box.append(word);
    });
    step("cleared", true, [&] { box.clear(); });
    step("a letter typed", false, [&] { box.insertPlainText(QStringLiteral("x")); });
    step("the word put in", true, [&] { box.insertPlainText(word); });
    step("while hidden", true, [&] { box.hide(); small(); box.setPlainText(word); box.show(); });
    step("made wider", true, [&] { box.resize(700, 400); });
    if (box.toPlainText() != word) {
        std::printf("FAIL %s: the text was changed\n", kind);
        ++failures;
    }
}

}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    for (const QString &before : {QString(), QStringLiteral("some words")}) {
        tryAll<QPlainTextEdit>("plain", before);
        tryAll<QTextEdit>("formatted", before);
    }
    return failures ? 1 : 0;
}
