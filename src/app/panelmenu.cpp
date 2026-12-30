// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "panelmenu.h"

#include "accentbutton.h"
#include "csv.h"
#include "filedialogs.h"
#include "growthlimits.h"
#include "lineicons.h"
#include "preferences.h"
#include "roundedcorners.h"
#include "tablebox.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QEvent>
#include <QHeaderView>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QSet>
#include <QScrollBar>
#include <QTableView>
#include <QTreeView>

#include <yaml-cpp/yaml.h>

namespace {

constexpr int Gap = 3;

// On a text box that shows only the start of its text: all of it.
constexpr char WholeText[] = "wholeText";

// A menu with the corners of the panels (Preferences → Appearance → Corners),
// whatever the style draws for menus.
void shape(QMenu *menu)
{
    const int radius = RoundedCorners::radius();
    // Some themes have see-through colours: not under a menu.
    QColor back = QApplication::palette().color(QPalette::Window);
    back.setAlpha(255);
    menu->setWindowFlags(menu->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    menu->setAttribute(Qt::WA_TranslucentBackground);
    menu->setStyleSheet(QStringLiteral("QMenu { background: %3; color: palette(window-text); border: 1px solid palette(mid); border-radius: %1px; padding: 4px; }"
                                       "QMenu::item { background: transparent; border-radius: %2px; padding: 4px 22px 4px 12px; }"
                                       "QMenu::item:selected:enabled { background: palette(highlight); color: palette(highlighted-text); }"
                                       "QMenu::item:disabled { color: palette(placeholder-text); }"
                                       "QMenu::separator { height: 1px; background: rgba(128, 128, 128, 90); margin: 4px 8px; }")
                            .arg(radius).arg(qMin(radius, 6)).arg(back.name()));
}

const QHeaderView *titles(const QAbstractScrollArea *box)
{
    const QHeaderView *header = nullptr;
    if (const auto *tree = qobject_cast<const QTreeView *>(box))
        header = tree->header();
    else if (const auto *table = qobject_cast<const QTableView *>(box))
        header = table->horizontalHeader();
    return header && !header->isHidden() ? header : nullptr;
}

// A tick box or a drop-down list: nothing to copy.
bool isChoice(const QAbstractItemView *view, const QModelIndex &index)
{
    const auto *widget = view->indexWidget(index);
    return qobject_cast<const QComboBox *>(widget) || qobject_cast<const QCheckBox *>(widget)
           || (index.data().toString().isEmpty() && index.data(Qt::CheckStateRole).isValid());
}

bool choicesOnly(const QAbstractItemView *view, int column)
{
    bool any = false;
    for (int row = 0; row < view->model()->rowCount(); ++row) {
        const auto index = view->model()->index(row, column);
        if (isChoice(view, index))
            any = true;
        else if (!index.data().toString().isEmpty())
            return false;
    }
    return any;
}

// levels: null for the lines that are selected. above: what the line above says.
void addRows(const QAbstractItemView *view, const QModelIndex &parent, const QList<int> &columns, const PanelMenu::Levels *levels, const QStringList &above, bool whole, QList<QStringList> &rows)
{
    const auto *model = view->model();
    const auto *tree = qobject_cast<const QTreeView *>(view);
    const auto *table = qobject_cast<const QTableView *>(view);
    for (int row = 0; row < model->rowCount(parent); ++row) {
        if ((tree && tree->isRowHidden(row, parent)) || (table && table->isRowHidden(row)))
            continue;
        QStringList cells;
        bool selected = false;
        for (const int column : columns) {
            const auto index = model->index(row, column, parent);
            const bool one = view->selectionModel()->isSelected(index);
            selected = selected || one;
            const QVariant all = whole ? index.data(PanelMenu::WholeRole) : QVariant();
            cells << (one || levels ? (all.isValid() ? all : index.data()).toString() : QString());
        }
        const auto line = model->index(row, 0, parent);
        const bool below = model->rowCount(line) > 0 && (!levels || levels->collapsed || !tree || tree->isExpanded(line));
        if (levels && levels->repeat)
            for (int i = 0; i < cells.size() && i < above.size(); ++i)
                if (cells[i].isEmpty())
                    cells[i] = above[i];
        if (levels ? !(below && levels->repeat) : selected)
            rows << cells;
        if (below)
            addRows(view, line, columns, levels, cells, whole, rows);
    }
}

bool hasLevels(const QAbstractItemView *view)
{
    if (!qobject_cast<const QTreeView *>(view) || !view->model())
        return false;
    for (int row = 0; row < view->model()->rowCount(); ++row)
        if (view->model()->rowCount(view->model()->index(row, 0)) > 0)
            return true;
    return false;
}

// Stays open when one of its entries is ticked: something is chosen next.
class Menu final : public QMenu
{
public:
    using QMenu::QMenu;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!tick(actionAt(event->position().toPoint())))
            QMenu::mouseReleaseEvent(event);
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        const bool chosen = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space;
        if (!chosen || !tick(activeAction()))
            QMenu::keyPressEvent(event);
    }

private:
    static bool tick(QAction *action)
    {
        if (!action || !action->isCheckable() || !action->isEnabled())
            return false;
        action->trigger();
        return true;
    }
};

}

PanelMenu::PanelMenu(QAbstractScrollArea *box, const std::function<QStringList()> &name) : QAbstractButton(box), m_box(box), m_table(TableBox::of(box)), m_name(name)
{
    setObjectName(QStringLiteral("panelMenu"));
    setToolTip(QStringLiteral("Copy or save (also with a right-click in the box)"));
    setAccessibleName(QStringLiteral("Copy or save"));
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::ArrowCursor);
    resize(sizeHint());
    // A box with a menu of its own keeps it for the right-click.
    if (box->contextMenuPolicy() != Qt::CustomContextMenu) {
        box->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(box, &QWidget::customContextMenuRequested, this, [this](const QPoint &where) { open(m_box->viewport()->mapToGlobal(where)); });
    }
    connect(this, &QAbstractButton::clicked, this, [this] { open({}); });
    if (m_table) {
        setParent(m_table);
        setVisible(m_name != nullptr);
        if (auto *header = const_cast<QHeaderView *>(titles(box))) {
            header->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(header, &QWidget::customContextMenuRequested, this, [this, header](const QPoint &where) {
                openTitle(header->logicalIndexAt(where), header->viewport()->mapToGlobal(where));
            });
        }
        connect(m_table, &TableBox::moved, this, &PanelMenu::place);
        connect(m_table, &TableBox::lineMenuAsked, this, &PanelMenu::openLine);
    }
    box->installEventFilter(this);
    box->viewport()->installEventFilter(this); // moves with the scroll bars
    box->verticalScrollBar()->parentWidget()->installEventFilter(this); // some styles lay the bar over the viewport
    place();
}

PanelMenu::Levels PanelMenu::Levels::load()
{
    Levels levels;
    const auto node = loadPreferencesSection("lists");
    try {
        if (node["include_collapsed_rows"])
            levels.collapsed = node["include_collapsed_rows"].as<bool>();
        if (node["repeat_names"])
            levels.repeat = node["repeat_names"].as<bool>();
    } catch (const YAML::Exception &) {
        // What is not understood takes its default.
    }
    return levels;
}

void PanelMenu::Levels::save(const Levels &levels)
{
    auto node = loadPreferencesSection("lists");
    node["include_collapsed_rows"] = levels.collapsed;
    node["repeat_names"] = levels.repeat;
    savePreferencesSection("lists", node);
}

QList<QStringList> PanelMenu::rows(const QAbstractScrollArea *box, bool selectedOnly, bool withTitles, bool whole)
{
    const auto *view = qobject_cast<const QAbstractItemView *>(box);
    if (!view || !view->model())
        return {};
    const auto *header = titles(box);
    QSet<int> chosen;
    if (selectedOnly)
        for (const auto &range : view->selectionModel()->selection())
            for (int column = range.left(); column <= range.right(); ++column)
                chosen << column;
    QList<int> columns;
    QStringList names;
    for (int column = 0; column < view->model()->columnCount(); ++column) {
        if ((header && header->isSectionHidden(column)) || (selectedOnly && !chosen.contains(column)) || choicesOnly(view, column))
            continue;
        columns << column;
        names << view->model()->headerData(column, Qt::Horizontal).toString();
    }
    QList<QStringList> rows;
    const Levels levels = Levels::load();
    addRows(view, {}, columns, selectedOnly ? nullptr : &levels, {}, whole, rows);
    if (header && withTitles && !rows.isEmpty())
        rows.prepend(names);
    return rows;
}

QString PanelMenu::text(const QAbstractScrollArea *box, bool selectedOnly)
{
    if (const auto *edit = qobject_cast<const QPlainTextEdit *>(box)) {
        if (selectedOnly)
            return edit->textCursor().selectedText().replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
        const QVariant whole = edit->property(WholeText);
        return whole.isValid() ? whole.value<std::function<QString()>>()() : edit->toPlainText();
    }
    QStringList lines;
    for (const auto &row : rows(box, selectedOnly, !selectedOnly))
        lines << row.join(QLatin1Char('\t'));
    return lines.join(QLatin1Char('\n'));
}

// Of one line, in letters: laid out in about 30 ms.
static constexpr qsizetype MaximumLine = 128 * 1024;

QString PanelMenu::showStart(QPlainTextEdit *edit, const QString &whole)
{
    return showStart(edit, Start{whole, {}, {}, Limits::load().textLines});
}

QString PanelMenu::showStart(QPlainTextEdit *edit, const Start &start)
{
    const QString whole = start.text;
    const qsizetype most = Limits::bytes(1024 * 1024);
    const int lines = start.lines;
    QString shown;
    qsizetype end = whole.size();
    if (lines > 0) {
        qsizetype at = -1;
        for (int line = 0; line < lines && (line == 0 || at >= 0); ++line)
            at = whole.indexOf(QLatin1Char('\n'), at + 1);
        if (at >= 0 && at + 1 < whole.size()) {
            end = at;
            shown = QStringLiteral("the first %1 lines").arg(Limits::number(lines));
        }
    }
    if (end > most) {
        end = most;
        shown = most >= 1024 * 1024 ? QStringLiteral("the first 1 MB") : QStringLiteral("the first %1 letters").arg(Limits::number(most));
    }
    // Qt lays out a line as a whole, again with every change of the box's width:
    // a line of 1 MB held up the window for 0.3 to 0.9 s (2026-12-28), lines of
    // 10,000 letters for 6 ms. Up to within the first line that is too long.
    for (qsizetype first = 0; first < end;) {
        const qsizetype next = whole.indexOf(QLatin1Char('\n'), first);
        const qsizetype stop = next < 0 ? end : qMin(next, end);
        if (stop - first > MaximumLine) {
            end = first + MaximumLine;
            shown = QStringLiteral("the first %1 KB").arg(Limits::number(end / 1024));
            break;
        }
        first = stop + 1;
    }
    if (!shown.isEmpty() && end > 0 && whole.at(end - 1).isHighSurrogate())
        --end; // not within a letter
    // A log's limit keeps the last lines; here the first ones count.
    edit->setMaximumBlockCount(0);
    edit->setPlainText(shown.isEmpty() ? whole : start.note.isEmpty() ? whole.left(end) : whole.left(end) + start.note.arg(shown));
    const std::function<QString()> all = start.all ? start.all : [whole] { return whole; };
    edit->setProperty(WholeText, shown.isEmpty() ? QVariant() : QVariant::fromValue(all));
    // Whatever else is written into the box later stands for itself.
    if (!shown.isEmpty())
        QObject::connect(edit, &QPlainTextEdit::textChanged, edit, [edit] { edit->setProperty(WholeText, QVariant()); }, Qt::SingleShotConnection);
    return shown;
}

void PanelMenu::open(const QPoint &where)
{
    if (!m_name) {
        if (text(m_box, true).isEmpty())
            return;
        auto *menu = newMenu();
        menu->addAction(QStringLiteral("Copy"), this, [this] { copy(true); });
        menu->popup(where);
        return;
    }
    // A text to write in keeps its own entries: Undo, Cut, Paste…
    auto *edit = qobject_cast<QPlainTextEdit *>(m_box);
    const bool writes = edit && !edit->isReadOnly();
    auto *menu = newMenu();
    const bool table = qobject_cast<QAbstractItemView *>(m_box) != nullptr;
    if (writes) {
        auto *own = edit->createStandardContextMenu();
        own->setParent(menu, own->windowFlags());
        for (auto *entry : own->actions()) {
            entry->setIcon({});
            menu->addAction(entry);
        }
        menu->addSeparator();
    } else if (table && !where.isNull() && !text(m_box, true).isEmpty()) {
        addSelected(menu, QStringLiteral("Selected"));
        menu->addSeparator();
    } else {
        menu->addAction(QStringLiteral("Copy Selected"), this, [this] { copy(true); })->setEnabled(!text(m_box, true).isEmpty());
    }
    const bool any = !text(m_box).isEmpty();
    menu->addAction(QStringLiteral("Copy All"), this, [this] { copy(false); })->setEnabled(any);
    if (table)
        menu->addAction(QStringLiteral("Copy as CSV"), this, [this] {
            QApplication::clipboard()->setText(Csv::text(rows(m_box, false, true, true)));
            emit said(QStringLiteral("Copied as CSV"), {}, true);
        })->setEnabled(any);
    menu->addSeparator();
    menu->addAction(QStringLiteral("Save…"), this, [this] {
        if (m_save)
            m_save();
        else
            save(text(m_box).toUtf8() + '\n', QStringLiteral("txt"), QStringLiteral("Text files (*.txt);;All files (*)"));
    })->setEnabled(any);
    if (table)
        menu->addAction(QStringLiteral("Save as CSV…"), this, [this] {
            save(Csv::file(rows(m_box, false, true, true)), QStringLiteral("csv"), QStringLiteral("CSV files (*.csv)"));
        })->setEnabled(any);
    if (table) {
        const bool any = hasLevels(static_cast<QAbstractItemView *>(m_box));
        const Levels now = Levels::load();
        menu->addSeparator();
        const auto choice = [&](const QString &name, bool on, bool Levels::*which) {
            auto *entry = menu->addAction(name);
            entry->setCheckable(true);
            entry->setChecked(on);
            entry->setEnabled(any);
            entry->setToolTip(any ? QString() : QStringLiteral("This list has no levels."));
            connect(entry, &QAction::toggled, this, [which](bool on) {
                auto levels = Levels::load();
                levels.*which = on;
                Levels::save(levels);
            });
        };
        choice(QStringLiteral("Include Collapsed Rows"), now.collapsed, &Levels::collapsed);
        choice(QStringLiteral("Repeat Names on Every Row"), now.repeat, &Levels::repeat);
        menu->setToolTipsVisible(true);
    }
    // From the handle: under it, its right edge at the handle's.
    menu->popup(where.isNull() ? mapToGlobal(QPoint(width() - menu->sizeHint().width(), height())) : where);
}

// The line whose dot was clicked is the only one selected.
void PanelMenu::openLine(const QPoint &where)
{
    auto *menu = newMenu();
    addSelected(menu, QStringLiteral("This Line"));
    menu->popup(where - QPoint(menu->sizeHint().width(), 0));
}

void PanelMenu::openTitle(int column, const QPoint &where)
{
    const auto *view = qobject_cast<QAbstractItemView *>(m_box);
    if (column < 0 || view->model()->rowCount() == 0 || choicesOnly(view, column))
        return;
    auto *menu = newMenu();
    menu->addAction(QStringLiteral("Copy This Column"), this, [this, view, column] {
        QList<QStringList> cells;
        const Levels levels{true, false}; // as on the screen
        addRows(view, {}, {column}, &levels, {}, false, cells);
        QStringList lines;
        for (const auto &row : std::as_const(cells))
            lines << row.constFirst();
        QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
        emit said(QStringLiteral("Copied"), {}, true);
    });
    menu->popup(where);
}

QMenu *PanelMenu::newMenu()
{
    auto *menu = new Menu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    shape(menu);
    return menu;
}

void PanelMenu::addSelected(QMenu *menu, const QString &what)
{
    menu->addAction(QStringLiteral("Copy %1").arg(what), this, [this] { copy(true); });
    menu->addAction(QStringLiteral("Copy %1 as CSV").arg(what), this, [this] {
        QApplication::clipboard()->setText(Csv::text(rows(m_box, true, false, true)));
        emit said(QStringLiteral("Copied as CSV"), {}, true);
    });
    menu->addAction(QStringLiteral("Save %1…").arg(what), this, [this] {
        save(text(m_box, true).toUtf8() + '\n', QStringLiteral("txt"), QStringLiteral("Text files (*.txt);;All files (*)"));
    });
    // A file for a spreadsheet says what its columns are.
    menu->addAction(QStringLiteral("Save %1 as CSV…").arg(what), this, [this] {
        save(Csv::file(rows(m_box, true, true, true)), QStringLiteral("csv"), QStringLiteral("CSV files (*.csv)"));
    });
}

void PanelMenu::copy(bool selectedOnly)
{
    QApplication::clipboard()->setText(text(m_box, selectedOnly));
    emit said(QStringLiteral("Copied"), {}, true);
}

// content: as it was when chosen, a running tool goes on.
void PanelMenu::save(const QByteArray &content, const QString &ending, const QString &filter)
{
    const QString path = FileDialogs::saveFileName(window(), QStringLiteral("Save"), FileDialogs::proposedName(m_name(), ending), filter);
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(content) >= 0 && file.commit())
        emit said(QStringLiteral("Saved"), path, true);
    else
        failed(QStringLiteral("%1: %2").arg(path, file.errorString()));
}

void PanelMenu::failed(const QString &detail)
{
    if (isSignalConnected(QMetaMethod::fromSignal(&PanelMenu::said)))
        emit said(QStringLiteral("Could not be saved"), detail, false);
    else // no window shows it
        QMessageBox::warning(window(), QStringLiteral("Save"), QStringLiteral("Could not be saved.\n%1").arg(detail));
}

// ---- The handle ----

QSize PanelMenu::sizeHint() const
{
    return {20, 18};
}

void PanelMenu::place()
{
    if (m_table) {
        setGeometry(m_table->menuPlace());
        raise();
        return;
    }
    const QRect inside = m_box->viewport()->geometry();
    int right = inside.right();
    if (const auto *bar = m_box->verticalScrollBar()->parentWidget(); bar->isVisibleTo(m_box))
        right = qMin(right, bar->geometry().left() - 1);
    move(right - width() - Gap, inside.top() + Gap);
    raise();
}

void PanelMenu::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const bool on = underMouse() || isDown();
    const int corner = qMin(RoundedCorners::radius(), height() / 2);
    const QColor text = palette().color(QPalette::ButtonText);
    if (m_table) {
        if (on) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(rolloverColour(palette()));
            painter.drawRoundedRect(QRectF(rect()).adjusted(1, 2, -1, -2), 4, 4);
        }
        paintLineIcon(&painter, QRectF(rect()).adjusted(1.5, 0, -1.5, 0), LineIcon::Save, text);
        return;
    }
    // The icon stays readable where the button itself is nearly see-through.
    painter.setOpacity(on ? 0.75 : m_near ? 0.4 : 0.2);
    painter.setPen(on ? palette().color(QPalette::Highlight) : text);
    painter.setBrush(palette().color(QPalette::Button));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), corner, corner);
    painter.setOpacity(on ? 1 : m_near ? 0.8 : 0.55);
    paintLineIcon(&painter, QRectF(rect()).adjusted(3, 3, -3, -3), LineIcon::Save, text);
}

void PanelMenu::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    update();
}

void PanelMenu::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    update();
}

bool PanelMenu::eventFilter(QObject *object, QEvent *event)
{
    // Ctrl+C: all that is selected, not only the cell with the focus.
    if (object == m_box && event->type() == QEvent::KeyPress && qobject_cast<QAbstractItemView *>(m_box)
        && static_cast<QKeyEvent *>(event)->matches(QKeySequence::Copy)) {
        if (!text(m_box, true).isEmpty())
            copy(true);
        return true;
    }
    if (object == m_box && (event->type() == QEvent::Enter || event->type() == QEvent::Leave)) {
        m_near = event->type() == QEvent::Enter;
        update();
    } else if (event->type() == QEvent::Resize || event->type() == QEvent::Move || event->type() == QEvent::Show || event->type() == QEvent::Hide || event->type() == QEvent::LayoutRequest) {
        place();
    }
    return QAbstractButton::eventFilter(object, event);
}
