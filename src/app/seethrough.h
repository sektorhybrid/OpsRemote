// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QColor>
#include <QPalette>

#include <array>
#include <optional>

class QPainter;
class QPainterPath;
class QWidget;
namespace YAML {
class Node;
}

// See-through windows (Preferences → Appearance → Effects, no. 87): how much
// of what is behind shows through each part, from 0 (solid) to 100 (half of it). Backgrounds
// only: text, icons, selections and remote desktops stay solid.
//
// The one place for it. A window's background and the cards take the place of
// what is behind them, each with its own share; what stands on them (buttons,
// headings, tables, fields) is laid over, so it shows them, not the desktop.
// The style draws buttons, headings and fields (seethroughstyle.h), this file
// the rest; no palette is changed for it.
namespace SeeThrough {

enum class Part { Background, Cards, Messages, Buttons, Headings, Tables, Fields, Terminals, Lists, Menus };
constexpr int Parts = 10;
constexpr int Most = 100;

struct Transparency
{
    bool enabled = false;
    std::array<int, Parts> level{}; // kept while it is off

    int of(Part part) const { return level[size_t(part)]; }
    // The same to the eye: levels count only while it is on.
    bool looksLike(const Transparency &other) const { return enabled == other.enabled && (!enabled || level == other.level); }
};

// "background", "cards", … in the settings.
const char *keyOf(Part part);
Transparency fromYaml(const YAML::Node &node);
YAML::Node toYaml(const Transparency &transparency);

// Watches the whole application; call once, after QApplication exists.
void install();

const Transparency &current();
// For all windows, also those open now.
void set(const Transparency &transparency);
// After another style or other colours: what depends on them again.
void refresh();

// Whether anything is see-through at all (false where the system cannot).
bool on();
// How solid a part is: 1, down to 0.5.
double solid(Part part);
// colour with the part's share; as it is while nothing is see-through.
QColor through(QColor colour, Part part);

// Headings, Tables, Fields or none: what a scrolling widget holds.
std::optional<Part> contentOf(const QWidget *area);

// Fills path in the widget being painted: in place of what is there, not on
// top of it, so its share is its own. Only the Messages and Transfers lists
// (Part::Lists) lie over a window and show that.
void fill(QPainter &painter, const QWidget *widget, const QPainterPath &path, const QColor &colour, Part part);
constexpr Qt::Edges AllEdges = Qt::TopEdge | Qt::LeftEdge | Qt::RightEdge | Qt::BottomEdge;
// Chosen: Preferences → Appearance → Rounded corners. Inside: of a strip
// within the line of such a card.
enum class Corners { Square, Chosen, Inside };
// The outline of a card, 1 px.
using Line = QColor (*)(const QPalette &palette);
inline QColor middleLine(const QPalette &palette) { return palette.color(QPalette::Mid); }

struct Card
{
    QPalette::ColorRole ground = QPalette::Base; // NoRole: what is behind stays
    std::optional<Part> part = Part::Cards;      // none: always solid
    Line line = nullptr;
    Corners corners = Corners::Chosen;
    Qt::Edges round = AllEdges; // which of its sides have round corners
};
// The one way to make a card, box or strip: ground and outline are drawn
// before widget's own painting, with the corners chosen in Preferences.
void card(QWidget *widget, const Card &look);

// The one colour of a window's background: the middle of what the style
// draws there (some themes shade it, which shows as stripes).
QColor windowColour(const QWidget *window);
// The ground of a table or list (area), always solid.
QColor solidGround(const QWidget *area);

}
