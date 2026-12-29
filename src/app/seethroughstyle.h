// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "readable.h"
#include "seethrough.h"

#include <QImage>
#include <QMainWindow>
#include <QMap>
#include <QMenuBar>
#include <QPainter>
#include <QStyleOption>
#include <QToolBar>

#include <optional>
#include <tuple>

// Found in every style made below, whatever it is based on.
class SeeThroughLayer
{
public:
    virtual ~SeeThroughLayer() = default;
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

    void drawPrimitive(QStyle::PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget = nullptr) const override
    {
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
        if (button && !button->icon.isNull() && (bar || !(button->state & QStyle::State_AutoRaise))) {
            QStyleOptionToolButton readable(*button);
            readable.icon = Readable::icon(button->icon, button->iconSize, widget->devicePixelRatioF(), behindIcon(option, bar));
            Base::drawControl(element, &readable, painter, widget);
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
        image.fill(plain);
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
        const auto key = std::pair(plain.rgba(), bar != nullptr);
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

    mutable QMap<std::tuple<QRgb, bool, bool>, QColor> m_middles;
    mutable QMap<std::pair<QRgb, bool>, QColor> m_behindIcons;
    static inline bool m_inside = false; // for all: a style may draw through another
};
