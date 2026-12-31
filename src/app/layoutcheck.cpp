// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "layoutcheck.h"

#include "icons.h"

#include "accentbutton.h"
#include "elidedcombobox.h"
#include "mainwindow.h"
#include "onesteptest.h"
#include "nettools/toolpage.h"
#include "picturecolours.h"
#include "settingsnavigation.h"
#include "statusindicators.h"
#include "statusline.h"
#include "tabactivity.h"
#include "visualrules.h"

#include <QElapsedTimer>
#include <QHash>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QEventLoop>
#include <QFormLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QToolButton>
#include <QTreeWidget>
#include <QPalette>
#include <QPointer>
#include <QMenuBar>
#include <QMenu>
#include <QAction>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProxyStyle>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStyleOptionComboBox>
#include <QTabBar>
#include <QTabWidget>
#include <QTextEdit>
#include <QTimer>
#include <QToolTip>

#include <qtermwidget.h>

#include <QtMath>

#include <cstdio>
#include <functional>
#include <memory>

namespace {

// Smaller than this, a field cannot be used or read.
constexpr int UsableWidth = 12;
constexpr int UsableHeight = 8;

struct Totals
{
    int pages = 0;
    int notShown = 0;
    int fields = 0;
    int empty = 0;
    int cut = 0;
    int pictures = 0;
    int bars = 0;
};

class MacFormRule final : public QProxyStyle
{
public:
    using QProxyStyle::QProxyStyle;
    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
                  QStyleHintReturn *data) const override
    {
        if (hint == SH_FormLayoutFieldGrowthPolicy)
            return QFormLayout::FieldsStayAtSizeHint;
        return QProxyStyle::styleHint(hint, option, widget, data);
    }
};

void settle(int milliseconds = 60)
{
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
    // Also when the program is slow: one layout sets off the next (a wrapped
    // text's height), and measured in between, texts were "cut" that fit 0.2 s
    // later (memory check, 2026-12-28). Only the layouts still waiting: with
    // everything that waits, a page took three times as long on macOS.
    for (int round = 0; round < 10; ++round)
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
}

void say(const QString &line)
{
    std::printf("%s\n", qPrintable(line));
    std::fflush(stdout);
}

// A part of another control (a drop-down's text field, a list's scroll bar).
bool isPart(const QWidget *widget, const QWidget *page)
{
    for (auto *parent = widget->parentWidget(); parent && parent != page; parent = parent->parentWidget())
        if (qobject_cast<QComboBox *>(parent) || qobject_cast<QAbstractSpinBox *>(parent)
            || qobject_cast<QAbstractItemView *>(parent) || qobject_cast<QTabBar *>(parent)
            || qobject_cast<QLineEdit *>(parent) || qobject_cast<QScrollBar *>(parent)
            || qobject_cast<QTermWidget *>(parent) || qobject_cast<QPlainTextEdit *>(parent)
            || qobject_cast<QTextEdit *>(parent))
            return true;
    return false;
}

QString textOf(const QWidget *widget)
{
    if (auto *label = qobject_cast<const QLabel *>(widget))
        return label->text();
    if (auto *button = qobject_cast<const QAbstractButton *>(widget))
        return button->text();
    if (auto *combo = qobject_cast<const QComboBox *>(widget))
        return combo->currentText();
    if (auto *spin = qobject_cast<const QAbstractSpinBox *>(widget))
        return spin->text();
    if (auto *edit = qobject_cast<const QLineEdit *>(widget))
        return edit->text().isEmpty() ? edit->placeholderText() : QString();
    if (auto *header = qobject_cast<const QHeaderView *>(widget); header && header->model()) {
        QStringList titles;
        for (int section = 0; section < header->count(); ++section)
            titles << header->model()->headerData(section, header->orientation()).toString();
        return titles.join(QStringLiteral(" | "));
    }
    return {};
}

bool isField(const QWidget *widget)
{
    if (auto *label = qobject_cast<const QLabel *>(widget))
        return !label->text().isEmpty();
    return qobject_cast<const QAbstractButton *>(widget) || qobject_cast<const QComboBox *>(widget)
           || qobject_cast<const QAbstractSpinBox *>(widget) || qobject_cast<const QLineEdit *>(widget)
           || qobject_cast<const QAbstractItemView *>(widget) || qobject_cast<const QPlainTextEdit *>(widget)
           || qobject_cast<const QTextEdit *>(widget) || qobject_cast<const QTermWidget *>(widget);
}

// How many pixels of the text do not fit (0: it fits).
int missing(const QWidget *widget)
{
    if (auto *label = qobject_cast<const QLabel *>(widget)) {
        // These shorten their text on purpose.
        if (dynamic_cast<const StatusLine *>(widget))
            return 0;
        if (label->wordWrap())
            return qMax(0, label->heightForWidth(label->width()) - label->height());
        return qMax(0, label->sizeHint().width() - label->width());
    }
    if (auto *box = qobject_cast<const QCheckBox *>(widget); box || qobject_cast<const QRadioButton *>(widget)) {
        // The room beside the box, as the style draws the text (its suggested
        // size can be too small: macOS, 2026-12-24).
        auto *button = qobject_cast<const QAbstractButton *>(widget);
        if (button->text().isEmpty())
            return 0;
        QStyleOptionButton option;
        option.initFrom(button);
        option.text = button->text();
        const int room = button->style()->subElementRect(box ? QStyle::SE_CheckBoxContents : QStyle::SE_RadioButtonContents,
                                                         &option, button).width();
        return qMax(0, button->fontMetrics().size(Qt::TextShowMnemonic, button->text()).width() - room);
    }
    if (auto *edit = qobject_cast<const QLineEdit *>(widget)) {
        // The hint shown while it is empty.
        if (!edit->text().isEmpty() || edit->placeholderText().isEmpty())
            return 0;
        const int lost = qMax(0, edit->fontMetrics().horizontalAdvance(edit->placeholderText()) + 4 - edit->width());
        // A path found on this computer can have any length: the field ends it
        // in "…", and hovering must show it whole.
        if (lost > 0 && edit->toolTip().contains(edit->placeholderText())) {
            say(QStringLiteral("layout shortened hint \"%1\": whole on hover").arg(edit->placeholderText()));
            return 0;
        }
        return lost;
    }
    if (auto *header = qobject_cast<const QHeaderView *>(widget)) {
        int most = 0;
        for (int section = 0; header->orientation() == Qt::Horizontal && section < header->count(); ++section)
            if (!header->isSectionHidden(section) && header->model())
                most = qMax(most, header->fontMetrics().horizontalAdvance(
                                      header->model()->headerData(section, Qt::Horizontal).toString())
                                      - header->sectionSize(section));
        return most;
    }
    if (auto *button = qobject_cast<const QAbstractButton *>(widget)) {
        // Its text and icon, not the suggested size: styles make buttons wider
        // than a short text needs.
        if (button->text().isEmpty())
            return 0;
        const int icon = button->icon().isNull() ? 0 : button->iconSize().width() + 4;
        const int text = button->fontMetrics().size(Qt::TextShowMnemonic, button->text()).width();
        return qMax(0, qMin(button->sizeHint().width(), text + icon) - button->width());
    }
    if (auto *combo = qobject_cast<const QComboBox *>(widget)) {
        if (combo->isEditable())
            return 0;
        QStyleOptionComboBox option;
        option.initFrom(combo);
        option.editable = false;
        // As drawn, not the field the style reports: Windows 11 draws in less.
        const int room = comboTextRoom(combo, option);
        const int icon = combo->itemIcon(combo->currentIndex()).isNull() ? 0 : combo->iconSize().width() + 4;
        const int text = qCeil(QFontMetricsF(combo->font()).horizontalAdvance(combo->currentText()));
        const int lost = qMax(0, text + icon - room);
        // OPSREMOTE_TEST_LAYOUT_ROOM=1: also says the room of every drop-down
        // text, and the colours of panels as they are seen.
        if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_LAYOUT_ROOM"))
            say(QStringLiteral("layout room \"%1\": text %2, drawn in %3, field %4, box %5, wanted %6")
                    .arg(combo->currentText()).arg(text + icon).arg(room)
                    .arg(combo->style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, combo).width())
                    .arg(combo->width()).arg(combo->sizeHint().width()));
        // Shortened on purpose: then hovering must show the whole text.
        if (auto *elided = dynamic_cast<const ElidedComboBox *>(combo); lost > 0 && elided) {
            // The "…" itself must not be cut.
            if (const int over = qCeil(QFontMetricsF(combo->font()).horizontalAdvance(elided->shownText())) + icon - room; over > 0)
                return over;
            QHelpEvent hover(QEvent::ToolTip, combo->rect().center(), combo->mapToGlobal(combo->rect().center()));
            QApplication::sendEvent(const_cast<QWidget *>(widget), &hover);
            const bool whole = QToolTip::text() == combo->currentText();
            QToolTip::hideText();
            say(QStringLiteral("layout shortened \"%1\": %2 on hover").arg(combo->currentText(), whole ? QStringLiteral("whole") : QStringLiteral("NOT whole")));
            return whole ? 0 : lost;
        }
        return lost;
    }
    if (auto *spin = qobject_cast<const QAbstractSpinBox *>(widget)) {
        auto *edit = spin->findChild<QLineEdit *>();
        return edit ? qMax(0, spin->fontMetrics().horizontalAdvance(spin->text()) - edit->width()) : 0;
    }
    return 0;
}

// How many pixels of the field are cut off by a widget around it that is
// smaller (not by a scroll area, whose content may be larger). macOS controls
// reach a few pixels beyond their place in a layout, so a tight wrapper cuts them.
int clipped(const QWidget *widget, const QWidget *page)
{
    int most = 0;
    QRect rect = widget->rect();
    for (auto *child = widget; child != page && child->parentWidget() && !child->isWindow(); child = child->parentWidget()) {
        auto *parent = child->parentWidget();
        rect.moveTopLeft(child->mapToParent(rect.topLeft()));
        if (qobject_cast<const QAbstractScrollArea *>(parent->parentWidget()))
            break;
        const QRect seen = rect & parent->rect();
        most = qMax(most, qMax(rect.width() - seen.width(), rect.height() - seen.height()));
    }
    return most;
}

// The label of the form row the field is in, to find it by.
QString rowOf(const QWidget *widget, const QWidget *page)
{
    for (auto *child = widget; child && child != page; child = child->parentWidget())
        if (auto *parent = child->parentWidget())
            for (auto *form : parent->findChildren<QFormLayout *>())
                if (auto *label = qobject_cast<QLabel *>(form->labelForField(const_cast<QWidget *>(child))))
                    return label->text();
    return {};
}

// Whether a terminal preview shows its text from the first line on (lines
// written while it was still small were scrolled away: macOS, 2026-12-24).
bool startsAtFirstLine(QTermWidget *preview)
{
    const int first = preview->historyLinesCount();
    preview->setSelectionStart(first, 0);
    preview->setSelectionEnd(first, 30);
    const auto text = preview->selectedText();
    preview->setSelectionStart(first, 0);
    preview->setSelectionEnd(first, 0);
    return text.contains(QStringLiteral("$ ls"));
}

// Reports the widget when it is a field with a fault; true for a field.
bool inspectField(QWidget *widget, const QWidget *page, const QString &name, Totals &totals)
{
    if (!widget->isVisible() || !isField(widget)
        || (isPart(widget, page) && !qobject_cast<QHeaderView *>(widget)))
        return false;
    ++totals.fields;
    // A label may be as narrow as its text (":" between an address and a port).
    auto *label = qobject_cast<const QLabel *>(widget);
    const int narrowest = label ? qMin(UsableWidth, label->fontMetrics().horizontalAdvance(label->text())) : UsableWidth;
    const bool empty = widget->width() < narrowest || widget->height() < UsableHeight;
    if (auto *preview = qobject_cast<QTermWidget *>(widget); preview && !empty
        && preview->property("opsremoteWheelField").toBool() && !startsAtFirstLine(preview)) {
        ++totals.cut;
        say(QStringLiteral("layout CUT %1: terminal preview without its first lines").arg(name));
    }
    const int outside = clipped(widget, page);
    const int lost = empty ? 0 : qMax(missing(widget), outside);
    // One pixel is rounding, not a letter.
    if (!empty && lost <= 1)
        return true;
    ++(empty ? totals.empty : totals.cut);
    const auto row = rowOf(widget, page);
    say(QStringLiteral("layout %1 %2: %3 \"%4\"%5 %6x%7%8")
            .arg(empty ? QStringLiteral("EMPTY") : QStringLiteral("CUT"), name,
                 QString::fromLatin1(widget->metaObject()->className()), textOf(widget).simplified().left(70),
                 row.isEmpty() ? QString() : QStringLiteral(" (row \"%1\")").arg(row))
            .arg(widget->width()).arg(widget->height())
            .arg(outside == lost && lost > 0 ? QStringLiteral(", %1 px cut off by the widget around it").arg(lost)
                 : lost > 0 ? QStringLiteral(", %1 px do not fit").arg(lost) : QString()));
    return true;
}

// Content wider than its scroll area: what is at the right is out of view,
// though no field is cut (SSH Tunnels' Start on a small desktop, 2026-12-26).
// Lists and texts may scroll sideways, a form may not.
void inspectSideways(QWidget *page, const QString &name, Totals &totals)
{
    auto areas = page->findChildren<QScrollArea *>();
    if (auto *own = qobject_cast<QScrollArea *>(page))
        areas.prepend(own);
    for (auto *area : areas) {
        // A window meant to be seen whole that has to scroll (SSH Tunnels in
        // macOS's own style, its bottom buttons cut, 2026-12-26).
        if (const int below = area->verticalScrollBar()->maximum();
            area->isVisible() && area->property("mustFit").toBool() && below > 0) {
            ++totals.cut;
            say(QStringLiteral("layout CUT %1: %2 px of the content are out of view at the bottom (%3 px shown)")
                    .arg(name).arg(below).arg(area->viewport()->height()));
        }
        const int hidden = area->horizontalScrollBar()->maximum();
        if (!area->isVisible() || !area->widget() || hidden <= 1)
            continue;
        ++totals.cut;
        say(QStringLiteral("layout CUT %1: %2 px of the content are out of view at the right (%3 px shown)")
                .arg(name).arg(hidden).arg(area->viewport()->width()));
    }
}

// A scroll bar has its own place, never over the content (slim bars of the
// Mojave looks lay over the lines' ends, 2026-12-27). macOS's own bars float.
void inspectBars(QWidget *page, const QString &name, Totals &totals)
{
#ifndef Q_OS_MACOS
    auto areas = page->findChildren<QAbstractScrollArea *>();
    if (auto *own = qobject_cast<QAbstractScrollArea *>(page))
        areas.prepend(own);
    for (auto *area : areas) {
        for (auto *bar : {area->verticalScrollBar(), area->horizontalScrollBar()}) {
            const auto *place = bar->parentWidget();
            if (!bar->isVisible() || !place || place->parentWidget() != area)
                continue;
            ++totals.bars;
            const QRect over = place->geometry() & area->viewport()->geometry();
            if (over.isEmpty())
                continue;
            ++totals.cut;
            say(QStringLiteral("layout OVER %1: the scroll bar of %2 \"%3\" lies over %4x%5 px of its content")
                    .arg(name, QString::fromLatin1(area->metaObject()->className()), area->objectName())
                    .arg(over.width()).arg(over.height()));
        }
    }
#else
    Q_UNUSED(page) Q_UNUSED(name) Q_UNUSED(totals)
#endif
}

void inspect(QWidget *page, const QString &name, Totals &totals)
{
    ++totals.pages;
    if (!page->isVisible()) {
        ++totals.notShown;
        say(QStringLiteral("layout NOT SHOWN %1").arg(name));
        return;
    }
    int fields = 0;
    for (auto *widget : page->findChildren<QWidget *>())
        if (inspectField(widget, page, name, totals))
            ++fields;
    inspectSideways(page, name, totals);
    inspectBars(page, name, totals);
    say(QStringLiteral("layout page %1: %2 fields").arg(name).arg(fields));
}

void picture(QWidget *window, const QString &name, Totals &totals)
{
    static const QRegularExpression other(QStringLiteral("[^A-Za-z0-9]+"));
    const QDir folder(qEnvironmentVariable("OPSREMOTE_TEST_LAYOUT_CHECK"));
    // Two tabs of one window can have the same name (HTTP Request: Headers).
    const auto base = QString(name).replace(other, QStringLiteral("-"));
    auto file = base + QStringLiteral(".png");
    for (int number = 2; folder.exists(file); ++number)
        file = QStringLiteral("%1-%2.png").arg(base).arg(number);
    if (VisualRules::wanted() && !window->isActiveWindow() && window->windowType() != Qt::Popup) {
        if (!VisualRules::bringToFront(window)) // looks draw one in the background paler
            std::printf("layout note: not in front: %s\n", qPrintable(name));
        settle();
    }
    const auto shot = window->grab().toImage().convertToFormat(QImage::Format_RGB32);
    if (shot.save(folder.filePath(file)))
        ++totals.pictures;
    if (VisualRules::wanted())
    {
        VisualRules::inspect(window, name, shot, file);
        VisualRules::inspectStates(window, name, [&](const QImage &image, const QString &kept) { image.save(folder.filePath(kept)); });
    }
    // What a page shows only further down.
    static bool scrolling = false;
    if (!VisualRules::wanted() || scrolling)
        return;
    scrolling = true;
    for (auto *area : window->findChildren<QScrollArea *>()) {
        auto *bar = area->verticalScrollBar();
        const int before = bar->value();
        for (int down = 1; area->isVisible() && bar->value() < bar->maximum() && down <= 20; ++down) {
            bar->setValue(bar->value() + bar->pageStep());
            settle();
            picture(window, QStringLiteral("%1 / down %2").arg(name).arg(down), totals);
        }
        bar->setValue(before);
    }
    scrolling = false;
}

// The system cuts a title that has no room beside its buttons, at both ends on
// some desktops ("og On to backup.examp", no. 171). Its frame is not in our
// pictures: the room is counted.
void inspectTitle(const QWidget *window, const QString &name, Totals &totals)
{
    constexpr int IconAndButtons = 150;
    const int title = window->fontMetrics().horizontalAdvance(window->windowTitle());
    const int room = window->width() - IconAndButtons;
    // Half the screen is enough for any window.
    if (window->windowType() == Qt::Sheet || title <= room || window->width() >= window->screen()->availableGeometry().width() / 2)
        return;
    ++totals.cut;
    say(QStringLiteral("layout CUT %1: the window's title \"%2\" needs %3 px and has %4").arg(name, window->windowTitle()).arg(title).arg(room));
}

// The fields above and below the tabs (a session's name, host, port).
void inspectAround(QWidget *window, QTabWidget *tabs, const QString &name, Totals &totals)
{
    for (auto *widget : window->findChildren<QWidget *>())
        if (!tabs->isAncestorOf(widget) && widget != tabs)
            inspectField(widget, window, name, totals);
}

// Every shown tab of the window's outermost tab rows.
void inspectTabs(QWidget *window, const QString &name, Totals &totals)
{
    // Network Tools: every tool.
    if (auto *tools = window->findChild<QListWidget *>(QStringLiteral("toolList")); tools && tools->window() == window->window()) {
        for (int row = 0; row < tools->count(); ++row) {
            if (tools->item(row)->isHidden() || !tools->item(row)->flags().testFlag(Qt::ItemIsSelectable))
                continue;
            tools->setCurrentRow(row);
            settle();
            // As after a run: a graph writes its scale only then.
            for (auto *graph : window->findChildren<ToolGraph *>())
                if (VisualRules::wanted() && graph->isVisible())
                    for (const double value : {12.0, 18.0, 9.0, 31.0, 14.0})
                        graph->add(value);
            const auto title = name + QStringLiteral(" / ") + tools->item(row)->text().trimmed();
            inspect(window, title, totals);
            picture(window, title, totals);
        }
        return;
    }
    bool any = false;
    for (auto *tabs : window->findChildren<QTabWidget *>()) {
        if (!tabs->isVisible())
            continue;
        any = true;
        // Tabs that do not all fit scroll, for now (no. 153, user 2026-12-28).
        if (const auto *bar = tabs->tabBar(); !qobject_cast<QMainWindow *>(window)) {
            int needed = 0;
            for (int tab = 0; tab < tabs->count(); ++tab)
                needed += tabs->isTabVisible(tab) ? bar->tabRect(tab).width() : 0;
            if (needed > tabs->width())
                say(QStringLiteral("layout note %1: the tabs scroll, they need %2 px and have %3").arg(name).arg(needed).arg(tabs->width()));
        }
        for (int tab = 0; tab < tabs->count(); ++tab) {
            if (!tabs->isTabVisible(tab))
                continue;
            tabs->setCurrentIndex(tab);
            settle();
            const auto title = name + QStringLiteral(" / ") + tabs->tabText(tab).replace(QStringLiteral("&&"), QStringLiteral("&"));
            inspect(tabs->widget(tab), title, totals);
            if (window != tabs->widget(tab) && tab == 0)
                inspectAround(window, tabs, name, totals);
            picture(window, title, totals);
        }
    }
    if (!any) {
        inspect(window, name, totals);
        picture(window, name, totals);
    }
}

void checkPreferences(MainWindow &window, Totals &totals)
{
    window.showPreferences(QStringLiteral("appearance"));
    settle(300);
    for (auto *preferences : QApplication::topLevelWidgets()) {
        if (!preferences->isVisible() || preferences->windowTitle() != QStringLiteral("Preferences"))
            continue;
        auto *pages = preferences->findChild<QStackedWidget *>();
        auto *navigation = preferences->findChild<SettingsNavigation *>();
        if (!pages || !navigation) {
            say(QStringLiteral("layout NOT SHOWN Preferences (no page list found)"));
            ++totals.notShown;
            return;
        }
        for (int page = 0; page < navigation->pageCount(); ++page) {
            navigation->showPage(page);
            settle();
            const auto title = QStringLiteral("Preferences / ") + navigation->pageName(page);
            inspect(pages->currentWidget(), title, totals);
            picture(pages->currentWidget(), title, totals);
            for (const auto &name : navigation->cutNames()) {
                say(QStringLiteral("layout CUT %1: \"%2\" in the list at the left").arg(title, name));
                ++totals.cut;
            }
            // The list itself, once with the pages of each category open.
            static QSet<QString> open;
            const auto category = navigation->pageName(page).section(QStringLiteral(" / "), 0, 0);
            if (VisualRules::wanted() ? !open.contains(category) : title.endsWith(QStringLiteral("/ SSH")))
                picture(preferences, QStringLiteral("Preferences, ") + category, totals);
            open.insert(category);
        }
        for (int row = 0; row < navigation->count(); ++row) {
            if (!navigation->item(row)->icon().isNull())
                continue;
            say(QStringLiteral("layout NOT SHOWN Preferences: no icon for %1").arg(navigation->item(row)->text()));
            ++totals.notShown;
        }
        preferences->close();
        return;
    }
    say(QStringLiteral("layout NOT SHOWN Preferences"));
    ++totals.notShown;
}

// In the open New Session window.
void checkSessionWindow(QDialog *dialog, Totals &totals, int &types)
{
    for (auto *protocol : dialog->findChildren<QComboBox *>()) {
        if (protocol->findText(QStringLiteral("XDMCP")) < 0 || protocol->findText(QStringLiteral("SSH")) < 0)
            continue;
        types = protocol->count();
        for (int index = 0; index < types; ++index) {
            protocol->setCurrentIndex(index);
            settle(120);
            inspectTabs(dialog, QStringLiteral("Session / ") + protocol->currentText(), totals);
        }
        // With an error in it: saved without what is needed.
        protocol->setCurrentIndex(protocol->findText(QStringLiteral("SSH")));
        for (auto *field : dialog->findChildren<QLineEdit *>())
            if (field->isVisible())
                field->clear();
        for (auto *box : dialog->findChildren<QDialogButtonBox *>())
            for (auto *button : box->buttons())
                if (box->buttonRole(button) == QDialogButtonBox::AcceptRole)
                    button->click();
        settle(120);
        picture(dialog, QStringLiteral("Session / SSH / error"), totals);
        return;
    }
}

QString withoutMnemonic(QString text)
{
    text.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
    text.remove(QLatin1Char('&'));
    return text.replace(QLatin1Char('\x01'), QLatin1Char('&'));
}

QList<QWidget *> shownWindows()
{
    QList<QWidget *> shown;
    for (auto *top : QApplication::topLevelWidgets())
        if (top->isVisible() && (top->windowType() == Qt::Window || top->windowType() == Qt::Dialog
                                 || top->windowType() == Qt::Sheet || top->windowType() == Qt::Tool))
            shown.append(top);
    return shown;
}

// Enter in each field and list of a window presses no button but an answer
// (no. 200: a port typed in Local Servers started the TFTP server). A button
// that is pressed after all does not do its work.
void pressEnter(QWidget *window, const QString &name, Totals &totals)
{
    if (!qobject_cast<QDialog *>(window))
        return;
    for (const auto *box : window->findChildren<QDialogButtonBox *>())
        for (const auto *answer : box->findChildren<QPushButton *>())
            if (answer->isDefault())
                return;
    QStringList pressed;
    QObject here; // ends the connections
    const auto buttons = window->findChildren<QAbstractButton *>();
    for (auto *button : buttons)
        QObject::connect(button, &QAbstractButton::pressed, &here, [button, &pressed] {
            pressed.append(button->text());
            button->blockSignals(true);
        });
    QList<QWidget *> places;
    for (auto *edit : window->findChildren<QLineEdit *>())
        if (!edit->isReadOnly())
            places.append(qobject_cast<QAbstractSpinBox *>(edit->parentWidget()) ? edit->parentWidget() : edit);
    for (auto *list : window->findChildren<QAbstractItemView *>())
        if (!qobject_cast<QHeaderView *>(list))
            places.append(list);
    int fields = 0;
    for (auto *field : std::as_const(places)) {
        if (!field->isVisible() || !field->isEnabled())
            continue;
        field->setFocus();
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
        QCoreApplication::sendEvent(field, &enter);
        settle(150); // a button pressed by a key is let go later
        for (auto *button : buttons)
            button->blockSignals(false);
        ++fields;
    }
    if (!pressed.isEmpty()) {
        say(QStringLiteral("layout ENTER %1: Enter in a field presses \"%2\"").arg(name, pressed.constFirst()));
        ++totals.cut;
    }
    say(QStringLiteral("layout enter %1: %2 fields").arg(name).arg(fields));
}

// Runs open() and checks the window it opens, then the windows behind that
// one's "New…" and "Add…" buttons, and closes them again.
void checkWindow(const QString &name, const std::function<void()> &open, Totals &totals, int depth = 0)
{
    const auto before = shownWindows();
    bool done = false;
    // A modal window holds open() until it is closed: look from a timer.
    QTimer::singleShot(400, qApp, [&] {
        QWidget *opened = nullptr;
        for (auto *top : shownWindows())
            if (!before.contains(top))
                opened = top;
        if (!opened) {
            say(QStringLiteral("layout NOT SHOWN %1").arg(name));
            ++totals.notShown;
            done = true;
            return;
        }
        const QPointer<QWidget> guard(opened);
        inspectTitle(opened, name, totals);
        inspectTabs(opened, name, totals);
        static const QRegularExpression opens(QStringLiteral("^(New|Add|Generate|Create)\\b.*…$"));
        QList<QPointer<QAbstractButton>> buttons;
        if (depth == 0)
            for (auto *button : opened->findChildren<QAbstractButton *>())
                if (button->isVisible() && button->isEnabled() && opens.match(withoutMnemonic(button->text())).hasMatch())
                    buttons.append(button);
        for (const auto &button : buttons)
            if (button)
                checkWindow(name + QStringLiteral(" / ") + withoutMnemonic(button->text()),
                            [button] { button->click(); }, totals, depth + 1);
        if (guard)
            pressEnter(guard, name, totals);
        // SSH Tunnels fills itself anew for every kind, and shows More Options
        // as a panel: the window again with each of them.
        QPointer<QComboBox> kinds;
        QPointer<QPushButton> options;
        if (depth == 0 && guard) {
            // Without a tunnel its fields are hidden: make one.
            for (auto *button : guard->findChildren<QPushButton *>())
                if (button->isVisible() && button->text() == QStringLiteral("+ New Tunnel")) {
                    button->click();
                    settle(300);
                    break;
                }
            for (auto *box : guard->findChildren<QComboBox *>())
                if (box->isVisible() && box->accessibleName() == QStringLiteral("Kind"))
                    kinds = box;
            for (auto *button : guard->findChildren<QPushButton *>())
                if (button->isVisible() && button->isCheckable() && button->text() == QStringLiteral("More Options"))
                    options = button;
        }
        for (int row = 0; kinds && row < kinds->count(); ++row) {
            const auto entry = kinds->itemText(row);
            kinds->setCurrentIndex(row);
            emit kinds->activated(row);
            settle(150);
            // Lines that show only sometimes have to fit as well.
            if (guard)
                for (auto *label : guard->findChildren<QLabel *>())
                    if (label->property("sometimes").toBool())
                        label->show();
            settle(50);
            if (guard)
                inspectTabs(guard, name + QStringLiteral(" / ") + entry, totals);
        }
        if (options) {
            options->setChecked(true);
            settle(150);
            if (guard)
                inspectTabs(guard, name + QStringLiteral(" / More Options"), totals);
            if (options)
                options->setChecked(false);
        }
        if (auto *dialog = qobject_cast<QDialog *>(guard.data()))
            dialog->reject();
        else if (guard)
            guard->close();
        done = true;
    });
    open();
    while (!done)
        settle(50);
    settle();
}

// Inactive texts and the hints of empty fields must differ from normal text
// (they did not in Light, Dark and Custom, 2026-12-24).
void checkColours()
{
    const auto palette = QApplication::palette();
    for (const auto &[role, name] : {std::pair{QPalette::Text, "field text"}, {QPalette::WindowText, "label"},
                                     {QPalette::ButtonText, "button text"}})
        if (palette.color(QPalette::Disabled, role) == palette.color(QPalette::Active, role))
            say(QStringLiteral("layout COLOUR inactive %1 looks active").arg(QLatin1String(name)));
    if (const auto fields = QApplication::palette("QLineEdit");
        fields.color(QPalette::Active, QPalette::PlaceholderText) == fields.color(QPalette::Active, QPalette::Text))
        say(QStringLiteral("layout COLOUR hints look like typed text"));
    // Behind another window an indicator keeps its colour (macOS: orange
    // instead of blue, no. 251).
    auto front = palette, behind = palette;
    front.setCurrentColorGroup(QPalette::Active);
    behind.setCurrentColorGroup(QPalette::Inactive);
    const QColor ground = palette.color(QPalette::Active, QPalette::Window);
    for (const auto &[one, other, name] : {std::tuple{markColour(front, ground), markColour(behind, ground), "indicators"},
                                           {accentColour(front), accentColour(behind), "the main button"}})
        if (one != other)
            say(QStringLiteral("layout COLOUR %1: %2 in front, %3 behind another window").arg(QLatin1String(name), one.name(), other.name()));
    // macOS, dark: panels in mid grey under white text (2026-12-24).
    // As seen: Windows' colour is white, 6 % opaque.
    const auto base = palette.color(QPalette::Base), over = palette.color(QPalette::AlternateBase);
    const auto seen = [&over](int below, int above) { return qRound(below + (above - below) * over.alphaF()); };
    const QColor panel(seen(base.red(), over.red()), seen(base.green(), over.green()), seen(base.blue(), over.blue()));
    if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_LAYOUT_ROOM"))
        say(QStringLiteral("layout panel: base %1, alternate %2, seen %3")
                .arg(base.name(QColor::HexArgb), over.name(QColor::HexArgb), panel.name()));
    if (qAbs(panel.lightness() - base.lightness()) > 60)
        say(QStringLiteral("layout COLOUR panels and alternate rows stand out too much"));
}

// A tooltip as it is seen: its text must be easy to read on its background
// (black on dark grey in the dark Kvantum looks, 2026-12-27).
void checkTooltip(QWidget *window)
{
    // Hovered as by a user: the colours are made sure just before it shows.
    QWidget hovered(window);
    hovered.setToolTip(QStringLiteral("Copy or save this line"));
    hovered.setGeometry(50, 50, 40, 40);
    hovered.show();
    // Another window opening beside it hides a tooltip (Windows, three checks at
    // once, 2026-12-28): asked again, and said so. One that never shows fails.
    for (int attempt = 1; attempt <= 5; ++attempt) {
        QHelpEvent hover(QEvent::ToolTip, QPoint(5, 5), hovered.mapToGlobal(QPoint(5, 5)));
        QApplication::sendEvent(&hovered, &hover);
        settle(400);
        for (auto *top : QApplication::topLevelWidgets()) {
            if (!top->inherits("QTipLabel") || !top->isVisible())
                continue;
            const auto shot = top->grab();
            shot.save(QDir(qEnvironmentVariable("OPSREMOTE_TEST_LAYOUT_CHECK")).filePath(QStringLiteral("Tooltip.png")));
            const auto image = shot.toImage().convertToFormat(QImage::Format_RGB32);
            const auto behind = mainColour(image);
            const auto text = clearestColour(image.copy(image.rect().adjusted(4, 4, -4, -4)), behind);
            const double contrast = contrastOf(text, behind);
            say(QStringLiteral("layout tooltip: %1 on %2, contrast %3").arg(text.name(), behind.name()).arg(contrast, 0, 'f', 1));
            if (contrast < 4.5)
                say(QStringLiteral("layout COLOUR a tooltip's text is hard to read (contrast %1)").arg(contrast, 0, 'f', 1));
            QToolTip::hideText();
            return;
        }
        say(QStringLiteral("layout tooltip: not there, attempt %1, OpsRemote in front: %2")
                .arg(attempt)
                .arg(QApplication::applicationState() == Qt::ApplicationActive ? QStringLiteral("yes") : QStringLiteral("no")));
    }
    say(QStringLiteral("layout NOT SHOWN a tooltip"));
}

// What is written only while something goes on: the status bar's parts
// active, a message, a transfer, a prompt; then every open menu.
void checkAtWork(MainWindow &window, const QString &name, Totals &totals)
{
    if (!VisualRules::wanted())
        return;
    for (auto *part : window.findChildren<StatusIndicator *>())
        if (!part->stateText().isEmpty())
            part->setState(part->stateText(), true);
    const auto strips = window.findChildren<TabMessageStrip *>();
    for (auto *strip : strips) {
        strip->showEntry({QDateTime::currentDateTime(), QStringLiteral("The connection was lost")}, QStringLiteral("left"));
        strip->showTransfer(QStringLiteral("backup.tar.gz"), true, 42, 3, QString());
    }
    settle();
    picture(&window, name + QStringLiteral(" / at work"), totals);
    for (auto *strip : strips) {
        strip->clearTransfer();
        strip->clear();
    }
    // Commands and Scripts with a line chosen: only then are their buttons
    // available (no. 219). The first line that is not a group.
    for (auto *panel : window.findChildren<QWidget *>()) {
        if (!panel->inherits("CommandsPanel") && !panel->inherits("ScriptsPanel"))
            continue;
        for (auto *tabs : window.findChildren<QTabWidget *>())
            if (tabs->indexOf(panel) >= 0)
                tabs->setCurrentWidget(panel);
        auto *tree = panel->findChild<QTreeWidget *>();
        for (QTreeWidgetItemIterator line(tree); *line; ++line)
            if (!(*line)->childCount()) {
                tree->setCurrentItem(*line);
                break;
            }
        settle();
        picture(&window, name + QStringLiteral(" / ") + QLatin1String(panel->metaObject()->className()), totals);
    }
    for (auto *menu : window.menuBar()->findChildren<QMenu *>()) {
        menu->popup(window.mapToGlobal(QPoint(20, 40)));
        settle();
        if (menu->isVisible() && !menu->actions().isEmpty())
            picture(menu, name + QStringLiteral(" / menu ") + withoutMnemonic(menu->title()), totals);
        menu->close();
    }
    VisualRules::bringToFront(&window);
    settle();
}

// The main window with its panes, then every window the menus open ("…").
void checkOtherWindows(MainWindow &window, Totals &totals)
{
    // Some menu entries need an open tab.
    window.openLocalTerminal();
    settle(600);
    inspectTabs(&window, QStringLiteral("Main window"), totals);
    checkAtWork(window, QStringLiteral("Main window"), totals);
    if (auto *tree = window.findChild<QTreeWidget *>(); tree && tree->topLevelItemCount() > 0)
        tree->setCurrentItem(tree->topLevelItem(0));
    // Checked on their own, or only a file chooser.
    static const QRegularExpression other(
        QStringLiteral("^(New Session|Edit|Preferences|Appearance|Import|Export|Play Recording|OpenSSH Config|"
                       "MobaXterm|mRemoteNG|Remmina)\\b"));
    QStringList names;
    for (auto *menu : window.menuBar()->findChildren<QMenu *>()) {
        emit menu->aboutToShow();
        for (const QPointer<QAction> action : menu->actions()) {
            const auto name = action ? withoutMnemonic(action->text()) : QString();
            if ((!name.endsWith(QStringLiteral("…")) && !name.startsWith(QStringLiteral("About")))
                || other.match(name).hasMatch() || names.contains(name))
                continue;
            names.append(name);
            if (action->isEnabled())
                checkWindow(QStringLiteral("Window / ") + name, [action] { action->trigger(); }, totals);
            else
                say(QStringLiteral("layout SKIPPED %1 (not available here)").arg(name));
        }
    }
}

// OPSREMOTE_TEST_LAYOUT_CONNECTED=milliseconds: the windows of a connection
// opened by OPSREMOTE_TEST_OPEN: every question it asks on the way, then the
// main window with its panes and Connection Info after that time.
void checkConnected(MainWindow &window, int milliseconds)
{
    const auto name = QStringLiteral("Connected / ")
                      + qEnvironmentVariable("OPSREMOTE_TEST_OPEN").section(QStringLiteral("://"), 0, 0);
    auto totals = std::make_shared<Totals>();
    auto seen = std::make_shared<QList<QPointer<QWidget>>>();
    // Quicker than the hook that answers the questions (300 ms).
    auto *questions = new QTimer(&window);
    questions->setInterval(50);
    QObject::connect(questions, &QTimer::timeout, &window, [&window, name, totals, seen] {
        for (auto *top : shownWindows()) {
            if (top == &window || seen->contains(top))
                continue;
            seen->append(top);
            const auto title = QStringLiteral("%1 / question %2").arg(name).arg(seen->size());
            inspectTitle(top, title, *totals);
            inspect(top, title, *totals);
            picture(top, title, *totals);
        }
    });
    questions->start();
    QTimer::singleShot(milliseconds, &window, [&window, name, totals, seen, questions] {
        questions->stop();
        const bool connected = window.connectionInfoOf(nullptr).isKnown();
        inspectTabs(&window, name, *totals);
        if (connected)
            checkWindow(name + QStringLiteral(" / Connection Info"), [&window] { window.showConnectionInfo(nullptr); }, *totals, 1);
        say(QStringLiteral("layout %1: %2 pages, %3 questions, %4 fields, %5 pictures: %6 empty, %7 cut, %8 not shown")
                .arg(connected ? QStringLiteral("connected") : QStringLiteral("NOT SHOWN connection"))
                .arg(totals->pages).arg(seen->size()).arg(totals->fields).arg(totals->pictures)
                .arg(totals->empty).arg(totals->cut).arg(totals->notShown));
        QCoreApplication::exit(0);
    });
}

// OPSREMOTE_TEST_LAYOUT_CHANGE="style|colours|icons": started in another look,
// the program changes to this one as a person does it, with the windows that
// can stay open standing there; those are looked at as they are now, before
// everything else is opened. What a window kept of the look before shows only
// then (white icons on white, no. 223).
// Where every part of the windows is, with its name: it may be gone later.
QHash<QWidget *, QPair<QRect, QString>> places()
{
    QHash<QWidget *, QPair<QRect, QString>> all;
    for (auto *top : shownWindows())
        for (auto *part : top->findChildren<QWidget *>())
            if (part->isVisible())
                all.insert(part, {part->geometry(), QStringLiteral("%1 %2 in %3").arg(QString::fromLatin1(part->metaObject()->className()), part->objectName(), top->windowTitle())});
    return all;
}

void changeLook(MainWindow &window, Totals &totals)
{
    const auto wanted = qEnvironmentVariable("OPSREMOTE_TEST_LAYOUT_CHANGE").split(QLatin1Char('|'));
    if (wanted.size() != 3)
        return;
    window.openLocalTerminal();
    window.showPreferences(QStringLiteral("appearance"));
    window.showNetworkTools();
    window.showTunnels();
    window.showScripts();
    settle(600);
    auto look = window.currentLook();
    look.style = wanted.at(0);
    look.colorTheme = wanted.at(1);
    look.iconTheme = wanted.at(2);
    QElapsedTimer clock;
    clock.start();
    // Painted at once when the change is complete, as on macOS or a slow
    // computer: what is measured then must not stay (no. 233), and nothing
    // looks different afterwards (no. 240).
    qint64 took = 0;
    QHash<QWidget *, QPair<QRect, QString>> changed;
    const auto later = OneStepTest::change(&window, look, 600, qEnvironmentVariable("OPSREMOTE_TEST_LAYOUT_CHECK"), [&] {
        took = clock.elapsed();
        changed = places();
    });
    for (const auto &line : later)
        say(QStringLiteral("layout SECOND STEP ") + line);
    // The change was complete when it returned (LookChange, no. 234): nothing
    // moves afterwards.
    int moved = 0;
    const auto now = places();
    for (auto it = changed.cbegin(); it != changed.cend(); ++it) {
        const bool gone = !now.contains(it.key());
        if (!gone && now.value(it.key()).first == it.value().first)
            continue;
        const auto rect = [](const QRect &r) { return QStringLiteral("%1,%2 %3x%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()); };
        if (++moved <= 20)
            say(QStringLiteral("layout MOVED LATE %1: %2, then %3").arg(it.value().second, rect(it.value().first), gone ? QStringLiteral("gone") : rect(now.value(it.key()).first)));
    }
    // Kept icons are those of the new look (no. 238).
    for (auto *top : shownWindows())
        for (const auto *label : top->findChildren<QLabel *>())
            if (const QString icon = label->property("themedIcon").toString(); !icon.isEmpty()
                && label->pixmap().toImage() != themedIcon(icon, QStyle::SP_ComputerIcon).pixmap(18, 18).toImage())
                say(QStringLiteral("layout OLD ICON %1 in %2").arg(icon, top->windowTitle()));
    say(QStringLiteral("layout settled: %1 parts, %2 moved after the change, which took %3 ms, %4 windows in a second step").arg(changed.size()).arg(moved).arg(took).arg(later.size()));
    int stayed = 0;
    for (auto *top : shownWindows()) {
        ++stayed;
        if (top == &window)
            continue;
        const auto name = QStringLiteral("Stayed open / ") + top->windowTitle();
        if (top->windowTitle() == QStringLiteral("Preferences")) {
            picture(top, name, totals); // its pages come below
            continue;
        }
        inspectTabs(top, name, totals);
        top->close();
    }
    inspectTabs(&window, QStringLiteral("Stayed open / Main window"), totals);
    say(QStringLiteral("layout changed: to %1, %2 windows stayed open").arg(wanted.join(QLatin1Char('|'))).arg(stayed));
}

} // namespace

QStyle *withTestFormRule(QStyle *style)
{
    return qEnvironmentVariable("OPSREMOTE_TEST_FORM_RULE") == QStringLiteral("mac") ? new MacFormRule(style) : style;
}

void startLayoutCheck(MainWindow &window)
{
    const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_LAYOUT_CHECK");
    if (folder.isEmpty())
        return;
    if (const int after = qEnvironmentVariableIntValue("OPSREMOTE_TEST_LAYOUT_CONNECTED"); after > 0) {
        QDir().mkpath(folder);
        checkConnected(window, after);
        return;
    }
    QTimer::singleShot(500, &window, [&window, folder] {
        QDir().mkpath(folder);
        Totals others;
        changeLook(window, others);
        checkColours();
        checkTooltip(&window);
        if (VisualRules::wanted())
            VisualRules::inspectLook();
        Totals preferences;
        checkPreferences(window, preferences);
        Totals sessions;
        int types = 0;
        QTimer::singleShot(400, &window, [&sessions, &types] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                checkSessionWindow(dialog, sessions, types);
                dialog->reject();
            }
        });
        QMetaObject::invokeMethod(&window, "createSession");
        checkOtherWindows(window, others);
        say(QStringLiteral("layout windows: %1 pages of the main window and the windows of the menus, %2 fields, "
                           "%3 pictures: %4 empty, %5 cut, %6 not shown")
                .arg(others.pages).arg(others.fields).arg(others.pictures)
                .arg(others.empty).arg(others.cut).arg(others.notShown));
        const QScrollBar any;
        say(QStringLiteral("layout bars: %1 looked at, %2").arg(preferences.bars + sessions.bars + others.bars)
                .arg(any.style()->styleHint(QStyle::SH_ScrollBar_Transient, nullptr, &any) ? QStringLiteral("slim") : QStringLiteral("ordinary")));
        say(QStringLiteral("layout done: %1 of %2 Preferences pages, %3 session types with %4 tabs, %5 fields, "
                           "%6 pictures: %7 empty, %8 cut, %9 not shown")
                .arg(preferences.pages - preferences.notShown).arg(preferences.pages).arg(types)
                .arg(sessions.pages).arg(preferences.fields + sessions.fields)
                .arg(preferences.pictures + sessions.pictures).arg(preferences.empty + sessions.empty)
                .arg(preferences.cut + sessions.cut).arg(preferences.notShown + sessions.notShown));
        // Not window.close(): with the terminal open it asks before exiting.
        QCoreApplication::exit(0);
    });
}
