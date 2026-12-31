// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "accentbutton.h"
#include "listarrow.h"
#include "picturecolours.h"
#include "readable.h"
#include "seethrough.h"
#include "themes.h"

#include <QBoxLayout>
#include <QImage>
#include <QMainWindow>
#include <QMap>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOption>
#include <QToolBar>

#include <optional>
#include <tuple>

// Found in every style made below, whatever it is based on.
class SeeThroughLayer
{
public:
    virtual ~SeeThroughLayer() = default;
    // The sizes laid over the style (themes/baseline.yaml).
    void setValues(const ThemeValues &values) { m_values = values; }
    // What it measured of the look on the way: worked out again when next drawn.
    virtual void forget() const = 0;

protected:
    ThemeValues m_values;
};

// Any style (Base), with what OpsRemote adds to all of them: one solid colour
// behind every window, and the see-through share of buttons and tabs, table
// headings, fields, menus and tooltips. Bars at a window's edge are left out,
// so that its background goes on under them.
template<typename Base>
class SeeThroughStyle : public Base, public SeeThroughLayer
{
public:
    using Base::Base;

    void forget() const override
    {
        m_middles.clear();
        m_behindIcons.clear();
        m_behindRows.clear();
    }

    using Base::polish;
    void polish(QWidget *widget) override
    {
        Base::polish(widget);
        if (m_values.gap >= 0 && m_values.rows >= 0 && widget->layout())
            spaceRows(widget->layout());
    }

    int pixelMetric(QStyle::PixelMetric metric, const QStyleOption *option = nullptr, const QWidget *widget = nullptr) const override
    {
        switch (metric) {
        case QStyle::PM_LayoutHorizontalSpacing:
            return m_values.gap >= 0 ? m_values.gap : Base::pixelMetric(metric, option, widget);
        case QStyle::PM_LayoutVerticalSpacing:
            return m_values.rows >= 0 ? m_values.rows : Base::pixelMetric(metric, option, widget);
        case QStyle::PM_LayoutLeftMargin:
        case QStyle::PM_LayoutTopMargin:
        case QStyle::PM_LayoutRightMargin:
        case QStyle::PM_LayoutBottomMargin:
            return m_values.edge >= 0 ? m_values.edge : Base::pixelMetric(metric, option, widget);
        default:
            return Base::pixelMetric(metric, option, widget);
        }
    }

    QSize sizeFromContents(QStyle::ContentsType type, const QStyleOption *option, const QSize &contents, const QWidget *widget = nullptr) const override
    {
        QSize size = Base::sizeFromContents(type, option, contents, widget);
        const bool control = type == QStyle::CT_PushButton || type == QStyle::CT_LineEdit || type == QStyle::CT_ComboBox || type == QStyle::CT_SpinBox;
        // One height for all; a larger text of the user's gets its room.
        if (control && m_values.control > 0)
            size.setHeight(qMax(m_values.control, (option ? option->fontMetrics.height() : 0) + m_values.controlRoom));
        if (type == QStyle::CT_ItemViewItem && option && size.height() > 0)
            size.setHeight(qMax(size.height(), option->fontMetrics.height() + m_values.listRoom));
        return size;
    }

    void drawPrimitive(QStyle::PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget = nullptr) const override
    {
        if (element == QStyle::PE_IndicatorBranch && (option->state & QStyle::State_Children)) {
            paintListArrow(option, painter, widget);
            return;
        }
        if (element == QStyle::PE_Widget && widget && widget->isWindow()) {
            painter->fillRect(option->rect, middleColour(option, widget));
            return;
        }
        if (backgroundGoesOn()) {
            if (element == QStyle::PE_PanelStatusBar || element == QStyle::PE_PanelMenuBar || element == QStyle::PE_FrameStatusBarItem)
                return;
            // Around the pages of tabs: the line alone.
            if (const auto *pages = qstyleoption_cast<const QStyleOptionTabWidgetFrame *>(option); pages && element == QStyle::PE_FrameTabWidget) {
                QStyleOptionTabWidgetFrame line(*pages);
                line.palette.setColor(QPalette::Window, Qt::transparent);
                Base::drawPrimitive(element, &line, painter, widget);
                return;
            }
        }
        // Around a table or text, some themes with its ground.
        if (element == QStyle::PE_Frame || element == QStyle::PE_FrameWindow) {
            draw(SeeThrough::contentOf(widget), painter, [&] { Base::drawPrimitive(element, option, painter, widget); });
            return;
        }
        // The selected row stays solid, also where a theme's own colour for it
        // lets a little through.
        if (element == QStyle::PE_PanelItemViewItem && widget && (option->state & QStyle::State_Selected) && SeeThrough::solid(SeeThrough::Part::Tables) < 1)
            painter->fillRect(option->rect, SeeThrough::solidGround(widget));
        // Before the first cell of a selected line, where a tree has its arrows:
        // the cells' own pale colour (TableCells).
        if (element == QStyle::PE_PanelItemViewRow && (option->state & QStyle::State_Selected) && widget && widget->parentWidget() && widget->parentWidget()->inherits("TableBox")) {
            painter->fillRect(option->rect, mixed(option->palette.color(QPalette::Base), accentColour(option->palette), 0.24));
            return;
        }
        // Every second line of a table, shaded over its ground.
        if (const auto *item = qstyleoption_cast<const QStyleOptionViewItem *>(option);
            item && element == QStyle::PE_PanelItemViewRow && !(item->state & QStyle::State_Selected)) {
            draw(SeeThrough::Part::Tables, painter, [&] { Base::drawPrimitive(element, option, painter, widget); });
            return;
        }
        draw(partOf(element), painter, [&] { Base::drawPrimitive(element, option, painter, widget); });
    }
    void drawControl(QStyle::ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget = nullptr) const override
    {
        if (backgroundGoesOn()) {
            if (element == QStyle::CE_MenuBarEmptyArea || element == QStyle::CE_ToolBar)
                return;
            // Its text alone, unless it is chosen.
            if (const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(option);
                item && element == QStyle::CE_MenuBarItem && !(item->state & (QStyle::State_Selected | QStyle::State_Sunken))) {
                this->proxy()->drawItemText(painter, item->rect, Qt::AlignCenter | Qt::TextShowMnemonic | Qt::TextDontClip | Qt::TextSingleLine, item->palette, item->state & QStyle::State_Enabled,
                                            item->text, QPalette::WindowText);
                return;
            }
        }
        // Dark icons on a dark tool bar, or on a dark button.
        const auto *button = element == QStyle::CE_ToolButtonLabel && widget ? qstyleoption_cast<const QStyleOptionToolButton *>(option) : nullptr;
        const auto *bar = button ? qobject_cast<const QToolBar *>(widget->parentWidget()) : nullptr;
        if (button && !button->icon.isNull()) {
            const bool flat = !bar && (button->state & QStyle::State_AutoRaise); // on the window itself
            QStyleOptionToolButton readable(*button);
            readable.icon = Readable::icon(button->icon, button->iconSize, widget->devicePixelRatioF(), flat ? option->palette.color(QPalette::Window) : behindIcon(option, bar));
            Base::drawControl(element, &readable, painter, widget);
            return;
        }
        // An icon in a menu, or in a chosen row of a list, that would be lost there
        // (nos. 226, 227).
        const bool chosen = option->state & QStyle::State_Selected;
        if (const auto *item = element == QStyle::CE_MenuItem ? qstyleoption_cast<const QStyleOptionMenuItem *>(option) : nullptr; item && !item->icon.isNull()) {
            const int side = this->proxy()->pixelMetric(QStyle::PM_SmallIconSize, option, widget);
            const auto readable = withReadableIcon(element, *item, {side, side}, chosen ? QPalette::HighlightedText : QPalette::WindowText, QIcon::Normal, painter, widget);
            draw(partOf(element), painter, [&] { Base::drawControl(element, &readable, painter, widget); });
            return;
        }
        if (const auto *item = element == QStyle::CE_ItemViewItem && chosen ? qstyleoption_cast<const QStyleOptionViewItem *>(option) : nullptr; item && !item->icon.isNull()) {
            const auto readable = withReadableIcon(element, *item, item->decorationSize, QPalette::HighlightedText, QIcon::Selected, painter, widget);
            draw(partOf(element), painter, [&] { Base::drawControl(element, &readable, painter, widget); });
            return;
        }
        draw(partOf(element), painter, [&] { Base::drawControl(element, option, painter, widget); });
    }
    void drawComplexControl(QStyle::ComplexControl control, const QStyleOptionComplex *option, QPainter *painter, const QWidget *widget = nullptr) const override
    {
        std::optional<SeeThrough::Part> part;
        if (control == QStyle::CC_ComboBox) {
            const auto *box = qstyleoption_cast<const QStyleOptionComboBox *>(option);
            part = box && box->editable ? SeeThrough::Part::Fields : SeeThrough::Part::Buttons;
        } else if (control == QStyle::CC_SpinBox) {
            part = SeeThrough::Part::Fields;
        }
        draw(part, painter, [&] { Base::drawComplexControl(control, option, painter, widget); });
    }

private:
    // A menu's line or a list's row, its icon in the text's colour where it could
    // not be seen on what the look draws behind it.
    template<typename Row>
    Row withReadableIcon(QStyle::ControlElement element, const Row &row, const QSize &size, QPalette::ColorRole text, QIcon::Mode mode, QPainter *painter, const QWidget *widget) const
    {
        const QColor plain = row.palette.color(element == QStyle::CE_MenuItem ? QPalette::Window : QPalette::Base);
        const auto key = std::tuple(int(element), plain.rgba(), row.palette.color(QPalette::Highlight).rgba(), int(row.state & (QStyle::State_Selected | QStyle::State_Active | QStyle::State_Enabled)));
        auto known = m_behindRows.constFind(key);
        if (known == m_behindRows.cend()) {
            Row empty(row);
            empty.icon = QIcon();
            empty.text.clear();
            empty.rect = QRect(0, 0, 120, 32);
            QImage image(empty.rect.size(), QImage::Format_RGB32);
            image.fill(plain);
            QPainter drawing(&image);
            Base::drawControl(element, &empty, &drawing, widget);
            drawing.end();
            known = m_behindRows.insert(key, image.pixelColor(empty.rect.center()));
        }
        Row readable(row);
        readable.icon = Readable::iconOnRow(row.icon, size, painter->device()->devicePixelRatioF(), *known, Readable::onAccent(row.palette.color(text), *known), mode);
        return readable;
    }

    // The lines of a tree are the style's, with room for the arrow, which is ours.
    void paintListArrow(const QStyleOption *option, QPainter *painter, const QWidget *widget) const
    {
        QStyleOptionViewItem lines;
        if (const auto *item = qstyleoption_cast<const QStyleOptionViewItem *>(option))
            lines = *item;
        else
            lines.QStyleOption::operator=(*option);
        lines.state &= ~QStyle::State_Children;
        QPainterPath around, room;
        around.addRect(option->rect);
        room.addEllipse(QRectF(option->rect).center(), ListArrow::Room, ListArrow::Room);
        painter->save();
        painter->setClipPath(around.subtracted(room), Qt::IntersectClip);
        Base::drawPrimitive(QStyle::PE_IndicatorBranch, &lines, painter, widget);
        painter->restore();
        const QColor base = option->palette.color(QPalette::Active, QPalette::Base);
        ListArrow::paint(painter, option->rect, listArrow(option, widget), option->state & QStyle::State_Open, option->direction == Qt::RightToLeft,
                         Readable::quieter(option->palette.color(QPalette::Active, QPalette::Text), base, 0.8, Readable::Texts));
    }

    ListArrow::Kind listArrow(const QStyleOption *option, const QWidget *widget) const
    {
        if (ListArrow::chosen() != ListArrow::Kind::AsTheme)
            return ListArrow::chosen();
        if (m_values.listArrow != ListArrow::Kind::AsTheme)
            return m_values.listArrow;
        if (!m_listArrow) { // a theme of the user's: as its own one looks
            constexpr int Side = 24, Scale = 4;
            QStyleOptionViewItem closed;
            closed.QStyleOption::operator=(*option);
            closed.rect = QRect(0, 0, Side, Side);
            closed.state = QStyle::State_Children | QStyle::State_Enabled | QStyle::State_Active;
            closed.direction = Qt::LeftToRight;
            QImage image(Side * Scale, Side * Scale, QImage::Format_ARGB32_Premultiplied);
            image.setDevicePixelRatio(Scale);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            Base::drawPrimitive(QStyle::PE_IndicatorBranch, &closed, &painter, widget);
            painter.end();
            m_listArrow = ListArrow::recognised(image);
        }
        return *m_listArrow;
    }

    // A row inside a column or a form takes the column's spacing, meant for lines one
    // below the other: its parts get the one for side by side.
    void spaceRows(QLayout *layout) const
    {
        for (int at = 0; at < layout->count(); ++at) {
            auto *inner = layout->itemAt(at)->layout();
            if (!inner)
                continue;
            if (auto *row = qobject_cast<QHBoxLayout *>(inner); row && !qobject_cast<QHBoxLayout *>(layout) && (row->spacing() < 0 || row->spacing() == m_values.rows))
                row->setSpacing(m_values.gap);
            spaceRows(inner);
        }
    }

    // Some themes shade their windows, which shows as stripes on large ones:
    // one colour everywhere, the middle of what the theme draws.
    QColor middleColour(const QStyleOption *option, const QWidget *widget) const
    {
        const QColor plain = option->palette.color(QPalette::Window);
        const auto key = std::tuple(plain.rgba(), bool(option->state & QStyle::State_Active), qobject_cast<const QMainWindow *>(widget) != nullptr);
        if (const auto known = m_middles.constFind(key); known != m_middles.cend())
            return *known;
        constexpr int Side = 101;
        QStyleOption small(*option);
        small.rect = QRect(0, 0, Side, Side);
        QImage image(small.rect.size(), QImage::Format_ARGB32_Premultiplied);
        // Never see-through, as WhiteSur light has it for windows behind others:
        // what was there before would stay under it (2026-12-29).
        image.fill(plain.rgb());
        QPainter painter(&image);
        Base::drawPrimitive(QStyle::PE_Widget, &small, &painter, widget);
        painter.end();
        const QColor middle = image.pixelColor(Side / 2, Side / 2);
        m_middles.insert(key, middle);
        return middle;
    }

    // The colour of a tool bar, or without one of a button.
    QColor behindIcon(const QStyleOption *option, const QToolBar *bar) const
    {
        const QColor plain = option->palette.color(QPalette::Window);
        if (bar && backgroundGoesOn())
            return plain;
        // Kvantum colours a bar by where it stands, under the menus or not. While the
        // look changes it may be painted before it has its place: that colour is
        // not for later (no. 233).
        const auto *window = bar ? qobject_cast<const QMainWindow *>(bar->parentWidget()) : nullptr;
        const QWidget *menus = window ? window->menuWidget() : nullptr;
        const auto key = std::tuple(plain.rgba(), bar != nullptr, bar ? bar->y() : 0, menus && menus->isVisible() ? menus->y() + menus->height() : -1);
        if (const auto known = m_behindIcons.constFind(key); known != m_behindIcons.cend())
            return *known;
        const QRect all(0, 0, 120, 32);
        QImage image(all.size(), QImage::Format_RGB32);
        image.fill(plain);
        QPainter painter(&image);
        const auto drawn = [&](auto empty, QStyle::State state) {
            empty.palette = option->palette;
            empty.rect = all;
            empty.state = QStyle::State_Enabled | QStyle::State_Active | state;
            return empty;
        };
        if (bar) {
            const auto empty = drawn(QStyleOptionToolBar(), QStyle::State_Horizontal);
            Base::drawControl(QStyle::CE_ToolBar, &empty, &painter, bar);
        } else {
            const auto empty = drawn(QStyleOptionToolButton(), QStyle::State_Raised);
            Base::drawPrimitive(QStyle::PE_PanelButtonTool, &empty, &painter, nullptr);
        }
        painter.end();
        return *m_behindIcons.insert(key, image.pixelColor(all.center()));
    }

    static bool backgroundGoesOn() { return SeeThrough::solid(SeeThrough::Part::Background) < 1; }

    static std::optional<SeeThrough::Part> partOf(QStyle::PrimitiveElement element)
    {
        switch (element) {
        case QStyle::PE_PanelButtonCommand:
        case QStyle::PE_PanelButtonBevel:
        case QStyle::PE_PanelButtonTool: return SeeThrough::Part::Buttons;
        case QStyle::PE_PanelLineEdit: return SeeThrough::Part::Fields;
        case QStyle::PE_PanelMenu:
        case QStyle::PE_PanelTipLabel: return SeeThrough::Part::Menus;
        default: return {};
        }
    }
    static std::optional<SeeThrough::Part> partOf(QStyle::ControlElement element)
    {
        switch (element) {
        case QStyle::CE_PushButtonBevel:
        case QStyle::CE_TabBarTabShape: return SeeThrough::Part::Buttons;
        case QStyle::CE_HeaderSection:
        case QStyle::CE_HeaderEmptyArea: return SeeThrough::Part::Headings;
        case QStyle::CE_MenuEmptyArea: return SeeThrough::Part::Menus;
        default: return {};
        }
    }

    // One element often draws another: only the outer one counts.
    template<typename Draw>
    void draw(std::optional<SeeThrough::Part> part, QPainter *painter, Draw base) const
    {
        const double solid = part && !m_inside ? SeeThrough::solid(*part) : 1;
        if (solid >= 1) {
            base();
            return;
        }
        m_inside = true;
        const double before = painter->opacity();
        painter->setOpacity(before * solid);
        base();
        painter->setOpacity(before);
        m_inside = false;
    }

    mutable std::optional<ListArrow::Kind> m_listArrow;
    mutable QMap<std::tuple<QRgb, bool, bool>, QColor> m_middles;
    mutable QMap<std::tuple<QRgb, bool, int, int>, QColor> m_behindIcons;
    mutable QMap<std::tuple<int, QRgb, QRgb, int>, QColor> m_behindRows;
    static inline bool m_inside = false; // for all: a style may draw through another
};
