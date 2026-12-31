// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "visualrules.h"

#include "accentbutton.h"
#include "paintedtexts.h"
#include "picturecolours.h"
#include "readable.h"
#include "tabactivity.h"
#include "tablebox.h"

#include <Kvantum.h>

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
#include <QEnterEvent>
#include <QHeaderView>
#include <QHoverEvent>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProxyStyle>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOption>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>
#include <bitset>
#include <cstdio>
#include <optional>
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
// What is not available: paler on purpose, but still there.
constexpr double Faint = 2;
// macOS draws its own pressed button grey with white words (3.9); that is how
// the system looks, and only for that moment (user, 2026-12-31, no. 257).
constexpr double PressedByMacOs = 3;

// What a part can be in while it is looked at.
enum class State { Rest, Pointer, Pressed, Keyboard, NotAvailable, Behind };

int findings = 0; // of the whole run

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
    State state = State::Rest;
    const QWidget *only = nullptr; // look at this part alone
    mutable QList<Asked> asked;
    struct Written { QString text; QRect where; QColor colour; };
    mutable QList<Written> written; // every text that can be seen
    mutable std::optional<QColor> accent; // as the look paints it, once a picture
};

QString plain(QString text)
{
    return text.simplified().left(70);
}

void fault(const Place &place, const char *rule, const QWidget *widget, const QString &text, const QString &detail, const QRect &where)
{
    ++findings;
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

QColor paintedAccent(const QWidget *window);

bool sameHue(const QColor &one, const QColor &other)
{
    const int apart = qAbs(one.hsvHue() - other.hsvHue());
    return qMin(apart, 360 - apart) <= 25;
}

bool isAccent(const Place &place, const QColor &ground)
{
    if (!isColoured(ground))
        return false;
    if (!place.accent)
        place.accent = paintedAccent(place.window);
    const QColor look = *place.accent, named = frontColour(place.window->palette(), QPalette::Highlight);
    return (isColoured(look) && sameHue(ground, look)) || (isColoured(named) && sameHue(ground, named));
}

// A push button in the look of macOS itself.
bool drawnByMacOs(const QWidget *widget)
{
    if (!qobject_cast<const QPushButton *>(widget))
        return false;
    const QStyle *style = widget->style();
    while (const auto *proxy = qobject_cast<const QProxyStyle *>(style)) {
        if (!proxy->baseStyle() || proxy->baseStyle() == style)
            break;
        style = proxy->baseStyle();
    }
    return style->name().compare(QLatin1String("macos"), Qt::CaseInsensitive) == 0;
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
    double value = contrastOf(ground, clearest);
    // And it has to be there in the picture: thin letters are paler than what
    // they are written in, but not by half (a shortcut that vanished, no. 252).
    if (colour.isValid())
        if (const double drawn = contrastOf(ground, clearestColour(image, ground)); drawn < 1 + (value - 1) * 0.5)
            value = drawn;
    // In its other states a part may take the accent colour as its ground.
    if (place.state != State::Rest && least == Texts && isAccent(place, ground))
        least = OnAccent;
    // ".." of a file list: two dots have no full pixel, only pale edges (user,
    // 2026-12-31, no. 260).
    if (least == Texts && std::all_of(text.cbegin(), text.cend(), [](QChar letter) { return letter == QLatin1Char('.'); }))
        least = Hints;
    if (place.state == State::Pressed && least == Texts && drawnByMacOs(widget))
        least = PressedByMacOs;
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
        return; // its texts: everyPaintedText()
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
        if (combo->isEditable())
            return; // its field is looked at by itself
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
    if (!widget->isEnabled())
        return true;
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
    return false;
}

// The style that draws, under those that only add rules.
const QStyle *drawingStyle()
{
    const QStyle *drawing = QApplication::style();
    while (const auto *proxy = qobject_cast<const QProxyStyle *>(drawing)) {
        if (!proxy->baseStyle() || proxy->baseStyle() == drawing || drawing->metaObject() != &QProxyStyle::staticMetaObject)
            break;
        drawing = proxy->baseStyle();
    }
    return drawing;
}

// How many pixels the icon beside this text takes, 0 for none.
int iconBeside(const QWidget *widget, const QPoint &text)
{
    if (const auto *view = qobject_cast<const QAbstractItemView *>(widget->parentWidget()); view && view->viewport() == widget) {
        const QVariant shown = view->indexAt(text).data(Qt::DecorationRole);
        if (shown.canConvert<QIcon>() && !shown.value<QIcon>().isNull())
            return shown.value<QIcon>().actualSize(view->iconSize().isValid() ? view->iconSize() : QSize(16, 16)).width();
        return shown.canConvert<QPixmap>() ? shown.value<QPixmap>().width() : 0;
    }
    if (const auto *tabs = qobject_cast<const QTabBar *>(widget))
        return tabs->tabAt(text) < 0 || tabs->tabIcon(tabs->tabAt(text)).isNull() ? 0 : tabs->iconSize().width();
    if (const auto *menu = qobject_cast<const QMenu *>(widget)) {
        const auto *action = menu->actionAt(text);
        // A Kvantum look draws the box of a tick there instead.
        const bool box = action && (action->isChecked() || (action->isCheckable() && QByteArray(drawingStyle()->metaObject()->className()).contains("Kvantum")));
        return !action || action->icon().isNull() || !action->isIconVisibleInMenu() || box ? 0 : menu->style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, menu);
    }
    const auto *button = qobject_cast<const QAbstractButton *>(widget);
    const auto *tool = qobject_cast<const QToolButton *>(widget);
    if (!button || button->icon().isNull() || (tool && tool->toolButtonStyle() != Qt::ToolButtonTextBesideIcon))
        return 0;
    return button->icon().actualSize(button->iconSize()).width();
}

// The icon beside a text by itself: measured together with it, the text's good
// colour hid a white icon on white (no. 223). It stands within the 12 px
// before the first of the texts of its line, whoever paints it.
void iconsBesideTexts(const Place &place, const QWidget *widget, const QList<PaintedText> &texts, const QList<QRect> &shapes)
{
    for (const auto &text : texts) {
        const QPoint middle = text.where.center();
        const int wide = inactive(widget, middle) ? 0 : iconBeside(widget, middle);
        if (wide <= 0)
            continue;
        // The first text of its cell, or of a menu's line (not the shortcut).
        const auto *view = qobject_cast<const QAbstractItemView *>(widget->parentWidget());
        const bool first = std::none_of(texts.cbegin(), texts.cend(), [&](const PaintedText &other) {
            return other.where.left() < text.where.left() && other.where.top() <= middle.y() && other.where.bottom() >= middle.y()
                   && (!view || view->indexAt(other.where.center()) == view->indexAt(middle));
        });
        if (!first)
            continue;
        QRect room(text.where.left() - wide - 12, middle.y() - 11, wide + 11, 22);
        // An arrow after the text (More Options).
        if (qobject_cast<const QAbstractButton *>(widget) && widget->layoutDirection() == Qt::RightToLeft)
            room.moveLeft(text.where.right() + 2);
        // What is drawn there. Some looks show no icons in menus and buttons.
        QRect icon;
        for (const QRect &shape : shapes)
            if (room.contains(shape))
                icon |= shape;
        if (icon.width() < 7 || icon.height() < 7)
            continue;
        // Half of it scrolled away tells nothing.
        if (seen(place, widget, icon).width() < icon.width())
            continue;
        if (place.state == State::Rest)
            std::printf("visual icon: %s\n", widget->parentWidget() ? widget->parentWidget()->metaObject()->className() : widget->metaObject()->className());
        readable(place, widget, icon, QStringLiteral("(icon) ") + text.text, Icons, "ICON");
    }
}

// What a part is painted over.
QImage behindOf(const Place &place, QWidget *widget)
{
    QImage behind(widget->size(), QImage::Format_ARGB32_Premultiplied);
    if (!qobject_cast<QPushButton *>(widget) && !qobject_cast<QComboBox *>(widget) && !qobject_cast<QTabBar *>(widget) && !qobject_cast<QHeaderView *>(widget->parentWidget())) {
        // A few of its own points tell.
        const QImage own = cut(place, seen(place, widget, widget->rect()));
        behind.fill(mainColour(own.scaled(own.size().boundedTo({48, 48}))));
        return behind;
    }
    // These paint a ground of their own, some a see-through one: all that holds
    // them, from the window on, without what stands beside them.
    QList<QWidget *> holders;
    for (auto *one = widget->parentWidget(); one; one = one->isWindow() ? nullptr : one->parentWidget())
        holders.prepend(one);
    behind.fill(place.window->palette().color(QPalette::Window));
    for (auto *one : std::as_const(holders)) {
        const QRect part(widget->mapTo(one, QPoint(0, 0)), widget->size());
        one->render(&behind, QPoint(0, 0), QRegion(part), one->isWindow() ? QWidget::DrawWindowBackground : QWidget::RenderFlags());
    }
    return behind;
}

// A field's text in its parts: before, chosen, after.
QList<PaintedText> chosenAndRest(const QLineEdit *edit, const QRect &line)
{
    const QPalette &palette = edit->palette();
    const auto at = [edit](Qt::InputMethodQuery end) { return qRound(edit->inputMethodQuery(end).toRectF().center().x()); };
    const int one = at(Qt::ImCursorRectangle), other = at(Qt::ImAnchorRectangle);
    const int left = qMax(qMin(one, other), 0), right = qMin(qMax(one, other), edit->width());
    const auto strip = [&](int from, int to) { return QRect(from, line.top(), to - from, line.height()); };
    const QString text = edit->displayText();
    const int start = edit->selectionStart(), end = edit->selectionEnd();
    QList<PaintedText> parts{{edit->selectedText(), strip(left, right), palette.color(QPalette::HighlightedText)}};
    if (start > 0 && left > line.left())
        parts.append({text.left(start), strip(line.left(), left), palette.color(QPalette::Text)});
    if (end < text.size())
        parts.append({text.mid(end), strip(right, qMin(edit->width(), right + edit->fontMetrics().horizontalAdvance(text.mid(end)))), palette.color(QPalette::Text)});
    return parts;
}

// Every text as it is painted, whoever paints it: the kinds above are asked
// for their text, others have none to give (the status bar's "Encrypted",
// no. 170), and a list's line can have two, of which only the clearer counted.
void everyPaintedText(const Place &place, QWidget *widget)
{
    // Its colours are the scheme the user chose.
    if (widget->inherits("Konsole::TerminalDisplay"))
        return;
    QList<QRect> shapes;
    auto texts = paintedTexts(widget, behindOf(place, widget), &shapes);
    if (texts.isEmpty())
        return;
    const auto *view = qobject_cast<const QAbstractItemView *>(widget->parentWidget());
    const auto *delegate = view && view->viewport() == widget ? view->itemDelegate() : nullptr;
    if (place.state == State::Rest)
        std::printf("visual painter: %s\n", delegate ? typeid(*delegate).name() : typeid(*widget).name());
    iconsBesideTexts(place, widget, texts, shapes);
    const QList<Asked> asked = place.asked;
    const auto *edit = qobject_cast<const QLineEdit *>(widget);
    // Chosen text stands on another ground than the text beside it: "10" of
    // "10 pt" (the check took them for one).
    if (edit && edit->hasSelectedText() && !texts.isEmpty())
        texts = chosenAndRest(edit, texts.first().where);
    for (const auto &[text, part, colour] : texts) {
        const QRect where = seen(place, widget, part);
        if (where.isEmpty())
            continue;
        if (const auto *top = place.window->childAt(where.center()); !top || top == widget || widget->isAncestorOf(top) || top->isAncestorOf(widget))
            place.written.append({text, where, colour});
        if (inactive(widget, part.center())) {
            readable(place, widget, part, text, Faint, "READABLE", colour);
            continue;
        }
        double least = !edit ? Texts : edit->text().isEmpty() ? Hints : text == edit->selectedText() ? OnAccent : Texts;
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

// Hues in steps of ten degrees.
using Hues = std::bitset<36>;

void addHues(Hues &hues, const QImage &picture)
{
    const QImage image = picture.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (const QColor here = QColor::fromRgba(image.pixel(x, y)); here.alpha() > 60 && here.hsvSaturation() >= 40)
                for (const int step : {35, 0, 1})
                    hues.set(size_t(here.hsvHue() / 10 + step) % 36);
}

void addHues(Hues &hues, const QIcon &icon, const QSize &size)
{
    static QHash<qint64, Hues> known;
    if (icon.isNull())
        return;
    if (!known.contains(icon.cacheKey())) {
        Hues own;
        for (const auto mode : {QIcon::Normal, QIcon::Active, QIcon::Selected})
            for (const auto on : {QIcon::Off, QIcon::On})
                addHues(own, icon.pixmap(size.isValid() ? size : QSize(16, 16), 1.0, mode, on).toImage());
        known.insert(icon.cacheKey(), own);
    }
    hues |= known.value(icon.cacheKey());
}

// The colours of the pictures this part shows: an icon has its own.
Hues iconHues(const QWidget *widget)
{
    Hues hues;
    if (const auto *button = qobject_cast<const QAbstractButton *>(widget))
        addHues(hues, button->icon(), button->iconSize());
    if (const auto *label = qobject_cast<const QLabel *>(widget); label && !label->pixmap().isNull())
        addHues(hues, label->pixmap().toImage());
    if (const auto *tabs = qobject_cast<const QTabBar *>(widget))
        for (int tab = 0; tab < tabs->count(); ++tab)
            addHues(hues, tabs->tabIcon(tab), tabs->iconSize());
    if (qobject_cast<const QMenu *>(widget) || qobject_cast<const QMenuBar *>(widget))
        for (const auto *action : widget->actions())
            addHues(hues, action->icon(), {});
    if (const auto *combo = qobject_cast<const QComboBox *>(widget))
        addHues(hues, combo->itemIcon(combo->currentIndex()), combo->iconSize());
    if (const auto *view = qobject_cast<const QAbstractItemView *>(widget->parentWidget()); view && view->viewport() == widget && view->model()) {
        for (int y = 2, lines = 0; y < widget->height() && lines < 80; ++lines) {
            const QModelIndex first = view->indexAt(QPoint(4, y));
            if (!first.isValid())
                break;
            for (int column = 0; column < view->model()->columnCount(first.parent()); ++column) {
                const QVariant shown = first.siblingAtColumn(column).data(Qt::DecorationRole);
                if (shown.canConvert<QIcon>())
                    addHues(hues, shown.value<QIcon>(), view->iconSize());
                else if (shown.canConvert<QPixmap>())
                    addHues(hues, shown.value<QPixmap>().toImage());
            }
            y = qMax(y + 4, view->visualRect(first).bottom() + 3);
        }
    }
    return hues;
}

// The coloured colours of the chosen theme.
QList<QColor> themeColours(const QWidget *window)
{
    const QPalette palette = QApplication::palette();
    QList<QColor> colours{paintedAccent(window), accentColour(palette), markColour(palette, frontColour(palette, QPalette::Window)),
                          markColour(palette, frontColour(palette, QPalette::Base))};
    for (const auto role : {QPalette::Window, QPalette::WindowText, QPalette::Base, QPalette::AlternateBase, QPalette::Text, QPalette::Button,
                            QPalette::ButtonText, QPalette::Highlight, QPalette::HighlightedText, QPalette::Link, QPalette::Accent})
        colours.append(palette.color(QPalette::Active, role));
    colours.removeIf([](const QColor &colour) { return colour.hsvSaturation() < 20; });
    return colours;
}

// The whole check: every coloured spot of the picture belongs to the theme or
// to a picture that is shown there. What does not is told with the part it is
// on; whether that kind may show a colour with a meaning (good, doubtful, bad)
// or colours of its own is in private/ci/visual/categories.tsv.
//   shade STATE WINDOW KIND text|drawn COLOUR PIXELS X Y WIDTH HEIGHT PICTURE THEME
void everyColour(const Place &place, const QList<QWidget *> &parts)
{
    const QList<QColor> theme = themeColours(place.window);
    std::bitset<360> known;
    for (const auto &colour : theme)
        for (int hue = 0; hue < 360; ++hue)
            if (sameHue(QColor::fromHsv(hue, 255, 255), QColor::fromHsv(qMax(0, colour.hsvHue()), 255, 255)))
                known.set(size_t(hue));
    QStringList names;
    for (const auto &colour : theme.mid(0, 3))
        names.append(colour.name());
    const auto tell = [&](const QWidget *widget, const char *what, const QColor &colour, int pixels, const QRect &where) {
        ++findings;
        const auto *view = qobject_cast<const QAbstractItemView *>(widget->parentWidget());
        const auto *delegate = view && view->viewport() == widget ? view->itemDelegate() : nullptr;
        std::printf("shade\t%d\t%s\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%s\t%s\n", int(place.state), qPrintable(place.name),
                    delegate ? typeid(*delegate).name() : typeid(*widget).name(), what, qPrintable(colour.name()), pixels, where.x(), where.y(),
                    where.width(), where.height(), qPrintable(place.file), qPrintable(names.join(QLatin1Char(' '))));
    };
    // Which part each point belongs to: what lies on top is painted last.
    const double scale = place.picture.devicePixelRatio();
    QImage owner(place.picture.size(), QImage::Format_RGB32);
    owner.fill(QColor::fromRgb(0));
    QPainter painter(&owner);
    painter.scale(scale, scale);
    for (int part = 0; part < parts.size(); ++part) {
        // A layer over the whole window lets what is below be seen.
        if (parts.at(part)->testAttribute(Qt::WA_TransparentForMouseEvents) && parts.at(part)->testAttribute(Qt::WA_NoSystemBackground))
            continue;
        const QRegion shown = parts.at(part)->visibleRegion();
        const QPoint at = parts.at(part)->mapTo(place.window, QPoint());
        for (const QRect &piece : shown)
            painter.fillRect(piece.translated(at), QColor::fromRgb(QRgb(part + 1)));
    }
    // Texts by the colour they are written in: the edges of their letters have
    // others, on purpose (each third of a point by itself).
    constexpr QRgb Letters = 0xffffff;
    for (const auto &text : std::as_const(place.written)) {
        painter.fillRect(text.where.adjusted(-2, -1, 2, 1), QColor::fromRgb(Letters));
        if (QColor plain = text.colour; isColoured(plain) && plain.alpha() > 60) {
            plain.setAlpha(255);
            const auto *widget = place.window->childAt(text.where.center());
            if (widget && !known.test(size_t(plain.hsvHue())))
                tell(widget, "text", plain, text.where.width() * text.where.height(), text.where);
        }
    }
    painter.end();
    struct Spot { int pixels = 0; QRect where; QColor strongest; };
    QHash<std::pair<int, int>, Spot> spots; // part, hue in steps of ten
    QRgb before = 0; // most points are as the one beside them
    bool belongs = true;
    for (int y = 0; y < place.picture.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(place.picture.constScanLine(y));
        const auto *whose = reinterpret_cast<const QRgb *>(owner.constScanLine(y));
        for (int x = 0; x < place.picture.width(); ++x) {
            const int red = qRed(line[x]), green = qGreen(line[x]), blue = qBlue(line[x]);
            const int most = std::max({red, green, blue}), least = std::min({red, green, blue});
            if (most < 70 || (most - least) * 255 < 90 * most)
                continue;
            if ((whose[x] & 0xffffff) == Letters || (line[x] == before && belongs))
                continue;
            const QColor here(line[x]);
            before = line[x];
            belongs = known.test(size_t(here.hsvHue()));
            if (belongs)
                continue;
            auto &spot = spots[{int(whose[x] & 0xffffff), here.hsvHue() / 10}];
            ++spot.pixels;
            spot.where |= QRect(int(x / scale), int(y / scale), 1, 1);
            if (!spot.strongest.isValid() || here.hsvSaturation() > spot.strongest.hsvSaturation())
                spot.strongest = here;
        }
    }
    QHash<int, Hues> icons;
    for (auto one = spots.cbegin(); one != spots.cend(); ++one) {
        const auto [part, hue] = one.key();
        const QWidget *widget = part > 0 && part <= parts.size() ? parts.at(part - 1) : place.window;
        if (one->pixels < 10 * scale * scale || widget->inherits("Konsole::TerminalDisplay"))
            continue;
        if (!icons.contains(part))
            icons.insert(part, iconHues(widget));
        if (icons.value(part).test(size_t(hue)))
            continue;
        tell(widget, "drawn", one->strongest, one->pixels, one->where);
    }
}

void mainButton(const Place &place, const AccentButton *button)
{
    if (!button->isEnabled())
        return;
    const QRect where = seen(place, button, button->rect().adjusted(5, 4, -5, -4));
    if (where.width() < 12 || where.height() < 8)
        return;
    const QColor fill = mainColour(cut(place, where)), look = paintedAccent(place.window);
    if (!isColoured(look))
        return; // the look ticks its boxes in grey
    if (!isColoured(fill) || !sameHue(fill, look))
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
            if (a->text().isEmpty() || b->text().isEmpty())
                continue; // a picture may be a tool button beside others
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

// Texts written over each other, whatever they belong to: the parts of a form
// alone missed a page squeezed together (no. 224).
void textsOverTexts(const Place &place)
{
    for (int one = 0; one < place.written.size(); ++one) {
        for (int other = one + 1; other < place.written.size(); ++other) {
            const auto &[first, a, colour1] = place.written.at(one);
            const auto &[second, b, colour2] = place.written.at(other);
            // Lines close together share their edges: the letters' middle.
            const QRect both = a.adjusted(1, a.height() / 4, -1, -a.height() / 4) & b.adjusted(1, b.height() / 4, -1, -b.height() / 4);
            if (first != second && both.width() > 3 && both.height() > 2)
                fault(place, "OVERLAP", place.window, plain(first) + QStringLiteral(" | ") + plain(second),
                      QStringLiteral("texts %1x%2 px over each other").arg(both.width()).arg(both.height()), a | b);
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
    std::printf("visual look: %s, placeholder %s, hint %s, accent %s\n", drawingStyle()->metaObject()->className(),
                qPrintable(used.color(QPalette::PlaceholderText).name()),
                qPrintable(QApplication::palette("QLineEdit").color(QPalette::PlaceholderText).name(QColor::HexArgb)), qPrintable(accentColour(used).name()));
}

namespace {

void inspectAs(State state, QWidget *window, const QString &name, const QImage &picture, const QString &file, const QWidget *only = nullptr)
{
    const Place place{window, name, picture, file, state, only, {}, {}, {}};
    QList<QWidget *> shown;
    QList<const QAbstractButton *> buttons;
    QList<const QWidget *> fields;
    int looked = 0;
    auto all = only ? QList<QWidget *>{const_cast<QWidget *>(only)} : window->findChildren<QWidget *>();
    if (qobject_cast<QMenu *>(window)) // writes its lines itself
        all.prepend(window);
    for (auto *widget : all) {
        // A table without a frame is covered by its own content.
        const auto *area = qobject_cast<const QAbstractScrollArea *>(widget);
        // A page of Preferences is not a window of its own.
        if (!widget->isVisible() || widget->window() != window->window() || (area ? area->viewport() : widget)->visibleRegion().isEmpty())
            continue;
        ++looked;
        shown.append(widget);
        // The inside of a drop-down or number field belongs to it.
        const auto *parent = widget->parentWidget();
        const bool part = qobject_cast<const QComboBox *>(parent) || qobject_cast<const QTabBar *>(parent);
        // Every kind of part has its place in the baseline (private/ci/visual/categories.tsv).
        static QSet<QByteArray> kinds;
        if (const QByteArray kind(typeid(*widget).name()); state == State::Rest && !kinds.contains(kind)) {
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
        if (state == State::Rest && !part && !qobject_cast<const QAbstractSpinBox *>(parent) && !name.contains(QStringLiteral(" / down ")))
            measure(place, widget);
        if (!part)
            readableTexts(place, widget);
        everyPaintedText(place, widget);
        if (const auto *main = dynamic_cast<const AccentButton *>(widget))
            mainButton(place, main);
        if (const auto *button = qobject_cast<const QAbstractButton *>(widget); button && !part && !button->text().isEmpty()) {
            menuArrow(place, button);
            // The keyboard makes the button it is on the one for Enter.
            if (const auto *push = qobject_cast<const QPushButton *>(button); push && state == State::Rest)
                enterPresses(place, push);
            if (qobject_cast<const QPushButton *>(button) || qobject_cast<const QToolButton *>(button))
                buttons.append(button);
        }
        // One with only an icon is as high as its neighbours too.
        if (const auto *icon = qobject_cast<const QPushButton *>(widget); icon && !part && icon->text().isEmpty() && !icon->isFlat())
            buttons.append(icon);
        if (const auto *table = qobject_cast<const QAbstractItemView *>(widget); table && !qobject_cast<const QHeaderView *>(widget))
            columns(place, table);
        if (!part && (qobject_cast<const QLineEdit *>(widget) || qobject_cast<const QComboBox *>(widget) || qobject_cast<const QAbstractSpinBox *>(widget)
                      || (qobject_cast<const QLabel *>(widget) && !static_cast<const QLabel *>(widget)->text().isEmpty())
                      || (qobject_cast<const QAbstractButton *>(widget) && !static_cast<const QAbstractButton *>(widget)->text().isEmpty())))
            fields.append(widget);
    }
    if (!only)
        everyColour(place, shown);
    // The rest does not change with the state.
    if (state != State::Rest)
        return;
    rowOfButtons(place, buttons);
    overlaps(place, fields);
    textsOverTexts(place);
    std::printf("visual page: %s, %d parts\n", qPrintable(name), looked);
    std::fflush(stdout);
}

// A line of a list, a tab or a heading under the pointer: they ask where it is.
void pointAt(QWidget *widget, bool chosen, bool leave)
{
    QPointF at(-1, -1);
    if (const auto *view = qobject_cast<const QAbstractItemView *>(widget->parentWidget()); view && view->viewport() == widget && !qobject_cast<const QHeaderView *>(view)) {
        for (int y = 4; y < widget->height() && at.x() < 0; y += 8)
            if (const QModelIndex cell = view->indexAt(QPoint(20, y)); cell.isValid() && cell.flags().testFlag(Qt::ItemIsEnabled)
                && view->selectionModel() && view->selectionModel()->isSelected(cell) == chosen)
                at = view->visualRect(cell).intersected(widget->rect()).center();
    } else if (const auto *header = widget->parentWidget() ? qobject_cast<const QHeaderView *>(widget->parentWidget()) : nullptr; header && header->viewport() == widget) {
        at = QPointF(8, widget->height() / 2.0);
    } else if (const auto *tabs = qobject_cast<const QTabBar *>(widget)) {
        for (int tab = 0; tab < tabs->count() && at.x() < 0; ++tab)
            if (tabs->isTabVisible(tab) && tabs->isTabEnabled(tab) && (tab == tabs->currentIndex()) == chosen)
                at = tabs->tabRect(tab).center();
    } else {
        at = QRectF(widget->rect()).center();
    }
    if (at.x() < 0)
        return;
    const QPointF global = widget->mapToGlobal(at);
    widget->setAttribute(Qt::WA_UnderMouse, !leave);
    if (leave) {
        QEvent left(QEvent::Leave);
        QApplication::sendEvent(widget, &left);
        QHoverEvent gone(QEvent::HoverLeave, QPointF(-1, -1), QPointF(-1, -1), at);
        QApplication::sendEvent(widget, &gone);
        return;
    }
    QEnterEvent entered(at, at, global);
    QApplication::sendEvent(widget, &entered);
    for (const auto type : {QEvent::HoverEnter, QEvent::HoverMove}) {
        QHoverEvent hover(type, at, global, QPointF(-1, -1));
        QApplication::sendEvent(widget, &hover);
    }
}

QImage pictureOf(QWidget *window, const QRect &part = QRect(QPoint(), QSize(-1, -1)))
{
    // The state itself, not the way there.
    for (const auto *style = QApplication::style(); style;) {
        if (const auto *kvantum = dynamic_cast<const Kvantum::Style *>(style))
            kvantum->endFades();
        const auto *proxy = qobject_cast<const QProxyStyle *>(style);
        style = proxy && proxy->baseStyle() != style ? proxy->baseStyle() : nullptr;
    }
    return window->grab(part).toImage().convertToFormat(QImage::Format_RGB32);
}

}

void VisualRules::inspect(QWidget *window, const QString &name, const QImage &picture, const QString &file)
{
    inspectAs(State::Rest, window, name, picture, file);
}

void VisualRules::inspectStates(QWidget *window, const QString &name, const std::function<void(const QImage &, const QString &)> &save)
{
    const QImage rest = pictureOf(window);
    const auto look = [&](State state, const char *label, const QWidget *only = nullptr) {
        const QString title = name + QStringLiteral(" / ") + QLatin1String(label), file = QLatin1String(label) + QStringLiteral("-%1.png").arg(findings);
        const int before = findings;
        QImage picture;
        if (only) { // the rest is as before
            const QRect where = QRect(only->mapTo(window, QPoint()), only->size()) & window->rect();
            picture = rest;
            const QImage piece = pictureOf(window, where);
            QPainter(&picture).drawImage(where.topLeft(), piece);
        } else {
            picture = pictureOf(window);
        }
        inspectAs(state, window, title, picture, file, only);
        if (findings > before)
            save(picture, file);
    };
    if (auto *menu = qobject_cast<QMenu *>(window)) {
        auto *before = menu->activeAction();
        for (auto *action : menu->actions())
            if (action->isEnabled() && action->isVisible() && !action->isSeparator()) {
                menu->setActiveAction(action);
                look(State::Pointer, "pointer");
                break;
            }
        menu->setActiveAction(before);
        return;
    }
    QList<QPointer<QWidget>> parts;
    for (auto *widget : window->findChildren<QWidget *>())
        if (widget->isVisible() && widget->window() == window->window() && widget->isEnabled() && !widget->visibleRegion().isEmpty())
            parts.append(widget);
    // The pointer over everything that answers to it, then everything pressed.
    for (const bool pressed : {false, true}) {
        for (const auto &part : std::as_const(parts)) {
            if (part)
                pointAt(part, pressed, false);
            if (auto *button = qobject_cast<QAbstractButton *>(part.data()); pressed && button)
                button->setDown(true);
        }
        if (pressed)
            look(State::Pressed, "pressed");
        else
            look(State::Pointer, "pointer");
        for (const auto &part : std::as_const(parts)) {
            if (auto *button = qobject_cast<QAbstractButton *>(part.data()); pressed && button)
                button->setDown(false);
            if (part)
                pointAt(part, pressed, true);
        }
    }
    // With the keyboard, one after the other.
    const QPointer<QWidget> had = QApplication::focusWidget();
    for (const auto &part : std::as_const(parts)) {
        if (!part || !(part->focusPolicy() & Qt::TabFocus))
            continue;
        const QSignalBlocker quiet(part.data());
        part->setFocus(Qt::TabFocusReason);
        if (part->hasFocus())
            look(State::Keyboard, "keyboard", part);
    }
    if (had)
        had->setFocus(Qt::OtherFocusReason);
    // Not available: the attribute alone, so that nothing in the program answers.
    for (const auto &part : std::as_const(parts))
        if (part)
            part->setAttribute(Qt::WA_Disabled, true);
    look(State::NotAvailable, "not available");
    for (const auto &part : std::as_const(parts))
        if (part)
            part->setAttribute(Qt::WA_Disabled, false);
    // Behind another window.
    QT_WARNING_PUSH
    QT_WARNING_DISABLE_DEPRECATED
    QApplication::setActiveWindow(nullptr);
    QT_WARNING_POP
    // Windows asks which window is really in front: a small one of ours goes
    // there (no. 258). Its child, so that an open dialog lets it.
    std::optional<QWidget> other;
    if (window->isActiveWindow()) {
        other.emplace(window, Qt::Window);
        other->setGeometry(QRect(window->geometry().topLeft(), QSize(160, 60)));
        other->show();
        for (int tries = 0; tries < 50 && window->isActiveWindow(); ++tries) {
            other->activateWindow();
            QEventLoop loop;
            QTimer::singleShot(20, &loop, &QEventLoop::quit);
            loop.exec();
        }
    }
    if (window->isActiveWindow())
        std::printf("visual\tSTATE\t%s\tQWidget\t\tstays in front, not measured behind another window\t0\t0\t0\t0\t\n", qPrintable(name));
    else
        look(State::Behind, "behind");
    other.reset();
    bringToFront(window);
    std::printf("visual states: %s, %lld parts\n", qPrintable(name), qlonglong(parts.size()));
    std::fflush(stdout);
}
