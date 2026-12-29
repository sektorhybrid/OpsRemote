// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "tablebox.h"

#include "picturecolours.h"

#include "accentbutton.h"
#include "roundedcorners.h"
#include "seethrough.h"

#include <QAbstractItemView>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyleOptionHeader>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTableWidget>
#include <QToolTip>
#include <QTreeView>

#include <algorithm>
#include <functional>
#include <utility>

namespace {

constexpr int StripWidth = 16;
constexpr int Corner = 10; // the largest that can be chosen

// The table's first line in sight, then each one below it: its place in the
// viewport.
void eachLine(const QAbstractItemView *table, const std::function<void(const QModelIndex &, const QRect &)> &use)
{
    const int height = table->viewport()->height();
    QModelIndex last;
    for (int y = 0; y < height;) {
        const auto index = table->indexAt(QPoint(0, y));
        if (!index.isValid())
            return;
        const QRect place = table->visualRect(index);
        const auto line = index.siblingAtColumn(0);
        if (line != last)
            use(line, place);
        last = line;
        y = qMax(y, place.bottom()) + 1; // at least one on: grid lines belong to no cell
    }
}

// Paints the selection itself: styles and themes fill it in the full accent
// colour, whatever the palette says.
class PaleSelection final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem plain = option;
        if (plain.state & QStyle::State_Selected) {
            painter->fillRect(plain.rect, mixed(plain.palette.color(QPalette::Base), accentColour(plain.palette), 0.24));
            plain.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus | QStyle::State_MouseOver);
        }
        QStyledItemDelegate::paint(painter, plain, index);
    }

    // A value cut short is shown whole.
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        if (event->type() == QEvent::ToolTip && index.data(Qt::ToolTipRole).toString().isEmpty() && sizeHint(option, index).width() > view->visualRect(index).width()) {
            QToolTip::showText(event->globalPos(), index.data().toString(), view);
            return true;
        }
        return QStyledItemDelegate::helpEvent(event, view, option, index);
    }
};

// Above the vertical bar: the title row, going on to the table's edge.
class TitleEnd final : public QWidget
{
public:
    TitleEnd(QHeaderView *titles, QWidget *parent) : QWidget(parent), m_titles(titles)
    {
        setFixedHeight(titles->sizeHint().height());
        titles->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Resize && m_titles->height() > 0)
            setFixedHeight(m_titles->height());
        return QWidget::eventFilter(object, event);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        QStyleOptionHeader option;
        option.initFrom(m_titles);
        option.rect = rect();
        option.orientation = Qt::Horizontal;
        option.position = QStyleOptionHeader::End;
        option.section = m_titles->count();
        option.state |= QStyle::State_Horizontal | QStyle::State_Raised;
        m_titles->style()->drawControl(QStyle::CE_HeaderSection, &option, &painter, m_titles);
    }

private:
    QHeaderView *m_titles;
};

}

// ---- The strip ----

class TableBox::Strip final : public QWidget
{
public:
    explicit Strip(TableBox *box) : QWidget(box), m_box(box)
    {
        setFixedWidth(StripWidth);
        setMouseTracking(true);
        if (box->m_menus)
            setToolTip(QStringLiteral("Copy or save this line"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor back = palette().color(QPalette::AlternateBase), text = palette().color(QPalette::Text);
        painter.fillRect(QRect(0, 0, 1, height()), mixed(back, text, 0.2));
        if (!m_box->m_menus)
            return;
        painter.setPen(Qt::NoPen);
        eachLine(m_box->m_table, [&](const QModelIndex &line, const QRect &) {
            const QRectF place = m_box->linePlace(line).translated(-pos());
            const bool near = line == m_box->m_near;
            QColor dot = mixed(back, text, near ? 0.95 : 0.5);
            if (near && underMouse()) {
                painter.setBrush(rolloverColour(palette()));
                painter.drawRoundedRect(place.adjusted(1, 1, -1, -1), 4, 4);
            }
            painter.setBrush(dot);
            painter.drawEllipse(place.center(), 1.6, 1.6);
        });
    }
    void mouseMoveEvent(QMouseEvent *event) override { m_box->setNear(lineAt(event->pos())); }
    void leaveEvent(QEvent *) override
    {
        m_box->setNear({});
        update();
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        const auto line = lineAt(event->pos());
        if (!m_box->m_menus || event->button() != Qt::LeftButton || !line.isValid())
            return;
        auto *chosen = m_box->m_table->selectionModel();
        chosen->setCurrentIndex(line, QItemSelectionModel::NoUpdate);
        chosen->select(line, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        emit m_box->lineMenuAsked(m_box->mapToGlobal(m_box->linePlace(line).bottomRight()));
    }
    void wheelEvent(QWheelEvent *event) override { QCoreApplication::sendEvent(m_box->m_table->viewport(), event); }

private:
    QModelIndex lineAt(const QPoint &where) const
    {
        const auto *view = m_box->m_table->viewport();
        const int y = view->mapFrom(m_box, mapToParent(where)).y();
        return y < 0 || y >= view->height() ? QModelIndex() : m_box->m_table->indexAt(QPoint(0, y)).siblingAtColumn(0);
    }

    TableBox *m_box;
};

// ---- The outline ----

// Over the box's edge, with the corners cut round. Masked to the edge, so the
// table's own painting does not repaint it.
class TableBox::Outline final : public QWidget
{
public:
    explicit Outline(QWidget *box) : QWidget(box) { setAttribute(Qt::WA_TransparentForMouseEvents); }

protected:
    void resizeEvent(QResizeEvent *) override
    {
        QRegion edge(rect());
        edge -= rect().adjusted(1, Corner, -1, -Corner);
        edge -= rect().adjusted(Corner, 1, -Corner, -1);
        setMask(edge);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const int corner = qMin(RoundedCorners::radius(), Corner);
        const QColor back = palette().color(QPalette::AlternateBase);
        const QRectF line = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath outside, inside;
        outside.addRect(rect());
        inside.addRoundedRect(line, corner, corner);
        SeeThrough::fill(painter, this, outside - inside, back, SeeThrough::Part::Cards);
        painter.setPen(mixed(back, palette().color(QPalette::Text), 0.28));
        painter.drawPath(inside);
    }
};

// ---- The box ----

TableBox::TableBox(QAbstractItemView *table, Rows rows) : QWidget(table->parentWidget()), m_table(table), m_menus(rows == Rows::Menus)
{
    if (auto *tree = qobject_cast<QTreeView *>(table))
        m_titles = tree->header();
    else if (auto *grid = qobject_cast<QTableView *>(table))
        m_titles = grid->horizontalHeader();
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    m_strip = new Strip(this);
    layout->addWidget(table, 1);
    layout->addWidget(m_strip);
    m_outline = new Outline(this);
    setSizePolicy(table->sizePolicy());
    if (table->minimumHeight() == table->maximumHeight())
        setFixedHeight(table->minimumHeight() + 2);

    // Some styles draw the frame between the rows and the bars; without one,
    // all of them put the bars inside.
    table->setFrameShape(QFrame::NoFrame);
    table->setBackgroundRole(QPalette::Base);
    table->setAutoFillBackground(true);
    // Where both bars meet: plain, without the style's box.
    auto *corner = new QWidget(table);
    corner->setBackgroundRole(QPalette::Base);
    corner->setAutoFillBackground(true);
    table->setCornerWidget(corner);

    table->setItemDelegate(new PaleSelection(table));
    const auto *cells = qobject_cast<QTableWidget *>(table);
    m_reads = !cells || cells->editTriggers() == QAbstractItemView::NoEditTriggers;
    if (m_reads) {
        table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
    }
    table->installEventFilter(this);
    table->viewport()->installEventFilter(this);
    table->viewport()->setMouseTracking(true);
    m_scroll.setInterval(60);
    connect(&m_scroll, &QTimer::timeout, this, [this] {
        const int below = m_mouse.y() - m_table->viewport()->height();
        auto *bar = m_table->verticalScrollBar();
        const int step = m_table->verticalScrollMode() == QAbstractItemView::ScrollPerItem ? 1 : 20;
        if (below >= 0)
            bar->setValue(bar->value() + step);
        else if (m_mouse.y() < 0)
            bar->setValue(bar->value() - step);
        selectTo(m_mouse);
    });

    if (!m_titles)
        return;
    table->addScrollBarWidget(new TitleEnd(m_titles, table), Qt::AlignTop);
    m_titles->installEventFilter(this);
    for (int i = 0; i < m_titles->count(); ++i)
        if (m_titles->sectionResizeMode(i) != QHeaderView::Interactive)
            return;
    // This class gives the last column its width too: the title row's own
    // stretching never goes below the width a column was given.
    m_titles->setStretchLastSection(false);
    for (int i = 0; i < m_titles->count(); ++i)
        m_wishes << m_titles->sectionSize(i);
    m_kept.fill(false, m_wishes.size());
    m_titles->viewport()->installEventFilter(this);
    connect(m_titles, &QHeaderView::sectionResized, this, [this](int column, int before, int now) {
        if (m_fitting || column >= m_wishes.size())
            return;
        if (m_titlesPressed && now > 0) {
            // Dragged: it and those before it stay, so its edge stays under
            // the mouse.
            for (int i = 0; i <= m_titles->visualIndex(column); ++i) {
                const int one = m_titles->logicalIndex(i);
                if (!m_titles->isSectionHidden(one)) {
                    m_wishes[one] = m_titles->sectionSize(one);
                    m_kept[one] = true;
                }
            }
        } else if (before > 0 && now > 0 && !m_kept[column]) {
            m_wishes[column] = now;
        }
        // Also when it was hidden or shown.
        QMetaObject::invokeMethod(this, &TableBox::fitColumns, Qt::QueuedConnection);
    });
}

TableBox *TableBox::of(const QWidget *table)
{
    return qobject_cast<TableBox *>(table->parentWidget());
}

QRect TableBox::menuPlace() const
{
    return {m_strip->x() + 1, m_strip->y(), StripWidth - 1, m_titles && !m_titles->isHidden() ? m_titles->height() : 20};
}

QRect TableBox::linePlace(const QModelIndex &line) const
{
    const QRect place = m_table->visualRect(line);
    const auto *view = m_table->viewport();
    if (place.isEmpty() || place.bottom() < 0 || place.top() >= view->height())
        return {};
    return {m_strip->x() + 1, view->mapTo(this, QPoint(0, place.top())).y(), StripWidth - 1, place.height()};
}

void TableBox::setNear(const QModelIndex &line)
{
    if (m_near == line)
        return;
    m_near = line;
    m_strip->update();
}

void TableBox::resizeEvent(QResizeEvent *)
{
    m_outline->setGeometry(rect());
    m_outline->raise();
    emit moved();
}

bool TableBox::eventFilter(QObject *object, QEvent *event)
{
    const auto type = event->type();
    if (object == m_table) {
        if (type == QEvent::HideToParent)
            hide();
        else if (type == QEvent::ShowToParent)
            show();
        else if (type == QEvent::StyleChange || type == QEvent::FontChange)
            QMetaObject::invokeMethod(this, &TableBox::fitColumns, Qt::QueuedConnection);
    } else if (object == m_titles) {
        if (type == QEvent::Resize)
            emit moved();
    } else if (m_titles && object == m_titles->viewport()) {
        if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick)
            m_titlesPressed = static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton;
        else if (type == QEvent::MouseButtonRelease)
            m_titlesPressed = false;
    } else if (type == QEvent::Paint) {
        m_strip->update(); // other lines, or the same elsewhere
    } else if (type == QEvent::Resize) {
        fitColumns();
    } else if (type == QEvent::Leave) {
        setNear({});
    } else {
        return mouse(event);
    }
    return QWidget::eventFilter(object, event);
}

// ---- Selecting ----

// True: the table does not get it.
bool TableBox::mouse(QEvent *event)
{
    const auto type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonDblClick && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease)
        return false;
    const auto *moved = static_cast<QMouseEvent *>(event);
    const auto index = m_table->indexAt(moved->pos());
    if (type == QEvent::MouseMove) {
        setNear(index.siblingAtColumn(0));
        if (!m_reads || !m_from.isValid() || !(moved->buttons() & Qt::LeftButton))
            return false;
        m_mouse = moved->pos();
        if (m_table->viewport()->rect().contains(m_mouse))
            m_scroll.stop();
        else if (!m_scroll.isActive())
            m_scroll.start();
        selectTo(m_mouse);
        return true;
    }
    if (type == QEvent::MouseButtonRelease) {
        m_scroll.stop();
        m_from = QPersistentModelIndex();
        return std::exchange(m_dragged, false);
    }
    m_from = QPersistentModelIndex();
    m_dragged = false;
    // What is selected stays for the menu that opens; elsewhere the cell.
    if (type == QEvent::MouseButtonPress && moved->button() == Qt::RightButton && index.isValid() && !m_ownRightClick) {
        auto *chosen = m_table->selectionModel();
        if (!chosen->isSelected(index)) {
            chosen->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
            chosen->select(index, QItemSelectionModel::ClearAndSelect);
        }
        return true;
    }
    if (moved->button() != Qt::LeftButton || moved->modifiers() != Qt::NoModifier || !index.isValid() || !m_reads || (m_ownDoubleClick && type == QEvent::MouseButtonDblClick))
        return false;
    if (type == QEvent::MouseButtonPress) {
        m_from = index;
        return false; // the table selects the line
    }
    m_table->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect);
    m_dragged = true; // its release is not for the table
    return true;
}

// The cells from where dragging began to the mouse.
void TableBox::selectTo(const QPoint &where)
{
    const QRect inside = m_table->viewport()->rect();
    const auto to = m_table->indexAt(QPoint(qBound(0, where.x(), inside.right()), qBound(0, where.y(), inside.bottom())));
    // Within the first cell it is still a click.
    if (!m_from.isValid() || !to.isValid() || to.parent() != m_from.parent() || (!m_dragged && to == m_from))
        return;
    m_dragged = true;
    const auto *model = m_table->model();
    const auto rows = std::minmax({m_from.row(), to.row()});
    const auto columns = std::minmax({m_from.column(), to.column()});
    m_table->selectionModel()->select(QItemSelection(model->index(rows.first, columns.first, to.parent()), model->index(rows.second, columns.second, to.parent())),
                                      QItemSelectionModel::ClearAndSelect);
}

// ---- The columns ----

void TableBox::showWhole(const QList<int> &columns)
{
    m_whole = columns;
    QMetaObject::invokeMethod(this, &TableBox::fitColumns, Qt::QueuedConnection);
}

// Each column as wide as it wishes where there is room, the rest to the last
// one. Without room they give way, down to their titles; only then the table
// scrolls sideways.
void TableBox::fitColumns()
{
    if (!m_titles || m_titles->count() != m_wishes.size())
        return;
    QList<int> shown;
    for (int i = 0; i < m_titles->count(); ++i)
        if (const int column = m_titles->logicalIndex(i); !m_titles->isSectionHidden(column))
            shown << column;
    const int room = m_table->viewport()->width();
    if (shown.isEmpty() || room <= 0)
        return;
    // Some styles lay the vertical bar over the last column.
    const auto *bar = m_table->verticalScrollBar()->parentWidget();
    const int under = bar && bar->isVisibleTo(m_table) ? qMax(0, m_table->viewport()->geometry().right() + 1 - bar->x()) : 0;
    QList<int> least, wish;
    int leastSum = 0, wishSum = 0;
    for (const int column : std::as_const(shown)) {
        const int content = m_whole.contains(column) ? m_table->sizeHintForColumn(column) : 0;
        const int title = qMax(m_titles->sectionSizeHint(column), content) + (column == shown.constLast() ? under : 0);
        // Shown whole: as wide as that, the rest is for the others.
        wish << (m_kept[column] ? m_wishes[column] : m_whole.contains(column) ? title : qMax(m_wishes[column], title));
        least << (m_kept[column] ? m_wishes[column] : title);
        wishSum += wish.constLast();
        leastSum += least.constLast();
    }
    const double part = wishSum <= room ? 1 : wishSum == leastSum ? 0 : qMax(0.0, double(room - leastSum) / (wishSum - leastSum));
    m_fitting = true;
    int used = 0;
    for (int i = 0; i < shown.size(); ++i) {
        int width = least[i] + int((wish[i] - least[i]) * part);
        if (i == shown.size() - 1)
            width = qMax(width, room - used);
        used += width;
        m_titles->resizeSection(shown[i], width);
    }
    m_fitting = false;
}
