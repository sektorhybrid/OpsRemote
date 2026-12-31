// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "onesteptest.h"

#include "lookchange.h"
#include "mainwindow.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QScopeGuard>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>

#include <cstdlib>

namespace {

struct Seen
{
    QPointer<QWidget> window;
    QImage picture;
};

QList<Seen> seen;
bool isOver = false;
std::function<void()> whenOver;

// Without the scroll bars that show themselves for a moment and fade, in the
// themes made so and on macOS: they do it in every window that opens.
QImage pictureOf(QWidget *window)
{
    QPixmap picture = window->grab();
    QPainter painter(&picture);
    for (const auto *bar : window->findChildren<QScrollBar *>())
        if (bar->isVisible() && bar->style()->styleHint(QStyle::SH_ScrollBar_Transient, nullptr, bar))
            painter.fillRect(QRect(bar->mapTo(window, QPoint()), bar->size()), Qt::gray);
    painter.end();
    return picture.toImage().convertToFormat(QImage::Format_RGB32);
}

// The first end counts: another one after it is a second step.
void changeEnded()
{
    if (isOver)
        return;
    isOver = true;
    for (auto *window : QApplication::topLevelWidgets()) {
        if (!window->isVisible() || window->windowType() == Qt::ToolTip || window->windowType() == Qt::Popup)
            continue;
        // "80 x 24" in a terminal, shown for a second whenever its size changed.
        for (auto *part : window->findChildren<QLabel *>())
            if (QLatin1String(part->parentWidget()->metaObject()->className()) == QLatin1String("Konsole::TerminalDisplay"))
                part->hide();
        window->repaint();
        seen.append({window, pictureOf(window)});
    }
    if (whenOver)
        whenOver();
}

// Where two pictures differ to the eye.
QRect difference(const QImage &first, const QImage &second)
{
    if (first.size() != second.size())
        return second.rect();
    QRect where;
    for (int y = 0; y < first.height(); ++y) {
        const auto *a = reinterpret_cast<const QRgb *>(first.constScanLine(y));
        const auto *b = reinterpret_cast<const QRgb *>(second.constScanLine(y));
        for (int x = 0; x < first.width(); ++x) {
            constexpr int Visible = 24;
            if (std::abs(qRed(a[x]) - qRed(b[x])) > Visible || std::abs(qGreen(a[x]) - qGreen(b[x])) > Visible
                || std::abs(qBlue(a[x]) - qBlue(b[x])) > Visible)
                where |= QRect(x, y, 1, 1);
        }
    }
    return where;
}

void wait(int milliseconds)
{
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

}

QStringList OneStepTest::change(MainWindow *window, const Look &look, int milliseconds, const QString &folder,
                                const std::function<void()> &ended)
{
    QApplication::setCursorFlashTime(0); // a blinking caret is no second step
    // Whether servers answer is shown whenever it is known: not of the look.
    const auto list = window->sessionListPreferences();
    auto still = list;
    still.checkStatus = false;
    window->setSessionListPreferences(still);
    wait(50);
    seen.clear();
    isOver = false;
    whenOver = ended;
    LookChange::setEnded(changeEnded);
    window->applyLook(look);
    QElapsedTimer clock;
    clock.start();
    constexpr int Longest = 20000;
    while (!isOver && clock.elapsed() < Longest)
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 50);
    wait(milliseconds);
    LookChange::setEnded(nullptr);
    whenOver = nullptr;
    const auto again = qScopeGuard([window, list] { window->setSessionListPreferences(list); });
    if (!isOver)
        return {QStringLiteral("the change did not end within %1 s").arg(Longest / 1000)};
    QStringList later;
    for (const auto &one : std::as_const(seen)) {
        if (!one.window || !one.window->isVisible()) {
            later << QStringLiteral("a window was made again");
            continue;
        }
        const QImage now = pictureOf(one.window);
        const QRect where = difference(one.picture, now);
        if (where.isEmpty())
            continue;
        later << QStringLiteral("%1 changed again afterwards at %2,%3 %4x%5")
                     .arg(one.window->windowTitle()).arg(where.x()).arg(where.y()).arg(where.width()).arg(where.height());
        if (!folder.isEmpty()) {
            const QString name = folder + QLatin1Char('/') + QString(look.id + QLatin1Char('-') + one.window->windowTitle()).replace(QLatin1Char(':'), QLatin1Char('-')).replace(QLatin1Char(' '), QLatin1Char('-'));
            one.picture.save(name + QStringLiteral("-step1.png"));
            now.save(name + QStringLiteral("-step2.png"));
        }
    }
    return later;
}
