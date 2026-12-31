// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "seethrough.h"

#include "picturecolours.h"
#include "capabilities.h"
#include "roundedcorners.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QEvent>
#include <QHeaderView>
#include <QImage>
#include <QMenu>
#include <QMessageBox>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QStyle>
#include <QStyleOption>
#include <QTextEdit>
#include <QTimer>
#include <QWidget>
#include <QWindow>

#include <qtermwidget.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>

namespace SeeThrough {

namespace {

Transparency chosen;

// Filled by their style or their scroll area while nothing is see-through.
constexpr char Emptied[] = "opsremoteBackgroundTakenAway";
// … and since then by the Watcher, with this part's share.
constexpr char Filled[] = "opsremoteBackgroundPart";
constexpr char Prepared[] = "opsremoteSeeThrough";

bool isPlainWindow(const QWidget *widget)
{
    const auto type = widget->windowType();
    return widget->isWindow() && (type == Qt::Window || type == Qt::Dialog || type == Qt::Sheet);
}

bool isPopup(const QWidget *widget)
{
    return widget->isWindow() && (qobject_cast<const QMenu *>(widget) || widget->inherits("QTipLabel"));
}

Part partOf(const QWidget *window)
{
    return qobject_cast<const QMessageBox *>(window) ? Part::Messages : Part::Background;
}

// Only parts that need nothing of the windows: the Messages and Transfers
// lists show the window under them, menus are windows of their own.
bool onlyWithinWindows()
{
    bool within = false;
    for (int i = 0; i < Parts; ++i) {
        const bool chosenPart = chosen.level[size_t(i)] > 0;
        if (const auto part = Part(i); part == Part::Lists || part == Part::Menus)
            within = within || chosenPart;
        else if (chosenPart)
            return false;
    }
    return within;
}

// Whether a window has to let through what is behind it. One that does goes on
// until transparency is off: making it again closes and opens it.
bool letsThrough(const QWidget *window)
{
    return on() && ((isPlainWindow(window) && (window->property(Prepared).toBool() || !onlyWithinWindows())) || (isPopup(window) && solid(Part::Menus) < 1));
}

// A window's alpha channel is fixed when the system makes it, on Wayland also
// that it is solid: one that is there already is released and made again in
// its place. This does not answer an open question, as hiding its widget would. (Seen
// on Wayland 2026-12-27: a new default format, or the same by setParent(),
// leaves the window black behind.)
void makeAgain(QWidget *window)
{
    auto *handle = window->windowHandle();
    const bool wanted = window->property(Prepared).toBool();
    if (!handle || (handle->requestedFormat().alphaBufferSize() > 0) == wanted)
        return;
    auto format = handle->requestedFormat();
    format.setAlphaBufferSize(wanted ? 8 : -1);
    handle->destroy();
    handle->setFormat(format);
}

int depthOf(const QWidget *window)
{
    int depth = 0;
    while ((window = window->parentWidget()))
        ++depth;
    return depth;
}

// Windows open now, the active one in front again.
void makeAllAgain()
{
    auto windows = QApplication::topLevelWidgets();
    windows.removeIf([](const QWidget *window) { return !window->isVisible() || !window->windowHandle(); });
    std::sort(windows.begin(), windows.end(), [](const auto *a, const auto *b) { return depthOf(a) < depthOf(b); });
    const auto *active = QApplication::activeWindow();
    // Qt hides and, on Wayland, closes what belongs to a window it releases:
    // untied until all are there again.
    QList<QWindow *> owners;
    for (const auto *window : std::as_const(windows)) {
        owners.append(window->windowHandle()->transientParent());
        window->windowHandle()->setTransientParent(nullptr);
    }
    for (auto *window : std::as_const(windows))
        makeAgain(window);
    for (qsizetype i = 0; i < windows.size(); ++i) {
        windows[i]->windowHandle()->setTransientParent(owners[i]);
        if (!windows[i]->isVisible())
            windows[i]->show();
    }
    if (active) {
        active->windowHandle()->raise();
        active->windowHandle()->requestActivate();
    }
}

void prepare(QWidget *window)
{
    const bool wanted = letsThrough(window);
    // Kvantum sets the same attributes on its menus: they have it already.
    if (wanted == window->property(Prepared).toBool() || (wanted && window->testAttribute(Qt::WA_TranslucentBackground)))
        return;
    window->setProperty(Prepared, wanted);
    window->setAttribute(Qt::WA_TranslucentBackground, wanted);
    window->setAttribute(Qt::WA_NoSystemBackground, wanted);
    if (window->windowHandle() && window->windowHandle()->isVisible())
        QTimer::singleShot(0, qApp, makeAllAgain); // not within the click that switched it
    else
        makeAgain(window);
}

// Backgrounds between a window's own and what is seen on it: a second layer
// of the same colour would hide what the first lets through.
bool isSecondLayer(const QWidget *widget)
{
    const auto *parent = widget->parentWidget();
    // A scrolling page: the area's and its content's.
    if (widget->backgroundRole() == QPalette::Window)
        return qobject_cast<const QScrollArea *>(parent) || (parent && qobject_cast<const QScrollArea *>(parent->parentWidget()));
    if (const auto *titles = qobject_cast<const QHeaderView *>(parent))
        return titles->viewport() == widget && solid(Part::Headings) < 1;
    return false;
}

// The table, list or text box whose ground widget is, or part of it (its
// bars, the corner between them), and which part that is.
std::optional<Part> groundOf(const QWidget *widget, const QWidget **area)
{
    if (widget->backgroundRole() != QPalette::Base)
        return {};
    for (int up = 0; widget && !widget->isWindow() && up < 3; widget = widget->parentWidget(), ++up) {
        *area = widget;
        if (const auto part = contentOf(widget))
            return part == Part::Headings ? std::nullopt : part; // its sections are drawn by the style
    }
    return {};
}

void takeAway(QWidget *widget)
{
    if (!widget->autoFillBackground() || !isPlainWindow(widget->window()))
        return;
    const QWidget *area = nullptr;
    const auto part = groundOf(widget, &area);
    if (part && widget->palette().color(QPalette::Base).alpha() == 0)
        return;
    // One that fills its whole area itself (TableBox) does it for all in it.
    if (part && (area == widget || !(area->autoFillBackground() || area->property(Emptied).toBool())))
        widget->setProperty(Filled, int(*part));
    else if (!part && !isSecondLayer(widget))
        return;
    widget->setAutoFillBackground(false);
    widget->setProperty(Emptied, true);
}

void giveBack(QWidget *widget)
{
    if (!widget->property(Emptied).toBool())
        return;
    widget->setProperty(Emptied, QVariant());
    widget->setProperty(Filled, QVariant());
    widget->setAutoFillBackground(true);
}

// Some themes' list colours are see-through by themselves: solid first.
QColor flat(const QColor &colour, const QColor &behind)
{
    QColor front = colour;
    front.setAlpha(255);
    return mixed(behind, front, colour.alphaF());
}

void paintGround(QWidget *widget, const QRegion &region)
{
    QColor colour;
    QPainter::CompositionMode mode = QPainter::CompositionMode_SourceOver;
    if (const auto part = widget->property(Filled); part.isValid()) {
        colour = through(solidGround(widget), Part(part.toInt()));
    } else if (isPlainWindow(widget) && widget->testAttribute(Qt::WA_TranslucentBackground)) {
        // In place of what the style drew there.
        colour = through(windowColour(widget), partOf(widget));
        mode = QPainter::CompositionMode_Source;
    } else {
        return;
    }
    QPainter painter(widget);
    painter.setCompositionMode(mode);
    for (const auto &place : region)
        painter.fillRect(place, colour);
}

class Watcher final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        const auto type = event->type();
        if ((type != QEvent::Paint && type != QEvent::Polish && type != QEvent::Show) || !object->isWidgetType())
            return false;
        auto *widget = static_cast<QWidget *>(object);
        if (type == QEvent::Paint) {
            if (on())
                paintGround(widget, static_cast<QPaintEvent *>(event)->region());
            return false;
        }
        if (!on())
            return false;
        if (type == QEvent::Polish) {
            if (auto *terminal = qobject_cast<QTermWidget *>(widget))
                terminal->setTerminalOpacity(solid(Part::Terminals));
            if (widget->isWindow())
                prepare(widget);
        }
        takeAway(widget);
        return false;
    }
};

class CardPainter final : public QObject
{
public:
    CardPainter(QWidget *card, const Card &look) : QObject(card), m_look(look) { card->installEventFilter(this); }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() != QEvent::Paint)
            return false;
        auto *widget = static_cast<QWidget *>(object);
        const double chosen = RoundedCorners::radius();
        const double radius = m_look.corners == Corners::Square ? 0 : m_look.corners == Corners::Inside ? qMax(0.0, chosen - 1) : chosen;
        QPainter painter(widget);
        painter.setRenderHint(QPainter::Antialiasing);
        // Edges without round corners: these lie outside.
        const int beyond = int(radius) + 1;
        const auto out = [&](Qt::Edge edge) { return m_look.round & edge ? 0 : beyond; };
        const QRectF area = widget->rect().adjusted(-out(Qt::LeftEdge), -out(Qt::TopEdge), out(Qt::RightEdge), out(Qt::BottomEdge));
        if (m_look.ground != QPalette::NoRole) {
            QPainterPath path;
            path.addRoundedRect(area, radius, radius);
            const QColor colour = widget->palette().color(m_look.ground);
            if (m_look.part)
                fill(painter, widget, path, colour, *m_look.part);
            else
                painter.fillPath(path, flat(colour, windowColour(widget->window())));
        }
        if (m_look.line) {
            painter.setPen(QPen(m_look.line(widget->palette()), 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(area.adjusted(0.5, 0.5, -0.5, -0.5), qMax(0.0, radius - 0.5), qMax(0.0, radius - 0.5));
        }
        // Lines of its style sheet, which Qt has drawn with the background.
        if (widget->testAttribute(Qt::WA_StyleSheetTarget)) {
            QStyleOption option;
            option.initFrom(widget);
            widget->style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, widget);
        }
        return false;
    }

private:
    Card m_look;
};

}

std::optional<Part> contentOf(const QWidget *area)
{
    if (qobject_cast<const QHeaderView *>(area))
        return Part::Headings;
    if (qobject_cast<const QAbstractItemView *>(area))
        return Part::Tables;
    if (qobject_cast<const QTextEdit *>(area) || qobject_cast<const QPlainTextEdit *>(area))
        return Part::Fields;
    return {};
}

const char *keyOf(Part part)
{
    static constexpr const char *keys[Parts] = {"background", "cards", "message_boxes", "buttons", "table_headings", "tables", "text_fields", "terminals", "messages_lists", "menus"};
    return keys[size_t(part)];
}

Transparency fromYaml(const YAML::Node &node)
{
    Transparency result;
    if (!node || !node.IsMap())
        return result;
    result.enabled = node["enabled"].as<bool>(false);
    for (int i = 0; i < Parts; ++i)
        result.level[size_t(i)] = qBound(0, node[keyOf(Part(i))].as<int>(0), Most);
    return result;
}

YAML::Node toYaml(const Transparency &transparency)
{
    YAML::Node node(YAML::NodeType::Map);
    node["enabled"] = transparency.enabled;
    for (int i = 0; i < Parts; ++i)
        node[keyOf(Part(i))] = transparency.level[size_t(i)];
    return node;
}

const Transparency &current()
{
    return chosen;
}

bool on()
{
    static const bool possible = Platform::has(Platform::Feature::SeeThroughWindows);
    return chosen.enabled && possible;
}

double solid(Part part)
{
    // Over a dark window 2 % of something bright is seen clearly already: the
    // first steps are small and grow (10: 0.5 %, 50: 12.5 %, 100: 50 %).
    const double level = double(chosen.of(part)) / Most;
    return on() ? 1 - 0.5 * level * level : 1;
}

QColor through(QColor colour, Part part)
{
    if (on())
        colour.setAlphaF(float(solid(part)));
    return colour;
}

void install()
{
    static auto *watcher = new Watcher(qApp);
    qApp->installEventFilter(watcher);
}

void set(const Transparency &transparency)
{
    chosen = transparency;
    refresh();
}

void refresh()
{
    static bool wasOn = false;
    if (!on() && !wasOn)
        return;
    wasOn = on();
    const auto widgets = QApplication::allWidgets();
    for (auto *widget : widgets) {
        if (auto *terminal = qobject_cast<QTermWidget *>(widget))
            terminal->setTerminalOpacity(solid(Part::Terminals));
        if (widget->isWindow())
            prepare(widget);
        giveBack(widget);
    }
    for (auto *widget : widgets) {
        if (on())
            takeAway(widget);
        widget->update();
    }
}

void fill(QPainter &painter, const QWidget *widget, const QPainterPath &path, const QColor &colour, Part part)
{
    painter.save();
    if (part == Part::Lists) {
        QColor over = colour;
        over.setAlphaF(float(solid(part)));
        painter.fillPath(path, over);
    } else if (on()) {
        const QColor front = flat(colour, windowColour(widget->window()));
        const bool open = widget->window()->testAttribute(Qt::WA_TranslucentBackground);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillPath(path, open ? through(front, part) : front);
    } else {
        painter.fillPath(path, colour);
    }
    painter.restore();
}

void card(QWidget *widget, const Card &look)
{
    if (look.line)
        widget->setContentsMargins(1, 1, 1, 1); // its content beside the line
    new CardPainter(widget, look);
}

QColor solidGround(const QWidget *area)
{
    return flat(area->palette().color(QPalette::Base), windowColour(area->window()));
}

QColor windowColour(const QWidget *window)
{
    constexpr int Side = 9;
    QStyleOption option;
    option.initFrom(window);
    option.rect = QRect(0, 0, Side, Side);
    QImage image(Side, Side, QImage::Format_ARGB32_Premultiplied);
    image.fill(option.palette.color(QPalette::Window));
    QPainter painter(&image);
    QApplication::style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, window);
    painter.end();
    QColor colour = image.pixelColor(Side / 2, Side / 2);
    colour.setAlpha(255);
    return colour;
}

}
