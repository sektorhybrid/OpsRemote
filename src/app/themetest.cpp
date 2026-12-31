// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "themes.h"
#include "themetest.h"

#include "onesteptest.h"

#include "mainwindow_p.h"
#include "availabilitynote.h"
#include "accentbutton.h"
#include "kvantumthemes.h"
#include "mainwindow.h"
#include "opsremotestyle.h"
#include "paintedtexts.h"
#include "picturecolours.h"
#include "statusindicators.h"
#include "visualrules.h"

#include <QFileInfo>
#include <QComboBox>
#include <QAbstractAnimation>
#include <QAbstractItemView>
#include <QApplication>
#include <QDir>
#include <QMouseEvent>
#include <QMessageBox>
#include <QListWidget>
#include <QKeyEvent>
#include <QDialog>
#include <QEventLoop>
#include <QGridLayout>
#include <QHeaderView>
#include <QImage>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOption>
#include <QTabBar>
#include <QTabWidget>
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

// A text on a shaded ground, where it is hardest to read: against each colour
// of the ground just before its first letter.
double leastContrast(QWidget *widget, const QRect &part, const QColor &text)
{
    const QImage before = widget->grab(QRect(part.left() - 2, part.top(), 1, part.height())).toImage().convertToFormat(QImage::Format_RGB32);
    double least = 21;
    for (int y = 0; y < before.height(); ++y)
        least = qMin(least, contrastOf(before.pixelColor(0, y), text));
    return least;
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

// Whether something of what was there before is still seen through a window's
// ground, in front or behind others (WhiteSur light, 2026-12-29).
bool letsThrough(const QStyle &style, const QWidget *window)
{
    for (const auto group : {QPalette::Active, QPalette::Inactive}) {
        QRgb seen[2];
        for (const int before : {0, 1}) {
            QStyleOption option;
            option.initFrom(window);
            option.rect = QRect(0, 0, 60, 60);
            option.palette = style.standardPalette();
            option.palette.setCurrentColorGroup(group);
            option.state.setFlag(QStyle::State_Active, group == QPalette::Active);
            QImage picture(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
            picture.fill(before == 0 ? Qt::red : Qt::green);
            QPainter painter(&picture);
            style.drawPrimitive(QStyle::PE_Widget, &option, &painter, window);
            painter.end();
            seen[before] = picture.pixel(30, 30);
        }
        if (seen[0] != seen[1])
            return true;
    }
    return false;
}

// The arrow of a closed line, as this style draws it now.
ListArrow::Kind arrowOf(const QStyle &style, const QWidget *list)
{
    QStyleOptionViewItem option;
    option.initFrom(list);
    option.rect = QRect(0, 0, 24, 24);
    option.state = QStyle::State_Children | QStyle::State_Enabled | QStyle::State_Active;
    QImage picture(96, 96, QImage::Format_ARGB32_Premultiplied);
    picture.setDevicePixelRatio(4);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    style.drawPrimitive(QStyle::PE_IndicatorBranch, &option, &painter, list);
    painter.end();
    return ListArrow::recognised(picture);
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

// Another theme is chosen while many bars are moving (no. 216): Kvantum
// stopped them by walking through a list it was taking them out of.
void leaveWhileMoving()
{
    constexpr int Bars = 60;
    std::unique_ptr<QStyle> style(MainWindow::newUiStyle(QStringLiteral("kvantum:KvArc")));
    if (!style)
        return;
    QWidget window;
    auto *lines = new QGridLayout(&window);
    for (int bar = 0; bar < Bars; ++bar) {
        auto *moving = new QProgressBar;
        moving->setRange(0, 0);
        moving->setStyle(style.get());
        lines->addWidget(moving, bar / 4, bar % 4);
    }
    window.resize(800, 600);
    window.show();
    settle(300);
    const auto running = window.findChildren<QAbstractAnimation *>().size();
    style.reset();
    say(QStringLiteral("left with %1 bars moving").arg(running));
    if (running < Bars / 2)
        say(QStringLiteral("FAULT only %1 of %2 bars were moving").arg(running).arg(Bars));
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
        // Under a tab widget, as every tab bar of ours: styles look at that.
        QTabWidget pages(&window);
        for (const char *name : {"chosen tab", "other tab"})
            pages.addTab(new QWidget, QString::fromUtf8(name));
        layout.addWidget(&pages);
        QFont large = QApplication::font();
        large.setPixelSize(18);
        large.setBold(true);
        list->setFont(large);
        const QPalette palette = style->standardPalette();
        for (QWidget *widget : {&window, static_cast<QWidget *>(list), static_cast<QWidget *>(list->header()), list->viewport(), static_cast<QWidget *>(main), static_cast<QWidget *>(plain), static_cast<QWidget *>(&pages), static_cast<QWidget *>(pages.tabBar())}) {
            widget->setStyle(style.get());
            widget->setPalette(palette);
        }
        window.setWindowTitle(QStringLiteral("rows"));
        window.resize(420, 260);
        window.show();
        list->setCurrentItem(list->topLevelItem(1));
        if (isShaded(*style, &window))
            say(QStringLiteral("FAULT %1: the window's background is shaded").arg(key));
        if (ours && letsThrough(*style, &window))
            say(QStringLiteral("FAULT %1: what was there before is seen through the window").arg(key));
        // The arrows of lists: the theme's kind, or the chosen one everywhere.
        for (const auto kind : {ListArrow::Kind::AsTheme, ListArrow::Kind::Triangle, ListArrow::Kind::Pointed, ListArrow::Kind::Thin}) {
            const auto wanted = kind != ListArrow::Kind::AsTheme ? kind : themeValues(key).listArrow;
            ListArrow::setChosen(kind);
            const auto shown = arrowOf(*style, list);
            if (wanted != ListArrow::Kind::AsTheme && shown != wanted)
                say(QStringLiteral("FAULT %1: the arrow of a list is %2, not %3").arg(key, ListArrow::key(shown), ListArrow::key(wanted)));
        }
        ListArrow::setChosen(ListArrow::Kind::AsTheme);
        QLineEdit other; // takes the front from it
        other.setWindowTitle(QStringLiteral("other"));
        QStringList values, tabs;
        double inFront[2] = {};
        for (const bool front : {true, false}) {
            QWidget *first = front ? &window : &other;
            first->show();
            first->activateWindow();
            // A field that can be typed in: a window with nothing to type in
            // does not take the front here.
            (front ? static_cast<QWidget *>(list) : &other)->setFocus();
            VisualRules::bringToFront(first);
            settle(30);
            const QString where = front ? QStringLiteral("in front") : QStringLiteral("in the background");
            if (window.isActiveWindow() != front) {
                say(QStringLiteral("FAULT %1: could not be put %2 (active: %3, other shown: %4)").arg(key, where, QApplication::activeWindow() ? QString::fromLatin1(QApplication::activeWindow()->metaObject()->className()) + QApplication::activeWindow()->windowTitle() : QStringLiteral("none")).arg(other.isVisible()));
                continue;
            }
            // A tab in a window behind another one (Mojave Dark 4.1, no. 198).
            QImage behindTabs(pages.tabBar()->size(), QImage::Format_RGB32);
            behindTabs.fill(window.palette().color(QPalette::Window));
            for (const auto &[text, part, colour] : paintedTexts(pages.tabBar(), behindTabs)) {
                const double value = leastContrast(pages.tabBar(), part, colour);
                const bool chosen = text.startsWith(QLatin1String("chosen"));
                if (front)
                    inFront[chosen] = value;
                else if (ours && value < inFront[chosen] && value < (chosen ? 3 : 4.5)) // as private/4-test/visual.md asks
                    say(QStringLiteral("FAULT %1: the text of the %2 is too pale in the background (contrast %3, in front %4)").arg(key, text).arg(value, 0, 'f', 1).arg(inFront[chosen], 0, 'f', 1));
                tabs.append(QStringLiteral("%1 %2 %3").arg(text.section(QLatin1Char(' '), 0, 0), front ? QStringLiteral("front") : QStringLiteral("back")).arg(value, 0, 'f', 1));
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
        say(QStringLiteral("tabs %1: %2").arg(key, tabs.join(QLatin1Char(' '))));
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
    leaveWhileMoving();
    say(QStringLiteral("themes: %1 done").arg(themes));
    QApplication::exit(0);
}

void ThemeTest::listLooks(MainWindow *window)
{
    for (auto *menu : window->findChildren<QMenu *>()) {
        if (menu->title().remove(QLatin1Char('&')) != QStringLiteral("Look"))
            continue;
        emit menu->aboutToShow();
        // With a folder: their pictures, and one of the session types' list.
        if (const QFileInfo folder(qEnvironmentVariable("OPSREMOTE_TEST_LOOK_MENU")); folder.isDir()) {
            menu->grab().save(folder.filePath() + QStringLiteral("/look-menu.png"));
            for (auto *action : menu->actions())
                if (action->menu())
                    action->menu()->grab().save(folder.filePath() + QStringLiteral("/look-flavors-%1.png").arg(action->text()));
            QComboBox types;
            types.addItems(mainwindow_p::sessionProtocols());
            types.setMaxVisibleItems(20);
            markOtherSystem(&types, types.findText(QStringLiteral("WSL")), Platform::Feature::WslSessions);
            types.show();
            types.showPopup();
            QEventLoop drawn;
            QTimer::singleShot(400, &drawn, &QEventLoop::quit);
            drawn.exec();
            types.view()->window()->grab().save(folder.filePath() + QStringLiteral("/session-types.png"));
            types.hidePopup();
        }
        QList<QAction *> entries;
        for (auto *action : menu->actions())
            entries += action->menu() ? action->menu()->actions() : QList<QAction *>{action};
        for (const auto *action : std::as_const(entries))
            if (!action->isSeparator())
                say(QStringLiteral("look entry: %1 | %2 | %3").arg(action->text(), action->isEnabled() ? QStringLiteral("can be chosen") : QStringLiteral("greyed"), action->toolTip()));
    }
    for (const auto *log : window->findChildren<MessageLog *>())
        for (const auto &entry : log->entries())
            say(QStringLiteral("message: ") + entry.text);
    say(QStringLiteral("look entries done"));
    QApplication::exit(0);
}

namespace {

// Every time the page of Preferences in front is drawn: is it lower than what
// is on it needs?
class SqueezeWatch final : public QObject
{
public:
    QWidget *window = nullptr;
    int drawn = 0;
    int squeezed = 0;
    QString worst;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::Paint || !watched->isWidgetType())
            return false;
        auto *widget = static_cast<QWidget *>(watched);
        auto *viewport = widget->parentWidget();
        auto *area = viewport ? qobject_cast<QScrollArea *>(viewport->parentWidget()) : nullptr;
        if (!area || area->widget() != widget || !widget->layout() || widget->window() != window)
            return false;
        ++drawn;
        const auto *layout = widget->layout();
        const int needed = layout->hasHeightForWidth() ? layout->minimumHeightForWidth(widget->width()) : layout->minimumSize().height();
        if (widget->height() < needed) {
            ++squeezed;
            worst = QStringLiteral("%1 high, needs %2, %3 wide").arg(widget->height()).arg(needed).arg(widget->width());
        }
        return false;
    }
};

}

void ThemeTest::changeLooks(MainWindow *window, const QString &folder)
{
    QDir().mkpath(folder);
    window->showPreferences(QStringLiteral("appearance-looks"));
    settle(600);
    const auto visible = [](const char *name) -> QListWidget * {
        for (auto *widget : QApplication::allWidgets())
            if (widget->objectName() == QLatin1String(name) && widget->isVisible())
                return qobject_cast<QListWidget *>(widget);
        return nullptr;
    };
    const auto areaOf = [](QWidget *widget) -> QScrollArea * {
        for (auto *parent = widget->parentWidget(); parent; parent = parent->parentWidget())
            if (auto *area = qobject_cast<QScrollArea *>(parent))
                return area;
        return nullptr;
    };
    // Light and dark in turn, so that every change is a large one.
    QList<Look> light, dark, order;
    for (const auto &look : builtInLooks(true))
        if (window->missingForLook(look).isEmpty())
            (window->lookKind(look) == QStringLiteral("Dark") ? dark : light) << look;
    for (qsizetype i = 0; i < qMax(light.size(), dark.size()); ++i)
        order << dark[i % dark.size()] << light[i % light.size()];
    constexpr int Scrolled = 40;
    int faults = 0, drawn = 0;
    SqueezeWatch watch;
    qApp->installEventFilter(&watch);
    for (const auto &look : std::as_const(order)) {
        auto *list = visible("looksList");
        if (!list) {
            say(QStringLiteral("change looks: no list"));
            break;
        }
        areaOf(list)->verticalScrollBar()->setValue(Scrolled);
        list->setFocus();
        settle(50);
        watch.window = list->window();
        watch.drawn = watch.squeezed = 0;
        // In one step: nothing looks different after the first paint (no. 240).
        QStringList wrong = OneStepTest::change(window, look, 400, folder);
        list = visible("looksList");
        auto *pages = visible("settingsNavigation");
        // A window behind others may not be drawn at all (macOS).
        drawn += watch.drawn > 0 ? 1 : 0;
        if (watch.squeezed > 0)
            wrong << QStringLiteral("drawn squeezed %1 times (%2)").arg(watch.squeezed).arg(watch.worst);
        if (!list || areaOf(list)->verticalScrollBar()->value() != Scrolled)
            wrong << QStringLiteral("scrolled away");
        if (!list || list->window()->focusWidget() != list)
            wrong << QStringLiteral("the list lost the keyboard");
        double least = 21;
        for (int row = 0; pages && row < pages->count(); ++row) {
            if (pages->item(row)->isHidden() || pages->item(row)->icon().isNull())
                continue;
            const QRect line = pages->visualItemRect(pages->item(row));
            const int width = pages->item(row)->icon().actualSize(pages->iconSize()).width();
            least = qMin(least, readability(pages->viewport()->grab(QRect(line.left() + 3, line.top() + 2, width + 4, line.height() - 4)).toImage().convertToFormat(QImage::Format_RGB32)));
        }
        if (least < Readable)
            wrong << QStringLiteral("an icon at the left cannot be seen (%1)").arg(least, 0, 'f', 1);
        if (list)
            list->window()->grab().save(folder + QStringLiteral("/%1.png").arg(QString(look.id).replace(QLatin1Char(':'), QLatin1Char('-'))));
        faults += wrong.isEmpty() ? 0 : 1;
        say(QStringLiteral("change looks: %1: %2").arg(look.id, wrong.isEmpty() ? QStringLiteral("fine, icons %1").arg(least, 0, 'f', 1) : wrong.join(QStringLiteral(", "))));
    }
    // Tab goes on from the list (no. 231).
    if (auto *list = visible("looksList")) {
        QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
        list->setFocus();
        QApplication::sendEvent(list, &tab);
        const bool onward = list->window()->focusWidget() != list;
        faults += onward ? 0 : 1;
        say(QStringLiteral("change looks: Tab %1").arg(onward ? QStringLiteral("goes on") : QStringLiteral("stays in the list")));
    }
    qApp->removeEventFilter(&watch);
    say(QStringLiteral("change looks: %1 changes, %2 drawn, %3 with faults").arg(order.size()).arg(drawn).arg(faults));
    QApplication::exit(faults == 0 ? 0 : 1);
}

void ThemeTest::useLooks(MainWindow *window, const QString &folder)
{
    const auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    window->showPreferences(QStringLiteral("appearance-looks"));
    wait(600);
    QListWidget *list = nullptr;
    const auto find = [&list] {
        list = nullptr;
        for (auto *widget : QApplication::allWidgets())
            if (widget->objectName() == QStringLiteral("looksList") && widget->isVisible())
                list = qobject_cast<QListWidget *>(widget);
    };
    find();
    if (!list) {
        say(QStringLiteral("use looks: no list"));
        QApplication::exit(1);
        return;
    }
    const auto state = [&](const char *step) {
        wait(300);
        find();
        if (!list)
            return say(QStringLiteral("use looks: %1: no list").arg(QLatin1String(step)));
        QStringList own;
        for (const auto &look : window->ownLooks())
            own << look.fullName();
        const QString id = window->matchingLookId();
        QString inUse = id;
        for (const auto &look : window->ownLooks())
            if (look.id == id)
                inUse = QStringLiteral("own ") + look.fullName();
        say(QStringLiteral("use looks: %1 | in use %2 | row %3 | own: %4")
                .arg(QLatin1String(step), inUse, list->currentItem() ? list->currentItem()->text() : QString(), own.join(QStringLiteral("; "))));
        for (auto *parent = list->parentWidget(); parent; parent = parent->parentWidget())
            if (auto *area = qobject_cast<QScrollArea *>(parent); area && list->currentItem())
                area->ensureVisible(0, list->mapTo(area->widget(), list->visualItemRect(list->currentItem()).bottomLeft()).y() + 60);
        list->window()->grab().save(folder + QStringLiteral("/%1.png").arg(QLatin1String(step)));
    };
    // The previews stand at the right end: 40 px each, 12 apart, 12 to the edge.
    const auto click = [&](const char *theme, int fromEnd) {
        const auto found = list->findItems(QLatin1String(theme), Qt::MatchExactly);
        if (found.isEmpty())
            return say(QStringLiteral("use looks: no row %1").arg(QLatin1String(theme)));
        list->scrollToItem(found.first());
        const QRect row = list->visualItemRect(found.first());
        const QPointF at(row.right() - 12 - 20 - fromEnd * 52, row.center().y());
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, at, list->viewport()->mapToGlobal(at), Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(list->viewport(), &event);
        }
    };
    // Answers the window that asks for the names, after a picture of it.
    const auto answer = [&](const char *picture, const char *theme, const char *variant, const std::function<void()> &open) {
        QTimer::singleShot(300, window, [&, picture, theme, variant] {
            auto *dialog = QApplication::activeModalWidget();
            auto *themeBox = dialog ? dialog->findChild<QLineEdit *>(QStringLiteral("lookTheme")) : nullptr;
            auto *variantField = dialog ? dialog->findChild<QLineEdit *>(QStringLiteral("lookVariant")) : nullptr;
            if (!themeBox || !variantField)
                return say(QStringLiteral("use looks: no window for %1").arg(QLatin1String(picture)));
            say(QStringLiteral("use looks: %1 offers %2, %3").arg(QLatin1String(picture), themeBox->text(), variantField->text()));
            dialog->grab().save(folder + QStringLiteral("/%1.png").arg(QLatin1String(picture)));
            themeBox->setText(QLatin1String(theme));
            variantField->setText(QLatin1String(variant));
            for (auto *button : dialog->findChildren<QPushButton *>())
                if (button->text().remove(QLatin1Char('&')) != QStringLiteral("Cancel"))
                    return button->isEnabled() ? button->click() : (say(QStringLiteral("use looks: refused")), static_cast<QDialog *>(dialog)->reject());
        });
        open();
    };
    const auto press = [&](const char *text) {
        for (auto *button : list->parentWidget()->findChildren<QPushButton *>())
            if (button->text().remove(QLatin1Char('&')) == QString::fromUtf8(text))
                return button->click(); // the page may be new after it
    };
    const auto choose = [&](const char *text) {
        for (auto *menu : list->parentWidget()->findChildren<QMenu *>())
            for (auto *action : menu->actions())
                if (action->text() == QString::fromUtf8(text))
                    return action->trigger();
    };
    state("start");
    click("Nord", 0);
    state("light-clicked");
    QKeyEvent left(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
    QApplication::sendEvent(list, &left);
    state("left-pressed");
    answer("save-window", "Office", "Evening", [&] { press("Save as New Look…"); });
    state("saved");
    click("Nord", 0);
    wait(300);
    find(); // the page was made anew by the click
    answer("save-window-2", "Office", "Day", [&] { press("Save as New Look…"); });
    state("second-variant");
    answer("save-window-3", "Nord", "Mine", [&] { press("Save as New Look…"); });
    answer("rename-window", "Work", "Morning", [&] { choose("Rename…"); });
    state("renamed");
    QTimer::singleShot(300, window, [] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            box->button(QMessageBox::Yes)->click();
    });
    choose("Delete");
    state("deleted");
    say(QStringLiteral("use looks: done"));
    QApplication::exit(0);
}
