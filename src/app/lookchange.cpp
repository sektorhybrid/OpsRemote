// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "lookchange.h"

#include <QApplication>
#include <QEvent>
#include <QPointer>
#include <QWidget>

#include <algorithm>
#include <utility>

namespace {

struct Asked
{
    QPointer<QObject> part;
    const void *id;
    std::function<void()> work;
};

// Sizes that follow from sizes that follow from sizes. What is left after
// these goes on after the events under way.
constexpr int Rounds = 8;

int underWay = 0;
QList<QPointer<QWidget>> held;
QList<Asked> waiting;
void (*forgetMeasured)() = nullptr;
void (*changeEnded)() = nullptr;

void ask(QObject *part, const void *id, const std::function<void()> &work)
{
    const bool known = std::any_of(waiting.cbegin(), waiting.cend(), [&](const Asked &asked) { return asked.part == part && asked.id == id; });
    if (!known)
        waiting.append({part, id, work});
}

void workOff()
{
    for (const auto &asked : std::exchange(waiting, {}))
        if (asked.part)
            asked.work();
}

// Outside a change, or at its end with no window open.
void workOffLater()
{
    QMetaObject::invokeMethod(qApp, [] {
        if (underWay == 0)
            workOff(); // else the change under way does it
    }, Qt::QueuedConnection);
}

void forget()
{
    if (forgetMeasured)
        forgetMeasured();
}

void settle()
{
    for (int round = 0; round < Rounds; ++round) {
        // Qt tells the windows about new colours and a new font only when it
        // comes to it: until then they have the old ones (no. 240).
        QCoreApplication::sendPostedEvents(nullptr, QEvent::ApplicationPaletteChange);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::ApplicationFontChange);
        // Every place, and those that follow from it.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        if (waiting.isEmpty())
            break;
        forget();
        workOff();
    }
    forget();
}

class Follower final : public QObject
{
public:
    Follower(QWidget *part, const char *what) : QObject(part)
    {
        setObjectName(QLatin1String(what));
        part->installEventFilter(this);
    }
    std::function<void()> size;

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::StyleChange || event->type() == QEvent::FontChange)
            LookChange::whenSettled(this, this, [this] { size(); });
        return false;
    }
};

}

LookChange::LookChange()
{
    if (underWay++ > 0)
        return;
    for (auto *window : QApplication::topLevelWidgets()) {
        if (window->isVisible() && window->updatesEnabled()) {
            window->setUpdatesEnabled(false);
            held << window;
        }
    }
}

LookChange::~LookChange()
{
    if (underWay > 1) {
        --underWay;
        return;
    }
    // At the start no window is open yet: the first one is laid out as usual.
    if (!held.isEmpty())
        settle();
    underWay = 0;
    if (!waiting.isEmpty())
        workOffLater();
    for (const auto &window : std::exchange(held, {}))
        if (window)
            window->setUpdatesEnabled(true);
    if (changeEnded)
        changeEnded();
}

void LookChange::whenSettled(QObject *part, const void *id, const std::function<void()> &work)
{
    const bool first = waiting.isEmpty();
    ask(part, id, work);
    if (underWay == 0 && first)
        workOffLater();
}

void LookChange::follow(QWidget *part, const char *what, const std::function<void()> &size)
{
    Follower *follower = nullptr;
    for (auto *child : part->children())
        if (auto *known = dynamic_cast<Follower *>(child); known && known->objectName() == QLatin1String(what))
            follower = known;
    if (!follower)
        follower = new Follower(part, what);
    follower->size = size;
    size();
}

void LookChange::setForget(void (*forget)())
{
    forgetMeasured = forget;
}

void LookChange::setEnded(void (*ended)())
{
    changeEnded = ended;
}
