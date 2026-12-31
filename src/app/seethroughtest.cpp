// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "seethroughtest.h"

#include "accentbutton.h"
#include "capabilities.h"
#include "looks.h"
#include "mainwindow.h"
#include "roundedcorners.h"
#include "seethrough.h"
#include "statusindicators.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QEventLoop>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QScrollArea>
#include <QSpinBox>
#include <QStatusBar>
#include <QStyle>
#include <QStyleOption>
#include <QTimer>
#include <QTreeWidget>
#include <QWindow>

#include <qtermwidget.h>
#include <yaml-cpp/yaml.h>

#include <cstdio>
#include <functional>
#include <utility>

using namespace SeeThrough;

namespace {

constexpr int Level = 90; // 40 % of what is behind

void say(const QString &text)
{
    std::printf("%s\n", qPrintable(text));
    std::fflush(stdout);
}

void fault(const QString &text)
{
    say(QStringLiteral("FAULT ") + text);
}

void settle(int milliseconds = 150)
{
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

QImage pictureOf(QWidget *window)
{
    return window->grab().toImage().convertToFormat(QImage::Format_ARGB32);
}

int alphaAt(QWidget *widget, const QPoint &where)
{
    const auto picture = pictureOf(widget->window());
    const auto at = QPointF(widget->mapTo(widget->window(), where)) * picture.devicePixelRatio();
    return qAlpha(picture.pixel(at.toPoint()));
}

// Counts windows the system has to make again.
class SurfacesLost final : public QObject
{
public:
    SurfacesLost() { qApp->installEventFilter(this); }
    int count = 0;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        const auto *window = object->isWindowType() ? static_cast<QWindow *>(object) : nullptr;
        if (window && event->type() == QEvent::PlatformSurface && (window->type() == Qt::Window || window->type() == Qt::Dialog)
            && static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
            ++count;
        return false;
    }
};

// A place of each part, in windows that are open.
struct Place
{
    Part part;
    std::function<QWidget *()> widget;
    std::function<QPoint(const QWidget *)> where;
};

template<typename Type>
QSpinBox *numberOf(Type *window, const QString &title)
{
    for (auto *box : window->template findChildren<QSpinBox *>())
        if (box->window() == window && box->accessibleName() == title) // not of a window that belongs to it
            return box;
    return nullptr;
}

double differenceOf(const QImage &a, const QImage &b)
{
    if (a.size() != b.size())
        return 1;
    int other = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const QRgb one = a.pixel(x, y), two = b.pixel(x, y);
            other += qAbs(qRed(one) - qRed(two)) > 8 || qAbs(qGreen(one) - qGreen(two)) > 8 || qAbs(qBlue(one) - qBlue(two)) > 8 || qAlpha(one) != qAlpha(two);
        }
    return double(other) / (a.width() * a.height());
}

// Settings and looks: odd values, one look saved, compared and read again.
void checkValues(const QString &folder)
{
    const auto odd = fromYaml(YAML::Load("{enabled: true, background: 900, cards: -5, tables: many, menus: [1]}"));
    if (!odd.enabled || odd.of(Part::Background) != Most || odd.of(Part::Cards) != 0 || odd.of(Part::Tables) != 0 || odd.of(Part::Menus) != 0)
        fault(QStringLiteral("odd values in the settings are not put right"));
    Look plain, look;
    look.name = QStringLiteral("Glass");
    look.transparency.enabled = true;
    for (int part = 0; part < Parts; ++part)
        look.transparency.level[size_t(part)] = part + 1;
    const QString file = folder + QStringLiteral("/look.yaml");
    const auto again = exportLook(look, file) ? importLook(file) : std::nullopt;
    if (!again || !again->transparency.enabled || again->transparency.level != look.transparency.level)
        fault(QStringLiteral("a look's file does not keep the transparency"));
    if (plain.sameAppearance(look) || !lookDifferences(plain, look).contains(QStringLiteral("transparency")))
        fault(QStringLiteral("a look with transparency counts as the same as one without"));
    look.transparency.enabled = false;
    if (!plain.sameAppearance(look))
        fault(QStringLiteral("levels count while transparency is off"));
    // Small steps first: the user found 1 % of the straight scale clearly
    // visible (2026-12-27).
    const auto before = current();
    auto steps = before;
    steps.enabled = true;
    double last = 1;
    for (const auto &[level, share] : {std::pair{0, 0.0}, {10, 0.005}, {50, 0.125}, {100, 0.5}}) {
        steps.level[size_t(Part::Cards)] = level;
        set(steps);
        if (Platform::has(Platform::Feature::SeeThroughWindows) && qAbs(1 - solid(Part::Cards) - share) > 0.0005)
            fault(QStringLiteral("level %1 lets %2 through").arg(level).arg(1 - solid(Part::Cards)));
        if (solid(Part::Cards) > last)
            fault(QStringLiteral("a higher level lets less through"));
        last = solid(Part::Cards);
    }
    set(before);
}

// Outside a rounded corner of the session list is the window's background, as
// beside it, and the corner is really round.
void checkCorner(QWidget *window, const QTreeWidget *sessions, const char *when)
{
    if (!sessions || RoundedCorners::radius() < 4)
        return;
    const auto picture = pictureOf(window);
    // The frame's line, which some themes draw inside the list's edge.
    const QPoint edge = sessions->mapTo(window, QPoint(0, 0));
    const QRgb beside = picture.pixel(edge.x() + sessions->width() / 2, edge.y() - 1);
    const auto far = [beside](QRgb colour) {
        return qAbs(qRed(colour) - qRed(beside)) + qAbs(qGreen(colour) - qGreen(beside)) + qAbs(qBlue(colour) - qBlue(beside)) + qAbs(qAlpha(colour) - qAlpha(beside));
    };
    const int middle = edge.y() + sessions->height() / 2;
    int line = 0;
    while (line < sessions->frameWidth() && far(picture.pixel(edge.x() + line, middle)) <= 6)
        ++line;
    if (const QRgb corner = picture.pixel(edge.x() + line, edge.y() + line); far(corner) > 12)
        fault(QStringLiteral("%1: the list's corner is not round (%2 beside %3)").arg(QString::fromLatin1(when)).arg(corner, 0, 16).arg(beside, 0, 16));
}

}

void SeeThroughTest::run(MainWindow *window, const QString &folder)
{
    QDir().mkpath(folder);
    window->openLocalTerminal();
    settle(1500); // the shell's first lines, and the size shown in the terminal
    window->showPreferences(QStringLiteral("appearance-effects"));
    settle(600);
    QWidget *preferences = nullptr;
    QCheckBox *enabled = nullptr;
    for (auto *top : QApplication::topLevelWidgets())
        if (auto *number = top->isVisible() ? numberOf(top, QStringLiteral("Background")) : nullptr) {
            preferences = top;
            // The switch of the same card.
            for (auto *card = number->parentWidget(); card && !enabled; card = card->parentWidget())
                enabled = card->findChild<QCheckBox *>();
        }
    if (!preferences || !enabled) {
        fault(QStringLiteral("Preferences → Appearance → Effects did not open"));
        QApplication::exit(1);
        return;
    }
    // Looked up each time: Preferences makes its pages again after a look.
    const auto numbersNow = [preferences] {
        QList<QSpinBox *> found;
        for (auto *box : preferences->findChildren<QSpinBox *>())
            if (box->objectName() == QStringLiteral("transparencyLevel"))
                found.append(box);
        return found;
    };
    const auto switchNow = [numbersNow]() -> QCheckBox * {
        const auto found = numbersNow();
        QWidget *card = found.isEmpty() ? nullptr : found.first();
        while (card && card->objectName() != QStringLiteral("settingsCard"))
            card = card->parentWidget();
        return card ? card->findChild<QCheckBox *>() : nullptr;
    };
    auto numbers = numbersNow();
    if (numbers.size() != Parts)
        fault(QStringLiteral("%1 levels instead of %2").arg(numbers.size()).arg(Parts));
    for (const auto *number : std::as_const(numbers))
        if (number->isEnabled() || number->value() != 0)
            fault(QStringLiteral("%1 is not greyed at 0 % while it is off").arg(number->accessibleName()));
    checkValues(folder);
    if (const QString problem = Platform::problem(Platform::Feature::SeeThroughWindows); !problem.isEmpty()) {
        bool told = false;
        for (const auto *label : preferences->findChildren<QLabel *>())
            told = told || (label->isVisible() && label->text() == problem);
        if (enabled->isEnabled() || !told)
            fault(QStringLiteral("the switch is not greyed, or the reason is not shown"));
        say(QStringLiteral("not possible here: ") + problem);
        say(QStringLiteral("see-through: done"));
        QApplication::exit(0);
        return;
    }

    QTreeWidget *sessions = nullptr;
    for (auto *tree : window->findChildren<QTreeWidget *>())
        if (tree->isVisible())
            sessions = tree;
    checkCorner(window, sessions, "solid");
    const auto mainBefore = pictureOf(window), preferencesBefore = pictureOf(preferences);
    const auto placeBefore = window->geometry();
    mainBefore.save(folder + QStringLiteral("/main-solid.png"));
    enabled->click();
    settle(500);
    if (!preferences->isVisible() || !window->isVisible())
        fault(QStringLiteral("a window is gone after switching it on"));
    for (auto *top : {static_cast<QWidget *>(window), preferences}) {
        if (!top->isVisible() || !top->windowHandle() || !top->windowHandle()->isVisible() || !top->windowHandle()->requestedFormat().hasAlpha())
            fault(QStringLiteral("%1 was not made again with an alpha channel").arg(top->windowTitle()));
    }
    if (window->geometry() != placeBefore)
        fault(QStringLiteral("the window moved or changed its size"));
    // Everything at 0 %: as solid as before.
    if (const double other = differenceOf(mainBefore, pictureOf(window)); other > 0.01)
        fault(QStringLiteral("on at 0 %: %1 % of the window looks different").arg(other * 100, 0, 'f', 1));

    auto *terminal = window->findChild<QTermWidget *>();
    auto *box = new QMessageBox(QMessageBox::Question, QStringLiteral("Test"), QStringLiteral("A question?"), QMessageBox::Yes | QMessageBox::No, preferences);
    box->setModal(false);
    box->show();
    auto *menu = new QMenu(window);
    for (const char *entry : {"One", "Two", "Three with a longer name"})
        menu->addAction(QString::fromUtf8(entry));
    menu->popup(window->mapToGlobal(QPoint(200, 200)));
    showMessageList(window->statusBar(), QStringLiteral("Test"), {}, {}, false);
    QWidget *list = window->findChild<QWidget *>(QStringLiteral("messageList"));
    auto *effects = numbers.first();
    QWidget *card = effects;
    while (card && card->objectName() != QStringLiteral("settingsCard"))
        card = card->parentWidget();
    QLineEdit *field = nullptr;
    for (auto *edit : window->findChildren<QLineEdit *>())
        if (edit->isVisible() && !qobject_cast<QAbstractSpinBox *>(edit->parentWidget()) && !qobject_cast<QComboBox *>(edit->parentWidget()))
            field = edit;
    const auto rightEnd = [](const QWidget *widget) { return QPoint(widget->width() - 12, widget->height() / 2); };
    const auto lowerEnd = [](const QWidget *widget) { return QPoint(widget->width() / 2, widget->height() - 8); };
    const auto aboveLeft = [](const QWidget *) { return QPoint(9, 9); };
    const std::vector<Place> places = {
        {Part::Background, [&] { return window->statusBar(); }, [](const QWidget *bar) { return QPoint(bar->width() / 3, bar->height() / 2); }},
        {Part::Cards, [&] { return card; }, aboveLeft},
        {Part::Messages, [&] { return box; }, [](const QWidget *) { return QPoint(5, 5); }},
        {Part::Buttons, [&] { return box->button(QMessageBox::No); }, [](const QWidget *button) { return QPoint(8, button->height() / 2); }},
        {Part::Headings, [&] { return sessions ? sessions->header()->viewport() : nullptr; }, rightEnd},
        {Part::Tables, [&] { return sessions ? sessions->viewport() : nullptr; }, lowerEnd},
        {Part::Fields, [&] { return field; }, rightEnd},
        {Part::Terminals, [&]() -> QWidget * { return terminal; }, [](const QWidget *widget) { return QPoint(20, widget->height() / 2); }},
        {Part::Lists, [&] { return list; }, aboveLeft},
        {Part::Menus, [&] { return menu; }, [](const QWidget *widget) { return QPoint(widget->width() - 14, widget->height() / 2); }},
    };
    const auto put = [&](Part part, int level) {
        for (auto *number : std::as_const(numbers))
            if (numbers.indexOf(number) == int(part))
                number->setValue(level);
    };
    for (int part = 0; part < Parts; ++part)
        put(Part(part), Level);
    settle();
    for (const auto &place : places) {
        const QString name = QString::fromLatin1(keyOf(place.part));
        auto *widget = place.widget();
        if (place.part == Part::Menus && QGuiApplication::platformName() == QStringLiteral("wayland")) {
            say(QStringLiteral("menus: not measured, Wayland opens them only for a real click"));
            continue;
        }
        if (!widget || !widget->isVisible()) {
            fault(name + QStringLiteral(": nothing of it in sight"));
            continue;
        }
        const auto where = place.where(widget);
        put(place.part, 0);
        settle(80);
        const int solidOne = alphaAt(widget, where);
        put(place.part, Level);
        settle(80);
        const int open = alphaAt(widget, where);
        say(QStringLiteral("part: %1 solid %2 see-through %3").arg(name).arg(solidOne).arg(open));
        // 40 % through one layer, or that of a second one behind it. Some
        // themes' menus let a little through by themselves.
        if (solidOne != 255 || open > 220 || open < (place.part == Part::Menus ? 130 : 150))
            fault(QStringLiteral("%1: solid %2 of 255, at %3 %4").arg(name).arg(solidOne).arg(Level).arg(open));
    }
    say(QStringLiteral("see-through: all parts on"));
    settle(qEnvironmentVariableIntValue("OPSREMOTE_TEST_SEE_THROUGH_WAIT")); // for a picture of the screen
    pictureOf(window).save(folder + QStringLiteral("/main-through.png"));
    pictureOf(preferences).save(folder + QStringLiteral("/preferences-through.png"));
    pictureOf(box).save(folder + QStringLiteral("/message-through.png"));
    pictureOf(menu).save(folder + QStringLiteral("/menu-through.png"));

    checkCorner(window, sessions, "see-through");
    // What always stays solid: text, the selected row, the main button.
    const auto solidIn = [](QWidget *widget) {
        const auto picture = pictureOf(widget->window());
        const QRect area(widget->mapTo(widget->window(), QPoint(0, 0)), widget->size());
        int found = 0;
        for (int y = qMax(0, area.top()); y <= qMin(area.bottom(), picture.height() - 1); ++y)
            for (int x = qMax(0, area.left()); x <= qMin(area.right(), picture.width() - 1); ++x)
                found += qAlpha(picture.pixel(x, y)) >= 250;
        return found;
    };
    if (terminal && solidIn(terminal) < 20)
        fault(QStringLiteral("the terminal's text is see-through"));
    if (sessions && sessions->topLevelItemCount() > 0) {
        auto *chosenBefore = sessions->currentItem();
        const bool selectedBefore = chosenBefore && chosenBefore->isSelected();
        sessions->setCurrentItem(sessions->topLevelItem(0));
        settle(80);
        const QRect row = sessions->visualItemRect(sessions->currentItem());
        if (const int alpha = alphaAt(sessions->viewport(), QPoint(row.right() - 40, row.center().y())); alpha < 250)
            fault(QStringLiteral("the selected row is see-through (%1 of 255)").arg(alpha));
        sessions->setCurrentItem(chosenBefore);
        if (!selectedBefore)
            sessions->clearSelection();
    }
    auto &main = *new AccentButton(box); // goes with the question
    main.setText(QStringLiteral("Start"));
    main.setGeometry(0, 0, 60, 24);
    main.show();
    settle(80);
    if (const int alpha = alphaAt(&main, QPoint(8, 12)); alpha != 255)
        fault(QStringLiteral("the main button is see-through (%1 of 255)").arg(alpha));
    main.hide();
    // Cards follow Preferences → Rounded corners, also while they are open.
    if (card) {
        const int chosen = RoundedCorners::radius();
        const auto cornerOf = [&](int radius) {
            RoundedCorners::setRadius(radius);
            settle(80);
            const QPoint at = card->mapTo(preferences, QPoint(1, 1));
            return pictureOf(preferences).pixel(at.x(), at.y());
        };
        const QRgb square = cornerOf(0), round = cornerOf(10);
        RoundedCorners::setRadius(chosen);
        const QPoint beside = card->mapTo(preferences, QPoint(-3, 1));
        const QRgb outside = pictureOf(preferences).pixel(beside.x(), beside.y());
        if (square == round || round != outside)
            fault(QStringLiteral("a card's corner does not follow the setting (square %1, 10 px %2, beside it %3)").arg(square, 0, 16).arg(round, 0, 16).arg(outside, 0, 16));
    }
    // A card keeps its line.
    if (card) {
        const auto picture = pictureOf(preferences);
        const QPoint at = card->mapTo(preferences, QPoint(0, 40));
        if (picture.pixel(at.x(), at.y()) == picture.pixel(at.x() + 4, at.y()))
            fault(QStringLiteral("a card has lost its line"));
    }
    // A terminal flashing for the bell comes back as see-through as before.
    if (terminal) {
        const QPoint blank(20, terminal->height() / 2);
        terminal->receiveData("\a", 1);
        settle(500);
        if (const int alpha = alphaAt(terminal, blank); alpha < 150 || alpha > 156)
            fault(QStringLiteral("after the bell the terminal is at %1 of 255").arg(alpha));
    }
    const auto applied = [&](const Look &look) {
        window->applyLook(look);
        // Preferences makes its pages again, and the old ones go.
        settle(300);
        for (int waited = 0; waited < 10000 && numbersNow().size() != Parts; waited += 100)
            settle(100);
    };
    // A look without it switches it off, and the numbers stay for later.
    const Look glass = window->currentLook();
    Look plain = glass;
    plain.transparency = {};
    SurfacesLost lost;
    applied(plain);
    if (enabled = switchNow(); !enabled || enabled->isChecked() || current().of(Part::Cards) != Level)
        fault(QStringLiteral("a look without transparency does not switch it off, or loses the numbers"));
    // Only the Messages and Transfers lists, which show the window under them:
    // no window has to be made again for that (no. 215, the user's look).
    Look lists = plain;
    lists.transparency.enabled = true;
    lists.transparency.level[size_t(Part::Lists)] = 49;
    const int forGlass = std::exchange(lost.count, 0);
    applied(lists);
    if (!on() || solid(Part::Lists) >= 1)
        fault(QStringLiteral("a look with see-through lists does not switch them on"));
    applied(plain);
    say(QStringLiteral("windows made again: %1 for see-through windows, %2 for see-through lists").arg(forGlass).arg(lost.count));
    if (lost.count > 0)
        fault(QStringLiteral("see-through lists made %1 windows again").arg(lost.count));
    if (forGlass == 0)
        fault(QStringLiteral("windows made again are not seen by this test"));
    applied(glass);
    if (enabled = switchNow(); !enabled || !enabled->isChecked() || !box->isVisible()) {
        fault(QStringLiteral("a look with transparency does not switch it on, or closed an open question"));
        QApplication::exit(1);
        return;
    }
    numbers = numbersNow();
    if (numbers.size() != Parts)
        fault(QStringLiteral("after a look: %1 levels instead of %2").arg(numbers.size()).arg(Parts));

    menu->close();
    box->close();
    delete box;
    if (list)
        list->window()->findChild<QWidget *>(QStringLiteral("messageList"))->parentWidget()->close();
    settle(500); // saved after a rest
    enabled->click();
    settle(500);
    for (const auto *number : std::as_const(numbers))
        if (number->isEnabled() || number->value() != Level)
            fault(QStringLiteral("%1 is not greyed with its number kept").arg(number->accessibleName()));
    const auto after = pictureOf(window);
    after.save(folder + QStringLiteral("/main-solid-again.png"));
    if (const double other = differenceOf(mainBefore, after); other > 0.01)
        fault(QStringLiteral("off again: %1 % of the window looks different").arg(other * 100, 0, 'f', 1));
    const auto preferencesAfter = pictureOf(preferences);
    if (preferencesAfter.size() != preferencesBefore.size() || qAlpha(preferencesAfter.pixel(3, 60)) != 255)
        fault(QStringLiteral("off again: Preferences is not as before"));
    if (window->geometry() != placeBefore)
        fault(QStringLiteral("off again: the window moved or changed its size"));
    say(QStringLiteral("see-through: done"));
    QApplication::exit(0);
}
