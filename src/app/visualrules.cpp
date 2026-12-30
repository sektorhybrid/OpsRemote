// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "visualrules.h"

#include "accentbutton.h"
#include "paintedtexts.h"
#include "picturecolours.h"
#include "tablebox.h"

#include <QAbstractButton>
#include <QAbstractItemDelegate>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProxyStyle>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOption>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>
#include <cstdio>
#include <typeinfo>

namespace {

// Agreed with the user, 2026-12-28.
constexpr double Texts = 4.5, Hints = 3, OnAccent = 3;
// The edges of small letters are paler than their colour.
constexpr double Edges = 0.9;
// Its colour is known, but a button's ground goes from light to dark.
constexpr double Shades = 0.95;
// A picture without words.
constexpr double Icons = 2;

// A place already looked at, and what was asked of its text.
struct Asked
{
    QRect where;
    double least;
};

struct Place
{
    const QWidget *window;
    QString name;
    const QImage &picture;
    QString file;
    mutable QList<Asked> asked;
};

QString plain(QString text)
{
    return text.simplified().left(70);
}

void fault(const Place &place, const char *rule, const QWidget *widget, const QString &text, const QString &detail, const QRect &where)
{
    std::printf("visual\t%s\t%s\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%s\n", rule, qPrintable(place.name),
                widget->metaObject()->className(), qPrintable(plain(text)), qPrintable(detail),
                where.x(), where.y(), where.width(), where.height(), qPrintable(place.file));
}

// The part of the widget that can be seen, in the window; null when none can.
QRect seen(const Place &place, const QWidget *widget, const QRect &part)
{
    const QRect shown = widget->visibleRegion().boundingRect() & part;
    return shown.isEmpty() ? QRect() : QRect(widget->mapTo(place.window, shown.topLeft()), shown.size()) & place.window->rect();
}

QImage cut(const Place &place, const QRect &where)
{
    const double scale = place.picture.devicePixelRatio();
    return place.picture.copy(QRectF(where.x() * scale, where.y() * scale, where.width() * scale, where.height() * scale).toRect());
}

// colour: what the text is written in, when that is known; else it is looked for.
void readable(const Place &place, const QWidget *widget, const QRect &part, const QString &text, double least, const char *rule = "READABLE", const QColor &colour = {})
{
    const QRect where = seen(place, widget, part);
    // Half a line at the edge of a list tells nothing.
    // One thin letter has only pale edges.
    if (text.trimmed().size() < 2 || where.width() < 8 || where.height() < qMin(part.height(), widget->fontMetrics().height() - 4))
        return;
    // Another part lies over it (the More Options panel).
    const auto *top = place.window->childAt(where.center());
    if (top && top != widget && !widget->isAncestorOf(top) && !top->isAncestorOf(widget))
        return;
    if (qstrcmp(rule, "READABLE") == 0) // a picture beside a text asks less
        place.asked.append({where, least});
    const QImage image = cut(place, where);
    const QColor ground = mainColour(image, colour.isValid() ? mixed(mainColour(image), colour, colour.alphaF()) : QColor());
    const QColor clearest = colour.isValid() ? mixed(ground, colour, colour.alphaF()) : clearestColour(image, ground);
    const double value = contrastOf(ground, clearest);
    if (value < least * (colour.isValid() ? Shades : Edges))
        fault(place, rule, widget, text, QStringLiteral("contrast %1, at least %2: %3 on %4")
              .arg(value, 0, 'f', 1).arg(least).arg(clearest.name(), ground.name()), where);
}

void readableCells(const Place &place, const QAbstractItemView *view)
{
    const auto *model = view->model();
    if (!model)
        return;
    int lines = 0;
    // From the top as shown, also inside opened folders.
    for (int y = 2; y < view->viewport()->height() && lines < 40; ++lines) {
        const QModelIndex first = view->indexAt(QPoint(4, y));
        if (!first.isValid())
            break;
        for (int column = 0; column < model->columnCount(first.parent()); ++column) {
            const QModelIndex cell = first.siblingAtColumn(column);
            const QString text = cell.data().toString();
            const QRect rect = view->visualRect(cell);
            if (!text.isEmpty() && cell.flags().testFlag(Qt::ItemIsEnabled) && rect.width() > 12)
                readable(place, view->viewport(), rect.adjusted(2, 1, -2, -1), text, view->selectionModel() && view->selectionModel()->isSelected(cell) ? OnAccent : Texts);
        }
        y = qMax(y + 4, view->visualRect(first).bottom() + 3);
    }
}

void readableTexts(const Place &place, const QWidget *widget)
{
    const QRect all = widget->rect();
    if (!widget->isEnabled())
        return; // paler on purpose
    if (auto *header = qobject_cast<const QHeaderView *>(widget)) {
        for (int section = 0; header->orientation() == Qt::Horizontal && header->model() && section < header->count(); ++section)
            if (!header->isSectionHidden(section))
                readable(place, header->viewport(), QRect(header->sectionViewportPosition(section) + 3, 2, header->sectionSize(section) - 6, header->height() - 4),
                         header->model()->headerData(section, Qt::Horizontal).toString(), Texts);
    } else if (auto *view = qobject_cast<const QAbstractItemView *>(widget)) {
        readableCells(place, view);
    } else if (auto *tabs = qobject_cast<const QTabBar *>(widget)) {
        // Not a tab half under the arrows at the end.
        int end = tabs->width();
        for (const auto *arrow : tabs->findChildren<QToolButton *>(Qt::FindDirectChildrenOnly))
            if (arrow->isVisible())
                end = qMin(end, arrow->x());
        // Nor one half gone at the start, under the torn edge there.
        const int start = tabs->count() && tabs->tabRect(0).left() < 0 ? 20 : 0;
        for (int tab = 0; tab < tabs->count(); ++tab)
            if (tabs->isTabVisible(tab) && tabs->isTabEnabled(tab) && tabs->tabRect(tab).left() >= start && tabs->tabRect(tab).right() <= end)
                readable(place, tabs, tabs->tabRect(tab).adjusted(6, 5, -6, -5), tabs->tabText(tab), tab == tabs->currentIndex() ? OnAccent : Texts);
    } else if (auto *button = qobject_cast<const QAbstractButton *>(widget)) {
        QRect inside = all.adjusted(5, 4, -5, -4);
        QStyleOptionButton option;
        option.initFrom(button);
        if (qobject_cast<const QCheckBox *>(widget))
            inside = button->style()->subElementRect(QStyle::SE_CheckBoxContents, &option, button);
        else if (qobject_cast<const QRadioButton *>(widget))
            inside = button->style()->subElementRect(QStyle::SE_RadioButtonContents, &option, button);
        const auto *tool = qobject_cast<const QToolButton *>(widget);
        const bool onlyIcon = button->text().isEmpty() || (tool && !button->icon().isNull() && tool->toolButtonStyle() == Qt::ToolButtonIconOnly);
        // The cross that empties a field is not there while it is empty.
        if (const auto *field = qobject_cast<const QLineEdit *>(widget->parentWidget()); field && field->text().isEmpty())
            return;
        if (tool && tool->arrowType() != Qt::NoArrow)
            readable(place, button, all.adjusted(2, 4, -2, -4), QStringLiteral("(arrow)"), Icons, "ICON");
        else if (!onlyIcon)
        {
            const auto *push = qobject_cast<const QPushButton *>(widget);
            const bool accent = button->isChecked() || (push && push->isDefault()) || dynamic_cast<const AccentButton *>(widget);
            readable(place, button, inside, button->text(), accent && !qobject_cast<const QCheckBox *>(widget) && !qobject_cast<const QRadioButton *>(widget) ? OnAccent : Texts);
        }
        else if (!button->icon().isNull())
            readable(place, button, all.adjusted(2, 2, -2, -2), QStringLiteral("(icon) ") + button->toolTip(), Icons, "ICON");
    } else if (auto *combo = qobject_cast<const QComboBox *>(widget)) {
        QStyleOptionComboBox option;
        option.initFrom(combo);
        readable(place, combo, combo->style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, combo).adjusted(2, 3, -2, -3),
                 combo->currentText(), Texts);
    } else if (auto *edit = qobject_cast<const QLineEdit *>(widget)) {
        if (edit->hasSelectedText())
            return; // two grounds in one field
        const bool hint = edit->text().isEmpty();
        // Not the cursor of the field in use, which stands at the left.
        readable(place, edit, all.adjusted(edit->hasFocus() ? 14 : 4, 4, -4, -4), hint ? edit->placeholderText() : edit->text(), hint ? Hints : Texts);
    } else if (auto *text = qobject_cast<const QPlainTextEdit *>(widget)) {
        const bool hint = text->toPlainText().isEmpty();
        readable(place, text->viewport(), text->viewport()->rect().adjusted(14, 2, -30, 0), hint ? text->placeholderText() : text->toPlainText(), hint ? Hints : Texts);
    } else if (auto *menus = qobject_cast<const QMenuBar *>(widget)) {
        for (auto *action : menus->actions())
            if (action->isEnabled() && action->isVisible())
                readable(place, menus, menus->actionGeometry(action).adjusted(4, 3, -4, -3), action->text(), Texts);
    }
}

// Whether this part is shown as not available, paler on purpose.
bool inactive(const QWidget *widget, const QPoint &where)
{
    if (const auto *view = qobject_cast<const QAbstractItemView *>(widget->parentWidget()); view && view->viewport() == widget) {
        const QModelIndex cell = view->indexAt(where);
        return cell.isValid() && !cell.flags().testFlag(Qt::ItemIsEnabled);
    }
    if (const auto *tabs = qobject_cast<const QTabBar *>(widget))
        return tabs->tabAt(where) >= 0 && !tabs->isTabEnabled(tabs->tabAt(where));
    if (const auto *menu = qobject_cast<const QMenu *>(widget))
        return menu->actionAt(where) && !menu->actionAt(where)->isEnabled();
    if (const auto *menus = qobject_cast<const QMenuBar *>(widget))
        return menus->actionAt(where) && !menus->actionAt(where)->isEnabled();
    return !widget->isEnabled();
}

// Every text as it is painted, whoever paints it: the kinds above are asked
// for their text, others have none to give (the status bar's "Encrypted",
// no. 170), and a list's line can have two, of which only the clearer counted.
void everyPaintedText(const Place &place, QWidget *widget)
{
    // Its colours are the scheme the user chose.
    if (widget->inherits("Konsole::TerminalDisplay") || !widget->isEnabled())
        return;
    const auto texts = paintedTexts(widget);
    if (texts.isEmpty())
        return;
    const auto *view = qobject_cast<const QAbstractItemView *>(widget->parentWidget());
    const auto *delegate = view && view->viewport() == widget ? view->itemDelegate() : nullptr;
    std::printf("visual painter: %s\n", delegate ? typeid(*delegate).name() : typeid(*widget).name());
    const QList<Asked> asked = place.asked;
    const auto *edit = qobject_cast<const QLineEdit *>(widget);
    for (const auto &[text, part, colour] : texts) {
        const QRect where = seen(place, widget, part);
        if (where.isEmpty() || inactive(widget, part.center()))
            continue;
        double least = !edit ? Texts : edit->text().isEmpty() ? Hints : edit->hasSelectedText() ? OnAccent : Texts;
        for (const auto &before : asked)
            if (before.where.contains(where.center()))
                least = qMin(least, before.least);
        readable(place, widget, part, text, least, "READABLE", colour);
    }
}

// The accent as the look itself paints it: a ticked box.
QColor paintedAccent(const QWidget *window)
{
    QStyleOptionButton box;
    box.initFrom(window);
    const int side = qMax(16, window->style()->pixelMetric(QStyle::PM_IndicatorWidth));
    box.rect = QRect(0, 0, side, side);
    box.state = QStyle::State_Enabled | QStyle::State_On | QStyle::State_Active;
    QImage image(side, side, QImage::Format_ARGB32_Premultiplied);
    image.fill(window->palette().color(QPalette::Window));
    QPainter painter(&image);
    window->style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &box, &painter, nullptr);
    painter.end();
    QColor strongest = image.pixelColor(0, 0);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            if (const QColor here = image.pixelColor(x, y); here.hsvSaturation() * here.value() > strongest.hsvSaturation() * strongest.value())
                strongest = here;
    return strongest;
}

bool coloured(const QColor &colour)
{
    return colour.hsvSaturation() >= 70 && colour.value() >= 70;
}

void mainButton(const Place &place, const AccentButton *button)
{
    if (!button->isEnabled())
        return;
    const QRect where = seen(place, button, button->rect().adjusted(5, 4, -5, -4));
    if (where.width() < 12 || where.height() < 8)
        return;
    const QColor fill = mainColour(cut(place, where)), look = paintedAccent(place.window);
    if (!coloured(look))
        return; // the look ticks its boxes in grey
    const int apart = qAbs(fill.hsvHue() - look.hsvHue()), turn = qMin(apart, 360 - apart);
    if (!coloured(fill) || turn > 25)
        fault(place, "ACCENT", button, button->text(), QStringLiteral("%1, the look's own is %2").arg(fill.name(), look.name()), where);
}

// Enter in a field presses the window's default button. Qt takes the first
// button when none was chosen, and Enter in a port field started a server
// (no. 200). Chosen is a main button, one of a row of answers, and one whose
// neighbours were told not to be it (setAutoDefault(false)).
void enterPresses(const Place &place, const QPushButton *button)
{
    if (!button->isDefault() || !qobject_cast<const QDialog *>(place.window) || dynamic_cast<const AccentButton *>(button))
        return;
    for (const QWidget *around = button->parentWidget(); around; around = around->parentWidget())
        if (qobject_cast<const QDialogButtonBox *>(around))
            return;
    const auto others = place.window->findChildren<QPushButton *>();
    if (others.size() > 1 && std::none_of(others.cbegin(), others.cend(), [button](const auto *other) { return other != button && other->autoDefault(); }))
        return;
    fault(place, "ENTER", button, button->text(), QStringLiteral("Enter in a field presses it"), seen(place, button, button->rect()));
}

void rowOfButtons(const Place &place, const QList<const QAbstractButton *> &buttons)
{
    for (int one = 0; one < buttons.size(); ++one) {
        for (int other = one + 1; other < buttons.size(); ++other) {
            const auto *a = buttons.at(one), *b = buttons.at(other);
            const QRect first(a->mapTo(place.window, QPoint()), a->size()), second(b->mapTo(place.window, QPoint()), b->size());
            const int gap = qMax(first.left(), second.left()) - qMin(first.right(), second.right());
            // Beside each other: on one line, nothing else between them.
            if (qAbs(first.center().y() - second.center().y()) > 3 || gap < 0 || gap > 24)
                continue;
            const QString both = plain(a->text()) + QStringLiteral(" | ") + plain(b->text());
            if (qAbs(first.height() - second.height()) > 1)
                fault(place, "HEIGHT", a, both, QStringLiteral("%1 and %2 px high").arg(first.height()).arg(second.height()), first | second);
            if (bool(qobject_cast<const QToolButton *>(a)) != bool(qobject_cast<const QToolButton *>(b)))
                fault(place, "KIND", a, both, QStringLiteral("%1 beside %2").arg(QLatin1String(a->metaObject()->className()), QLatin1String(b->metaObject()->className())), first | second);
        }
    }
}

// The arrow of a menu needs a place beside the text.
void menuArrow(const Place &place, const QAbstractButton *button)
{
    const auto *push = qobject_cast<const QPushButton *>(button);
    const auto *tool = qobject_cast<const QToolButton *>(button);
    if (!(push && push->menu()) && !(tool && tool->menu() && tool->popupMode() != QToolButton::DelayedPopup))
        return;
    const int icon = button->icon().isNull() ? 0 : button->iconSize().width() + 4;
    const int room = button->width() - icon - button->fontMetrics().size(Qt::TextShowMnemonic, button->text()).width();
    if (room < 18)
        fault(place, "ARROW", button, button->text(), QStringLiteral("%1 px beside the text for the menu's arrow").arg(room), seen(place, button, button->rect()));
}

// Parts of one form that lie over each other.
void overlaps(const Place &place, const QList<const QWidget *> &fields)
{
    for (int one = 0; one < fields.size(); ++one) {
        for (int other = one + 1; other < fields.size(); ++other) {
            const auto *a = fields.at(one), *b = fields.at(other);
            if (a->parentWidget() != b->parentWidget())
                continue;
            const QRect both = a->geometry() & b->geometry();
            if (both.width() > 3 && both.height() > 3)
                fault(place, "OVERLAP", a, a->metaObject()->className() + QStringLiteral(" | ") + b->metaObject()->className(),
                      QStringLiteral("%1x%2 px over each other").arg(both.width()).arg(both.height()),
                      QRect(a->parentWidget()->mapTo(place.window, both.topLeft()), both.size()));
        }
    }
}

// A column cut while another has room it does not need.
void columns(const Place &place, const QAbstractItemView *table)
{
    const auto *box = TableBox::of(table);
    const auto *header = box ? table->findChild<QHeaderView *>() : nullptr;
    if (const auto *tree = qobject_cast<const QTreeView *>(table); tree && box)
        header = tree->header();
    else if (box)
        for (const auto *one : table->findChildren<QHeaderView *>())
            if (one->orientation() == Qt::Horizontal)
                header = one;
    if (!header || !table->model() || table->model()->rowCount() == 0)
        return;
    int spare = 0;
    QList<int> missing;
    for (int column = 0; column < header->count(); ++column) {
        const int has = header->sectionSize(column);
        const int needs = qMax(static_cast<const QAbstractItemView *>(table)->sizeHintForColumn(column), header->sectionSizeHint(column));
        missing.append(header->isSectionHidden(column) ? 0 : needs - has);
        spare += header->isSectionHidden(column) ? 0 : qMax(0, has - needs);
    }
    for (int column = 0; column < missing.size(); ++column) {
        const QString title = table->model()->headerData(column, Qt::Horizontal).toString();
        const QRect where = seen(place, header->viewport(), QRect(header->sectionViewportPosition(column), 0, header->sectionSize(column), header->height()));
        // Up to 8 px are only the margins around the text (WhiteSur, dark: 6).
        if (missing.at(column) > 8 && (spare >= missing.at(column) || box->wholeColumns().contains(column)))
            fault(place, "COLUMN", table, title, QStringLiteral("%1 px too narrow, the others have %2 to spare").arg(missing.at(column)).arg(spare), where);
    }
}

// Sizes, texts and distances, for the baseline (private/ci/visual/baseline.py).
void measure(const Place &place, const QWidget *widget)
{
    const QPoint at = widget->mapTo(place.window, QPoint());
    const auto *button = qobject_cast<const QAbstractButton *>(widget);
    const auto *label = qobject_cast<const QLabel *>(widget);
    const auto *push = qobject_cast<const QPushButton *>(widget);
    const bool main = dynamic_cast<const AccentButton *>(widget) || (push && push->isDefault());
    const char *kind = push ? "button" : qobject_cast<const QToolButton *>(widget) ? "tool button" : qobject_cast<const QCheckBox *>(widget) ? "check box"
        : label ? "label" : qobject_cast<const QComboBox *>(widget) ? "drop-down" : qobject_cast<const QAbstractSpinBox *>(widget) ? "number"
        : qobject_cast<const QLineEdit *>(widget) ? "field" : qobject_cast<const QHeaderView *>(widget) ? "heading" : nullptr;
    if (kind)
        std::printf("part\t%s\t%s\t%d\t%d\t%d\t%d\t%.2f\t%d\t%d\t%d\t%p\t%s\n", qPrintable(place.name), kind, at.x(), at.y(), widget->width(), widget->height(),
                    widget->font().pointSizeF() / QApplication::font().pointSizeF(), int(widget->font().bold()), widget->fontMetrics().height(), int(main),
                    static_cast<const void *>(widget->parentWidget()), qPrintable(plain(button ? button->text() : label ? label->text() : widget->objectName())));
    if (const auto *view = qobject_cast<const QAbstractItemView *>(widget); view && !qobject_cast<const QHeaderView *>(widget) && view->model() && view->model()->rowCount())
        std::printf("part\t%s\trow\t%d\t%d\t%d\t%d\t1\t0\t%d\t0\t0\t%s\n", qPrintable(place.name), at.x(), at.y(), view->width(), view->visualRect(view->model()->index(0, 0)).height(),
                    view->fontMetrics().height(), qPrintable(view->objectName()));
    QList<const QLayout *> layouts;
    if (widget->layout()) {
        layouts.append(widget->layout());
        for (const auto *inner : widget->layout()->findChildren<QLayout *>())
            layouts.append(inner);
    }
    for (const auto *layout : std::as_const(layouts)) {
        const QMargins edge = layout->contentsMargins();
        const auto *grid = qobject_cast<const QGridLayout *>(layout);
        const auto *form = qobject_cast<const QFormLayout *>(layout);
        if (layout->count() > 0)
            std::printf("spacing\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", qPrintable(place.name), widget->metaObject()->className(),
                        int(widget->isWindow()), layout->count(), grid ? grid->horizontalSpacing() : form ? form->horizontalSpacing() : layout->spacing(),
                        grid ? grid->verticalSpacing() : form ? form->verticalSpacing() : layout->spacing(), edge.left(), edge.top(), edge.right(), edge.bottom());
    }
}

}

bool VisualRules::wanted()
{
    return qEnvironmentVariableIntValue("OPSREMOTE_TEST_VISUAL") > 0;
}

bool VisualRules::bringToFront(QWidget *window)
{
    window->activateWindow();
    for (int tries = 0; tries < 100 && !window->isActiveWindow(); ++tries) {
        // The system's own answer may still come and take it back.
        QT_WARNING_PUSH
        QT_WARNING_DISABLE_DEPRECATED
        QApplication::setActiveWindow(window);
        QT_WARNING_POP
        QEventLoop loop;
        QTimer::singleShot(20, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return window->isActiveWindow();
}

void VisualRules::inspectLook()
{
    // A Kvantum theme's own colours are used as they are.
    const QPalette own = QApplication::style()->standardPalette(), used = QApplication::palette();
    const std::pair<QPalette::ColorRole, const char *> roles[] = {
        {QPalette::Window, "Window"}, {QPalette::WindowText, "WindowText"}, {QPalette::Base, "Base"}, {QPalette::Text, "Text"},
        {QPalette::Button, "Button"}, {QPalette::ButtonText, "ButtonText"}, {QPalette::Highlight, "Highlight"},
        {QPalette::HighlightedText, "HighlightedText"}, {QPalette::Link, "Link"}};
    // OPSREMOTE_TEST_VISUAL_OWN=1: also lists where the colours in use are not the look's own.
    if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_VISUAL_OWN"))
        for (const auto &[role, name] : roles)
            if (own.color(QPalette::Active, role) != used.color(QPalette::Active, role))
                std::printf("visual\tCOLOURS\tthe look\tQPalette\t%s\t%s, the look's own is %s\t0\t0\t0\t0\t\n", name,
                            qPrintable(used.color(QPalette::Active, role).name()), qPrintable(own.color(QPalette::Active, role).name()));
    const QStyle *drawing = QApplication::style(); // under those that only add rules
    while (const auto *proxy = qobject_cast<const QProxyStyle *>(drawing)) {
        if (!proxy->baseStyle() || proxy->baseStyle() == drawing || drawing->metaObject() != &QProxyStyle::staticMetaObject)
            break;
        drawing = proxy->baseStyle();
    }
    std::printf("visual look: %s, placeholder %s, hint %s, accent %s\n", drawing->metaObject()->className(),
                qPrintable(used.color(QPalette::PlaceholderText).name()),
                qPrintable(QApplication::palette("QLineEdit").color(QPalette::PlaceholderText).name(QColor::HexArgb)), qPrintable(accentColour(used).name()));
}

void VisualRules::inspect(QWidget *window, const QString &name, const QImage &picture, const QString &file)
{
    const Place place{window, name, picture, file, {}};
    QList<const QAbstractButton *> buttons;
    QList<const QWidget *> fields;
    int looked = 0;
    auto all = window->findChildren<QWidget *>();
    if (qobject_cast<QMenu *>(window)) // writes its lines itself
        all.prepend(window);
    for (auto *widget : all) {
        // A table without a frame is covered by its own content.
        const auto *area = qobject_cast<const QAbstractScrollArea *>(widget);
        // A page of Preferences is not a window of its own.
        if (!widget->isVisible() || widget->window() != window->window() || (area ? area->viewport() : widget)->visibleRegion().isEmpty())
            continue;
        ++looked;
        // The inside of a drop-down or number field belongs to it.
        const auto *parent = widget->parentWidget();
        const bool part = qobject_cast<const QComboBox *>(parent) || qobject_cast<const QTabBar *>(parent);
        // Every kind of part has its place in the baseline (private/ci/visual/categories.tsv).
        static QSet<QByteArray> kinds;
        if (const QByteArray kind(typeid(*widget).name()); !kinds.contains(kind)) {
            kinds.insert(kind);
            QSize size = widget->size();
            if (const auto *menu = qobject_cast<const QMenu *>(widget); menu && !menu->isEmpty())
                size = menu->actionGeometry(menu->actions().constFirst()).size();
            else if (const auto *tabs = qobject_cast<const QTabBar *>(widget); tabs && tabs->count())
                size = tabs->tabRect(0).size();
            else if (kind == typeid(QCheckBox).name())
                size = {widget->style()->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, widget), widget->style()->pixelMetric(QStyle::PM_IndicatorHeight, nullptr, widget)};
            std::printf("element\t%s\t%s\t%d\t%d\n", kind.constData(), qPrintable(name), size.width(), size.height());
        }
        if (!part && !qobject_cast<const QAbstractSpinBox *>(parent) && !name.contains(QStringLiteral(" / down ")))
            measure(place, widget);
        if (!part)
            readableTexts(place, widget);
        everyPaintedText(place, widget);
        if (const auto *main = dynamic_cast<const AccentButton *>(widget))
            mainButton(place, main);
        if (const auto *button = qobject_cast<const QAbstractButton *>(widget); button && !part && !button->text().isEmpty()) {
            menuArrow(place, button);
            if (const auto *push = qobject_cast<const QPushButton *>(button))
                enterPresses(place, push);
            if (qobject_cast<const QPushButton *>(button) || qobject_cast<const QToolButton *>(button))
                buttons.append(button);
        }
        if (const auto *table = qobject_cast<const QAbstractItemView *>(widget); table && !qobject_cast<const QHeaderView *>(widget))
            columns(place, table);
        if (!part && (qobject_cast<const QLineEdit *>(widget) || qobject_cast<const QComboBox *>(widget) || qobject_cast<const QAbstractSpinBox *>(widget)
                      || (qobject_cast<const QLabel *>(widget) && !static_cast<const QLabel *>(widget)->text().isEmpty())
                      || (qobject_cast<const QAbstractButton *>(widget) && !static_cast<const QAbstractButton *>(widget)->text().isEmpty())))
            fields.append(widget);
    }
    rowOfButtons(place, buttons);
    overlaps(place, fields);
    std::printf("visual page: %s, %d parts\n", qPrintable(name), looked);
    std::fflush(stdout);
}
