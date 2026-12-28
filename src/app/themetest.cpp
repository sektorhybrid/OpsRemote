// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "themetest.h"

#include "accentbutton.h"
#include "kvantumthemes.h"
#include "mainwindow.h"
#include "opsremotestyle.h"
#include "picturecolours.h"
#include "statusindicators.h"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QHeaderView>
#include <QImage>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QStyle>
#include <QStyleOption>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cstdio>
#include <memory>

namespace {

// The least contrast (1: the same colour). Low on purpose: some themes are pale
// by design (KvAdapta 2.3); this finds what cannot be read (WhiteSur light 1.1,
// 2026-12-27).
constexpr double Readable = 2;

void say(const QString &line)
{
    std::printf("%s\n", qPrintable(line));
    std::fflush(stdout);
}

void settle(int milliseconds)
{
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

// As it is seen: the ground, and the text on it.
double readability(const QImage &picture)
{
    const QColor ground = mainColour(picture);
    return contrastOf(ground, clearestColour(picture, ground));
}

// Some themes shade their windows, which shows as stripes on large ones.
bool isShaded(const QStyle &style, const QWidget *window)
{
    QStyleOption option;
    option.initFrom(window);
    option.rect = QRect(0, 0, 60, 900);
    QImage picture(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
    picture.fill(option.palette.color(QPalette::Window));
    QPainter painter(&picture);
    style.drawPrimitive(QStyle::PE_Widget, &option, &painter, window);
    painter.end();
    for (int y = 5; y < 895; ++y)
        if (picture.pixel(30, y) != picture.pixel(30, 5))
            return true;
    return false;
}

QImage drawn(QWidget *widget)
{
    QImage picture(widget->size(), QImage::Format_ARGB32_Premultiplied);
    picture.fill(Qt::transparent);
    widget->render(&picture, {}, {}, QWidget::RenderFlags());
    return picture;
}

// How many places the main button fills and the one beside it does not, or
// the other way round. Shadows and thin outlines do not count.
int otherShape(QWidget *main, QWidget *plain)
{
    const QImage one = drawn(main), other = drawn(plain);
    const int middle = qMax(1, qAlpha(other.pixel(other.width() / 2, 5 * other.height() / 6)));
    int different = 0;
    for (int y = 0; y < one.height(); ++y)
        for (int x = 0; x < one.width(); ++x)
            different += qAbs(qAlpha(one.pixel(x, y)) / 255.0 - qMin(1.0, double(qAlpha(other.pixel(x, y))) / middle)) > 0.3;
    return different;
}

}

void ThemeTest::run(const QString &folder)
{
    QDir().mkpath(folder);
    const QStringList keys = MainWindow::availableUiStyles();
    int themes = 0;
    for (const auto &key : keys) {
        // Made before the window and gone after it.
        const std::unique_ptr<QStyle> style(MainWindow::newUiStyle(key));
        if (!style)
            continue;
        // The computer's own desktop styles (Breeze, Oxygen) are only measured.
        const bool ours = KvantumThemes::isKvantumKey(key) || key == OpsRemoteStyle::key() || key == QStringLiteral("Fusion");
        QWidget window;
        QVBoxLayout layout(&window);
        auto *list = new QTreeWidget;
        list->setHeaderLabels({QStringLiteral("Name"), QStringLiteral("Host")});
        for (const char *name : {"plain row", "selected row"})
            new QTreeWidgetItem(list, {QString::fromUtf8(name), QStringLiteral("HHH EEE LLL")});
        layout.addWidget(list);
        auto *main = new AccentButton(&window);
        main->setText(QStringLiteral("Start"));
        auto *plain = new QPushButton(QStringLiteral("More"), &window);
        QHBoxLayout buttons;
        for (QPushButton *button : {static_cast<QPushButton *>(main), plain}) {
            button->setFixedSize(100, 28);
            buttons.addWidget(button);
        }
        layout.addLayout(&buttons);
        QFont large = QApplication::font();
        large.setPixelSize(18);
        large.setBold(true);
        list->setFont(large);
        const QPalette palette = style->standardPalette();
        for (QWidget *widget : {&window, static_cast<QWidget *>(list), static_cast<QWidget *>(list->header()), list->viewport(), static_cast<QWidget *>(main), static_cast<QWidget *>(plain)}) {
            widget->setStyle(style.get());
            widget->setPalette(palette);
        }
        window.setWindowTitle(QStringLiteral("rows"));
        window.resize(420, 200);
        window.show();
        list->setCurrentItem(list->topLevelItem(1));
        if (isShaded(*style, &window))
            say(QStringLiteral("FAULT %1: the window's background is shaded").arg(key));
        QLineEdit other; // takes the front from it
        other.setWindowTitle(QStringLiteral("other"));
        QStringList values;
        for (const bool front : {true, false}) {
            QWidget *first = front ? &window : &other;
            first->show();
            first->activateWindow();
            // A field that can be typed in: a window with nothing to type in
            // does not take the front here.
            (front ? static_cast<QWidget *>(list) : &other)->setFocus();
            for (int waited = 0; waited < 2000 && window.isActiveWindow() != front; waited += 20)
                settle(20);
            settle(30);
            const QString where = front ? QStringLiteral("in front") : QStringLiteral("in the background");
            if (window.isActiveWindow() != front) {
                say(QStringLiteral("FAULT %1: could not be put %2 (active: %3, other shown: %4)").arg(key, where, QApplication::activeWindow() ? QString::fromLatin1(QApplication::activeWindow()->metaObject()->className()) + QApplication::activeWindow()->windowTitle() : QStringLiteral("none")).arg(other.isVisible()));
                continue;
            }
            const QImage picture = window.grab().toImage().convertToFormat(QImage::Format_RGB32);
            picture.save(QStringLiteral("%1/%2-%3.png").arg(folder, QString(key).replace(QLatin1Char(':'), QLatin1Char('-')), front ? QStringLiteral("front") : QStringLiteral("background")));
            for (const int row : {0, 1}) {
                const QRect cell = list->visualRect(list->model()->index(row, 1)).adjusted(4, 3, -4, -3);
                const double value = readability(picture.copy(QRect(list->viewport()->mapTo(&window, cell.topLeft()), cell.size())));
                values.append(QString::number(value, 'f', 1));
                if (value < Readable && ours)
                    say(QStringLiteral("FAULT %1: a %2 row %3 cannot be read (contrast %4)")
                            .arg(key, row ? QStringLiteral("selected") : QStringLiteral("plain"), where, values.last()));
            }
        }
        const int shape = otherShape(main, plain);
        if (shape > 0 && ours)
            say(QStringLiteral("FAULT %1: the main button has another shape than the one beside it (%2 places)").arg(key).arg(shape));
        const double label = readability(main->grab(QRect(8, 4, main->width() - 16, main->height() - 8)).toImage().convertToFormat(QImage::Format_RGB32));
        if (label < Readable && ours)
            say(QStringLiteral("FAULT %1: the main button's text cannot be read (contrast %2)").arg(key).arg(label, 0, 'f', 1));
        values.append(QStringLiteral("button %1").arg(label, 0, 'f', 1));
        say(QStringLiteral("theme %1: %2, shape %3").arg(key, values.join(QLatin1Char(' '))).arg(shape));
        ++themes;
    }
    say(QStringLiteral("themes: %1 done").arg(themes));
    QApplication::exit(0);
}

void ThemeTest::listLooks(MainWindow *window)
{
    for (auto *menu : window->findChildren<QMenu *>()) {
        if (menu->title().remove(QLatin1Char('&')) != QStringLiteral("Look"))
            continue;
        emit menu->aboutToShow();
        for (const auto *action : menu->actions())
            if (!action->isSeparator())
                say(QStringLiteral("look entry: %1 | %2 | %3").arg(action->text(), action->isEnabled() ? QStringLiteral("can be chosen") : QStringLiteral("greyed"), action->toolTip()));
    }
    for (const auto *log : window->findChildren<MessageLog *>())
        for (const auto &entry : log->entries())
            say(QStringLiteral("message: ") + entry.text);
    say(QStringLiteral("look entries done"));
    QApplication::exit(0);
}
