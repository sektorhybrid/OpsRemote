// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "checktitle.h"

#include <QHeaderView>
#include <QIconEngine>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QStyleOptionButton>
#include <QTreeWidget>

namespace {

Qt::CheckState stateOf(const QTreeWidget *list)
{
    int ticked = 0;
    for (int row = 0; row < list->topLevelItemCount(); ++row)
        ticked += list->topLevelItem(row)->checkState(0) == Qt::Checked ? 1 : 0;
    return ticked == 0 ? Qt::Unchecked : ticked == list->topLevelItemCount() ? Qt::Checked : Qt::PartiallyChecked;
}

// Drawn by the style, as the boxes in the lines are.
class Engine final : public QIconEngine
{
public:
    explicit Engine(QTreeWidget *list) : m_list(list) {}
    void paint(QPainter *painter, const QRect &rect, QIcon::Mode, QIcon::State) override
    {
        if (!m_list)
            return;
        QStyleOptionViewItem option;
        option.initFrom(m_list);
        option.rect = rect;
        const auto state = stateOf(m_list);
        option.state &= ~(QStyle::State_HasFocus | QStyle::State_MouseOver);
        option.state |= state == Qt::Checked ? QStyle::State_On : state == Qt::Unchecked ? QStyle::State_Off : QStyle::State_NoChange;
        m_list->style()->drawPrimitive(QStyle::PE_IndicatorItemViewItemCheck, &option, painter, m_list);
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pixmap(size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        paint(&painter, QRect(QPoint(), size), mode, state);
        return pixmap;
    }
    QIconEngine *clone() const override { return new Engine(m_list); }

private:
    QPointer<QTreeWidget> m_list;
};

class CheckTitle final : public QObject
{
public:
    explicit CheckTitle(QTreeWidget *list) : QObject(list), m_list(list)
    {
        list->headerItem()->setIcon(0, QIcon(new Engine(list)));
        list->header()->viewport()->installEventFilter(this);
        // The list's last lines go after its titles when it is deleted.
        const auto show = [titles = QPointer<QWidget>(list->header()->viewport())] {
            if (titles)
                titles->update();
        };
        connect(list, &QTreeWidget::itemChanged, this, show);
        connect(list->model(), &QAbstractItemModel::rowsInserted, this, show);
        connect(list->model(), &QAbstractItemModel::rowsRemoved, this, show);
        connect(list->model(), &QAbstractItemModel::modelReset, this, show);
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        const auto type = event->type();
        if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease && type != QEvent::MouseButtonDblClick)
            return QObject::eventFilter(object, event);
        const auto *mouse = static_cast<QMouseEvent *>(event);
        const auto *titles = m_list->header();
        const int left = titles->sectionViewportPosition(0), x = mouse->position().toPoint().x() - left;
        const int side = titles->style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, titles) + 2 * titles->style()->pixelMetric(QStyle::PM_HeaderMargin, nullptr, titles);
        if (mouse->button() != Qt::LeftButton || x < 0 || x > side) {
            m_pressed = false;
            return false;
        }
        if (type != QEvent::MouseButtonRelease)
            m_pressed = true; // not a click on the title, which sorts
        else if (std::exchange(m_pressed, false)) {
            const auto wanted = stateOf(m_list) == Qt::Checked ? Qt::Unchecked : Qt::Checked;
            for (int row = 0; row < m_list->topLevelItemCount(); ++row)
                m_list->topLevelItem(row)->setCheckState(0, wanted);
        } else {
            return false;
        }
        return true;
    }

private:
    QTreeWidget *m_list;
    bool m_pressed = false;
};

}

void addCheckTitle(QTreeWidget *list)
{
    new CheckTitle(list);
}
