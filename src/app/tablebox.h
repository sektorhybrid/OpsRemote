// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QList>
#include <QPersistentModelIndex>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QWidget>

class QAbstractItemView;
class QHeaderView;

// The cells of a table in a TableBox. Paints the selection itself: styles and
// themes fill it in the full accent colour, whatever the palette says.
class TableCells : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    // A value cut short is shown whole.
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override;
};

// Around any table (a tree or table view with column titles), the same
// everywhere: one thin outline holds the table and, right of it, a strip with
// a dot beside each line. The strip is not a column. PanelMenu puts the
// whole table's menu above it and opens the menus. A table of settings has
// the strip without them.
//  - The scroll bars are inside the table, the vertical one below the titles.
//  - The columns share the width there is; one the user drags keeps its width.
//  - A click selects the line (Ctrl, Shift: more lines), dragging the cells
//    passed over, a double-click or the right button one cell; a table to type in keeps its own
//    ways. What is selected is pale, its text keeps its colour.
// A width the program gives a column later counts as its wish. Columns that
// size themselves (stretched, by their contents) are left to the table.
// The table is given its columns first, then the box takes its place in the
// layout; hiding the table hides the box.
class TableBox final : public QWidget
{
    Q_OBJECT

public:
    // Rows::Settings: a table that is filled in, not a result: nothing to copy
    // or save, the strip is there but empty.
    enum class Rows { Menus, Settings };
    explicit TableBox(QAbstractItemView *table, Rows rows = Rows::Menus);
    // The box around it, if there is one.
    static TableBox *of(const QWidget *table);

    // A double-click does something of the table's own (opens the line).
    void keepDoubleClick() { m_ownDoubleClick = true; }
    // Its own menu is about the line, which a right-click selects.
    void keepRightClick() { m_ownRightClick = true; }
    bool hasMenus() const { return m_menus; }
    // Columns whose content is never cut: measured again whenever the columns
    // are fitted, in the font and style of that moment (a width measured
    // before the window is shown was too small on Windows, no. 140).
    void showWhole(const QList<int> &columns);
    const QList<int> &wholeColumns() const { return m_whole; }

    // Beside the titles, in the box: the place of the whole table's menu.
    QRect menuPlace() const;
    // A line's dot, in the box; null when the line is out of sight.
    QRect linePlace(const QModelIndex &line) const;

signals:
    void moved(); // menuPlace() is another
    void lineMenuAsked(const QPoint &where); // the line is selected; where: its dot's lower right corner, global

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    class Strip;
    class Outline;

    bool mouse(QEvent *event);
    void selectTo(const QPoint &where);
    void fitColumns();
    void setNear(const QModelIndex &line);

    QAbstractItemView *m_table;
    QHeaderView *m_titles = nullptr;
    Strip *m_strip;
    Outline *m_outline;
    QPersistentModelIndex m_near; // the line under the mouse

    QPersistentModelIndex m_from; // where dragging began
    bool m_dragged = false;
    bool m_menus;
    bool m_reads = true; // not a table to type in
    bool m_ownDoubleClick = false, m_ownRightClick = false;
    QPoint m_mouse;
    QTimer m_scroll; // while dragging outside the table

    QList<int> m_wishes; // the columns' widths where there is room
    QList<bool> m_kept;  // set by the user
    QList<int> m_whole;  // showWhole()
    bool m_fitting = false, m_titlesPressed = false;
};
