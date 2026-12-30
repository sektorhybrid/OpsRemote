// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "windowfit.h"

#include <QApplication>
#include <QDateTime>
#include <QDialog>
#include <QEvent>
#include <QFrame>
#include <QMainWindow>
#include <QResizeEvent>
#include <QScreen>
#include <QRegularExpression>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>
#include <QTabWidget>
#include <QWidget>

namespace WindowFit {

namespace {

constexpr char FittedProperty[] = "opsremoteWindowFitted";
// Until when a new window is kept in the middle.
constexpr char SettledProperty[] = "opsremoteWindowSettled";
constexpr qint64 SettleMs = 1000;

// Space the window manager adds around a window that is not shown yet
// (a title bar above, thin borders): its real frame once it has one.
QMargins frameMargins(const QWidget *window)
{
    const QRect frame = window->frameGeometry();
    const QRect inner = window->geometry();
    if (frame != inner)
        return {inner.left() - frame.left(), inner.top() - frame.top(), frame.right() - inner.right(),
                frame.bottom() - inner.bottom()};
    return window->windowFlags().testFlag(Qt::FramelessWindowHint) ? QMargins() : QMargins(8, 32, 8, 8);
}

// X11: the window manager adds the frame once the window shows; until then
// move() places the content, and the frame came out a title bar too high.
bool frameUnknown(const QWidget *window)
{
    return window->frameGeometry() == window->geometry();
}

// The window a new one opens over: the one it belongs to, else the one in
// front, else any main window; none while OpsRemote shows nothing yet.
QWidget *windowBehind(const QWidget *window)
{
    const auto usable = [window](const QWidget *other) {
        return other && other != window && other->isVisible() && !other->isMinimized();
    };
    if (auto *parent = window->parentWidget(); parent && usable(parent->window()))
        return parent->window();
    if (auto *active = QApplication::activeWindow(); usable(active))
        return active;
    for (auto *top : QApplication::topLevelWidgets())
        if (qobject_cast<QMainWindow *>(top) && usable(top))
            return top;
    return nullptr;
}

// Whether window has only just opened: its size and place may still change.
bool settling(const QWidget *window)
{
    const QVariant settled = window->property(SettledProperty);
    return settled.isValid() && QDateTime::currentMSecsSinceEpoch() < settled.toLongLong();
}

// The screen window belongs on: a new one's is that of the window behind it,
// whatever it says itself before it has its place (the first screen).
QScreen *screenOf(const QWidget *window)
{
    const QWidget *behind = settling(window) ? windowBehind(window) : nullptr;
    return behind ? behind->screen() : window->screen();
}

// As wide as its title with the icon and buttons beside it (no. 171), but
// never more than half the screen.
int titleWidth(const QWidget *window, const QScreen *screen)
{
    constexpr int IconAndButtons = 170;
    QFont font = window->font();
    font.setBold(true); // as some systems write it
    return qMin(QFontMetrics(font).horizontalAdvance(window->windowTitle()) + IconAndButtons, freeArea(screen).width() / 2);
}

// natural: the size the content asks for (the window was not sized by
// hand or by saved settings), else its current size; both within the room.
void fit(QWidget *window, bool natural)
{
    const QScreen *screen = screenOf(window);
    if (!screen)
        return;
    const QRect available = freeArea(screen);
    const QMargins margins = frameMargins(window);
    const QSize room(available.width() - margins.left() - margins.right(),
                     available.height() - margins.top() - margins.bottom());
    if (room.width() < 100 || room.height() < 100)
        return;

    QSize size = natural ? window->sizeHint().expandedTo(window->minimumSizeHint()) : window->size();
    if (window->windowType() != Qt::Sheet)
        size.setWidth(qMax(size.width(), qMin(titleWidth(window, screen), window->maximumWidth())));
    size = size.boundedTo(room).expandedTo(window->minimumSize());
    if (size != window->size())
        window->resize(size);
    if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_WINDOW_FIT") > 0) {
        const QSize smallest = window->minimumSize().expandedTo(window->minimumSizeHint());
        qInfo("Window fit: \"%s\" (%s) %dx%d, smallest %dx%d, screen room %dx%d%s",
              qUtf8Printable(window->windowTitle()), window->metaObject()->className(), size.width(),
              size.height(), smallest.width(), smallest.height(), room.width(), room.height(),
              smallest.width() > room.width() || smallest.height() > room.height() ? "  TOO BIG" : "");
        // Which tab pages set that size.
        for (const auto *tabs : window->findChildren<QTabWidget *>()) {
            for (int i = 0; i < tabs->count(); ++i) {
                const QSize page = tabs->widget(i)->minimumSizeHint();
                const QSize hint = tabs->widget(i)->sizeHint();
                qInfo("Window fit:   tab \"%s\" %s smallest %dx%d, asks %dx%d", qUtf8Printable(tabs->tabText(i)),
                      tabs->widget(i)->metaObject()->className(), page.width(), page.height(), hint.width(),
                      hint.height());
            }
        }
    }

    // Onto the screen: the title bar first, so it can always be dragged.
    QPoint position = window->pos();
    const int widest = size.width() + margins.left() + margins.right();
    const int tallest = size.height() + margins.top() + margins.bottom();
    position.setX(qBound(available.left(), position.x(), available.right() + 1 - qMin(widest, available.width())));
    position.setY(qBound(available.top(), position.y(), available.bottom() + 1 - qMin(tallest, available.height())));
    if (position != window->pos())
        window->move(position);
}

// Into the middle of the window behind it, or of the screen; all of it within
// the free area. (Wayland: the desktop alone decides, move() does nothing.)
void centre(QWidget *window)
{
    const QScreen *screen = screenOf(window);
    if (!screen || window->isMaximized() || window->isFullScreen())
        return;
    const QRect available = freeArea(screen);
    const QWidget *behind = windowBehind(window);
    const QMargins margins = frameMargins(window);
    const QSize frame = window->size().grownBy(margins);
    QRect place(QPoint(), frame);
    place.moveCenter(behind ? behind->frameGeometry().center() : available.center());
    QPoint position(
        qBound(available.left(), place.left(), available.right() + 1 - qMin(frame.width(), available.width())),
        qBound(available.top(), place.top(), available.bottom() + 1 - qMin(frame.height(), available.height())));
    if (frameUnknown(window))
        position += QPoint(margins.left(), margins.top());
    window->move(position);
}

// Asks for its page's whole size (QScrollArea's own hint stops at about 24
// lines), and is content with a few lines when its window can't give more.
class FitScrollArea final : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;

    QSize sizeHint() const override
    {
        if (!widget())
            return QScrollArea::sizeHint();
        const int frame = 2 * frameWidth();
        QSize hint = widget()->sizeHint();
        // Wrapped text needs more lines at the width it really gets; a
        // scroll area doesn't pass that on to its window by itself.
        if (widget()->hasHeightForWidth()) {
            const int width = viewport()->width() > 50 ? viewport()->width() : hint.width();
            hint.setHeight(qMax(hint.height(), widget()->heightForWidth(width)));
        }
        return hint + QSize(frame, frame);
    }

    QSize minimumSizeHint() const override
    {
        if (!widget())
            return QScrollArea::minimumSizeHint();
        const QSize page = widget()->minimumSizeHint();
        const int frame = 2 * frameWidth();
        if (insideScrollArea())
            return page + QSize(frame, frame);
        // As wide as the page (it scrolls up and down, not sideways), with
        // room for the scroll bar; a few lines tall.
        const int bar = style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, this);
        return {page.width() + bar + frame, qMin(page.height(), 6 * fontMetrics().height()) + frame};
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // The page's layout changed (a row appeared): its size reaches the
        // window only through this scroll area's own hints.
        if (watched == widget() && event->type() == QEvent::LayoutRequest)
            updateGeometry();
        return QScrollArea::eventFilter(watched, event);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QScrollArea::resizeEvent(event);
        // Another width: another height for wrapped text (sizeHint).
        if (widget() && widget()->hasHeightForWidth() && event->oldSize().width() != event->size().width())
            updateGeometry();
    }

private:
    bool insideScrollArea() const
    {
        for (const QWidget *parent = parentWidget(); parent; parent = parent->parentWidget()) {
            if (qobject_cast<const QAbstractScrollArea *>(parent))
                return true;
            if (parent->isWindow())
                break;
        }
        return false;
    }
};

class Watcher final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Resize && object->isWidgetType())
            keepCentred(static_cast<QWidget *>(object));
        if (event->type() != QEvent::Show || !object->isWidgetType())
            return false;
        auto *widget = static_cast<QWidget *>(object);
        // Windows of their own only: not menus, tooltips or drop-down lists,
        // and the main window, which restores the size the user left it at
        // (QWidget::restoreGeometry keeps it on the available screen).
        if (!widget->isWindow() || widget->property(FittedProperty).toBool())
            return false;
        const Qt::WindowType type = widget->windowType();
        if (type != Qt::Window && type != Qt::Dialog && type != Qt::Sheet)
            return false;
        if (qobject_cast<QMainWindow *>(widget))
            return false;
        widget->setProperty(FittedProperty, true);
        // A window without a place of its own counts as being at 0,0 until the
        // system gives it one: fit() then moved it below macOS's menu bar, into
        // the corner, and there it stayed (2026-12-27).
        const bool placed = widget->testAttribute(Qt::WA_Moved) || type == Qt::Sheet;
        if (!placed)
            widget->setProperty(SettledProperty, QDateTime::currentMSecsSinceEpoch() + SettleMs);
        // Qt sized it itself unless it was resized before showing.
        fit(widget, !widget->testAttribute(Qt::WA_Resized));
        if (!placed)
            centre(widget);
        return false;
    }

private:
    // Some windows get their final size just after they open (Preferences, New
    // Session; macOS even moves the latter aside while it grows as tall as the
    // screen). After that moment a window stays where it is.
    static void keepCentred(QWidget *widget)
    {
        if (widget->isWindow() && settling(widget))
            centre(widget);
    }
};

} // namespace

// OPSREMOTE_TEST_FREE_AREA=1088x729 stands for a small desktop on a test
// machine with a larger one (its Dock showing); 1366x743+0+25 also for a menu
// bar or taskbar at the top or left.
QRect freeArea(const QScreen *screen)
{
    QRect area = screen->availableGeometry();
    static const QStringList test = qEnvironmentVariable("OPSREMOTE_TEST_FREE_AREA")
                                        .split(QRegularExpression(QStringLiteral("[x+]")));
    if (test.size() == 4)
        area.translate(test[2].toInt(), test[3].toInt());
    if (test.size() >= 2)
        area.setSize(QSize(test[0].toInt(), test[1].toInt()).boundedTo(area.size()));
    return area;
}

void install()
{
    static auto *watcher = new Watcher(qApp);
    qApp->installEventFilter(watcher);
}

void adjustSize(QWidget *window)
{
    fit(window, true);
}

void grow(QWidget *window)
{
    if (!window->isVisible() || window->isMaximized() || window->isFullScreen())
        return;
    const QScreen *screen = screenOf(window);
    if (!screen)
        return;
    const QMargins margins = frameMargins(window);
    const QSize room = freeArea(screen).size() - QSize(margins.left() + margins.right(),
                                                                   margins.top() + margins.bottom());
    const QSize wanted = window->size().expandedTo(window->sizeHint()).boundedTo(room);
    if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_WINDOW_FIT") > 0)
        qInfo("Window fit: \"%s\" grows from %dx%d to %dx%d", qUtf8Printable(window->windowTitle()),
              window->width(), window->height(), wanted.width(), wanted.height());
    if (wanted != window->size()) {
        window->resize(wanted);
        fit(window, false); // moved back onto the screen if it grew past it
    }
}

int tallest(const QWidget *window)
{
    const QScreen *screen = screenOf(window);
    if (!screen)
        return QWIDGETSIZE_MAX;
    const QMargins margins = frameMargins(window);
    return freeArea(screen).height() - margins.top() - margins.bottom();
}

void setHeight(QWidget *window, int height)
{
    window->resize(window->width(), qMin(height, tallest(window)));
    fit(window, false); // moved back onto the screen if it grew past it
}

QScrollArea *scrollablePage(QWidget *page)
{
    auto *scroll = new FitScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(page);
    return scroll;
}

QWidget *scrollingContent(QWidget *widget)
{
    auto *layout = new QVBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *content = new QWidget;
    layout->addWidget(scrollablePage(content));
    return content;
}

int indexOfPage(const QTabWidget *tabs, const QWidget *page)
{
    for (int i = 0; i < tabs->count(); ++i) {
        const QWidget *tab = tabs->widget(i);
        if (tab == page)
            return i;
        if (const auto *scroll = qobject_cast<const QScrollArea *>(tab); scroll && scroll->widget() == page)
            return i;
    }
    return -1;
}

} // namespace WindowFit
