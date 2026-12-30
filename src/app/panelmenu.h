// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QAbstractButton>

#include <functional>

class QAbstractScrollArea;
class QMenu;
class QPlainTextEdit;
class TableBox;

// The menu of one box (a table, a list, a text): Copy Selected, Copy All,
// Save…, and for tables both as CSV too. A small handle floats in the box's
// top right corner and takes no room: faint, clearer with the mouse over the
// box. A table in a TableBox has it beside its titles, and a menu for each of
// its lines. A click on the handle opens the menu, and so does a right-click
// in the box. In a table the title row has "Copy This Column", and Ctrl+C
// copies what is selected. A table of settings (TableBox) has Copy only, with
// the right button, and no handle.
class PanelMenu final : public QAbstractButton
{
    Q_OBJECT

public:
    // name: the parts of the file name Save… proposes (FileDialogs::proposedName).
    // None: nothing is saved, a table of settings.
    explicit PanelMenu(QAbstractScrollArea *box, const std::function<QStringList()> &name = {});

    // Of a cell that shows only a part of its text: all of it, for CSV.
    static constexpr int WholeRole = 0x4f50;

    // Instead of saving the box's text.
    void setSave(const std::function<void()> &save) { m_save = save; }
    QAbstractScrollArea *box() const { return m_box; }
    // Selected cells only: the columns that have one, empty where none is.
    // Tick boxes and drop-down lists are left out. whole: with WholeRole.
    static QList<QStringList> rows(const QAbstractScrollArea *box, bool selectedOnly, bool titles, bool whole = false);
    // How all of a list with levels is copied and saved (the menu's last two
    // entries, remembered in settings.yaml, lists).
    struct Levels
    {
        bool collapsed = true; // also the lines below a closed one
        // The line above is not written; what it says stands in each of the
        // lines below it, where they say nothing themselves. Otherwise as on
        // the screen, with empty cells.
        bool repeat = true;

        static Levels load();
        static void save(const Levels &levels);
    };
    // The rows, tabs between the cells, the column titles first (not with
    // selectedOnly); or the text.
    static QString text(const QAbstractScrollArea *box, bool selectedOnly = false);
    // Shows whole, or of a long text the start (1 MB, 128 KB of a single line,
    // and the lines of Preferences → Tools → Limits): more would hold up the window. text(), Copy
    // All and Save… still give all of it. Returns what is shown ("the first
    // 1 MB"), empty when it is everything.
    static QString showStart(QPlainTextEdit *edit, const QString &whole);
    // For more than that. Of a text too large to be made only for being shown,
    // text is its start, at least 1 MB, and all makes the rest when asked for.
    struct Start
    {
        QString text;
        std::function<QString()> all; // none: text is all of it
        QString note;                 // below the start, %1: what is shown
        int lines = 0;                // at most; 0: any number
    };
    static QString showStart(QPlainTextEdit *edit, const Start &start);

    QSize sizeHint() const override;

signals:
    // What was done, for the window's status.
    void said(const QString &headline, const QString &detail, bool good);

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void open(const QPoint &where); // null: at the handle
    void openLine(const QPoint &where);
    void openTitle(int column, const QPoint &where);
    void addSelected(QMenu *menu, const QString &what); // copy and save them, as text and as CSV
    QMenu *newMenu();
    void copy(bool selectedOnly);
    void save(const QByteArray &content, const QString &ending, const QString &filter);
    void failed(const QString &detail);
    void place();

    QAbstractScrollArea *m_box;
    TableBox *m_table; // around the box, or null
    std::function<QStringList()> m_name;
    std::function<void()> m_save;
    bool m_near = false; // the mouse is over the box
};
