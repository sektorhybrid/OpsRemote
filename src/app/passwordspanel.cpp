// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "passwordspanel.h"

#include "accentbutton.h"
#include "csv.h"
#include "filedialogs.h"
#include "lineicons.h"
#include "panelmenu.h"
#include "passworddialogs.h"
#include "picturecolours.h"
#include "readable.h"
#include "secretcopy.h"
#include "statusline.h"
#include "tablebox.h"

#include "appdirs.h"
#include "lookchange.h"

#include <QApplication>
#include <QComboBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

enum Column { NameColumn, KindColumn, UserColumn, PlacesColumn, PasswordColumn };
enum Role { KeyRole = Qt::UserRole, PlaceRole, SignRole, PlacesRole };
enum class Sign { None, Same, Different };

constexpr int IdleMilliseconds = 5 * 60 * 1000;
constexpr int ActionWidth = 18;
constexpr int SignWidth = 22;

QString shownKey(const QString &key, int place)
{
    return QString::number(place) + QLatin1Char('|') + key;
}

QString nothing()
{
    return QString(QChar(0x2013));
}

// The lock in the middle of the empty page.
class LockPicture final : public QWidget
{
public:
    explicit LockPicture(QWidget *parent) : QWidget(parent) { setFixedSize(38, 38); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const QColor base = palette().color(QPalette::Base);
        paintLineIcon(&painter, rect(), LineIcon::Lock, Readable::quieter(palette().color(QPalette::Text), base, 0.6, Readable::Hints));
    }
};

// In the place of the list, on the same ground and with the same edge.
class LockedPlace final : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor base = palette().color(QPalette::Base);
        painter.setPen(mixed(base, palette().color(QPalette::Text), 0.28));
        painter.setBrush(base);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    }
};

}

// ---- The cells ----

// The places with their sign, and the password with what can be done with it.
// The item's own text is always ********, so that no copy or export of the
// list has a password, shown or not.
class PasswordsPanel::Cells final : public TableCells
{
public:
    Cells(PasswordsPanel *panel, QObject *parent) : TableCells(parent), m_panel(panel) {}

    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        TableCells::initStyleOption(option, index);
        option->text.clear(); // drawn below
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        TableCells::paint(painter, option, index);
        if (!m_panel->isOpen())
            return;
        const QColor base = option.palette.color(QPalette::Base);
        const QColor ground = option.state & QStyle::State_Selected ? mixed(base, accentColour(option.palette), 0.24) : base;
        const QColor text = option.palette.color(QPalette::Active, QPalette::Text);
        const QColor grey = Readable::quieter(text, ground, 0.65, Readable::Texts);
        const int margin = option.widget->style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, option.widget) + 1;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        QRect place = option.rect.adjusted(margin, 0, -margin, 0);
        const auto target = m_panel->targetOf(index);
        if (index.column() == PlacesColumn) {
            const auto sign = Sign(index.data(SignRole).toInt());
            if (sign != Sign::None)
                paintSign(painter, QRectF(place.left(), place.top() + (place.height() - 16) / 2.0, 16, 16), sign);
            place.setLeft(place.left() + SignWidth);
            painter->setPen(target.place < 0 ? grey : text);
            painter->drawText(place, Qt::AlignLeft | Qt::AlignVCenter, option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, place.width()));
            painter->restore();
            return;
        }
        int first = option.rect.right();
        for (int i = 0; i < Actions; ++i) {
            const auto action = Action(i);
            if (!m_panel->offers(index, action))
                continue;
            const QRect box = m_panel->actionPlace(option.rect, target, action);
            first = qMin(first, box.left());
            const bool on = m_panel->enabled(target, action);
            if (on && m_panel->m_hot == action && m_panel->m_hotLine == index) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(rolloverColour(option.palette));
                painter->drawRoundedRect(QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
            }
            static constexpr LineIcon icons[] = {LineIcon::Show, LineIcon::Copy, LineIcon::CopyTo, LineIcon::Edit, LineIcon::Delete};
            const auto icon = action == Action::Show && m_panel->isShown(target) ? LineIcon::Hide : icons[i];
            const double side = 14;
            paintLineIcon(painter, QRectF(QRectF(box).center() - QPointF(side / 2, side / 2), QSizeF(side, side)), icon,
                          on ? Readable::quieter(text, ground, 0.8, Readable::Texts) : mixed(ground, text, 0.25));
        }
        place.setRight(first - 4);
        painter->setPen(text);
        QString shown = index.data().toString();
        if (target.place >= 0) {
            const bool open = m_panel->isShown(target);
            shown = open ? m_panel->m_list->find(target.key)->passwords.value(target.place).simplified() : hiddenPassword();
            if (open)
                painter->setFont(shownFont(option));
        }
        painter->drawText(place, Qt::AlignLeft | Qt::AlignVCenter, painter->fontMetrics().elidedText(shown, Qt::ElideRight, place.width()));
        painter->restore();
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        if (event->type() != QEvent::ToolTip || index.column() != PasswordColumn)
            return TableCells::helpEvent(event, view, option, index);
        const auto target = m_panel->targetOf(index);
        const auto action = m_panel->actionAt(index, event->pos());
        QString tip;
        if (action != Action::None)
            tip = m_panel->tip(target, action);
        else if (target.place >= 0 && m_panel->isShown(target)) // one cut short, whole
            tip = m_panel->m_list->find(target.key)->passwords.value(target.place).toHtmlEscaped();
        QToolTip::showText(event->globalPos(), tip, view);
        return true;
    }

private:
    static QFont shownFont(const QStyleOptionViewItem &option)
    {
        QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        font.setPointSizeF(option.font.pointSizeF());
        return font;
    }

    static void paintSign(QPainter *painter, const QRectF &place, Sign sign)
    {
        const QColor full = sign == Sign::Same ? QColor(0x1e, 0x7b, 0x34) : QColor(0xb8, 0x5c, 0x00);
        painter->setPen(Qt::NoPen);
        painter->setBrush(full);
        painter->drawEllipse(place);
        painter->setPen(QPen(Qt::white, 1.5, Qt::SolidLine, Qt::RoundCap));
        const QPointF middle = place.center();
        painter->drawLine(middle + QPointF(-3, -1.7), middle + QPointF(3, -1.7));
        painter->drawLine(middle + QPointF(-3, 1.7), middle + QPointF(3, 1.7));
        if (sign == Sign::Different)
            painter->drawLine(middle + QPointF(-1.8, 4), middle + QPointF(1.8, -4));
    }

    PasswordsPanel *m_panel;
};

// ---- The page ----

PasswordsPanel::PasswordsPanel(PasswordSources sources, QWidget *parent) : QWidget(parent), m_sources(std::move(sources))
{
    setObjectName(QStringLiteral("passwordsPanel"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    auto *top = new QHBoxLayout;
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(QStringLiteral("Search"));
    m_search->setClearButtonEnabled(true);
    m_filter = new QComboBox(this);
    m_filter->addItems({QStringLiteral("All entries"), QStringLiteral("With a password"), QStringLiteral("Without a password"), QStringLiteral("Different passwords")});
    m_filter->setAccessibleName(QStringLiteral("Which entries"));
    top->addWidget(m_search, 1);
    top->addWidget(m_filter);
    layout->addLayout(top);

    m_stack = new QStackedWidget(this);
    m_stack->setMinimumHeight(250);
    auto *locked = new LockedPlace(m_stack);
    auto *lockedLayout = new QVBoxLayout(locked);
    lockedLayout->setSpacing(8);
    m_lockedTitle = new QLabel(QStringLiteral("Your saved passwords"), locked);
    QFont title = m_lockedTitle->font();
    title.setPointSizeF(title.pointSizeF() * 1.25);
    title.setBold(true);
    m_lockedTitle->setFont(title);
    m_lockedText = new QLabel(locked);
    m_lockedText->setForegroundRole(QPalette::PlaceholderText);
    m_unlock = new QPushButton(locked);
    lockedLayout->addStretch();
    for (auto *widget : std::initializer_list<QWidget *>{new LockPicture(locked), m_lockedTitle, m_lockedText, m_unlock})
        lockedLayout->addWidget(widget, 0, Qt::AlignHCenter);
    lockedLayout->addStretch();
    m_stack->addWidget(locked);

    m_tree = new QTreeWidget(m_stack);
    m_tree->setObjectName(QStringLiteral("passwordsTree"));
    m_tree->setAccessibleName(QStringLiteral("Saved passwords"));
    m_tree->setHeaderLabels({QStringLiteral("Name"), QStringLiteral("Kind"), QStringLiteral("User"), QStringLiteral("Kept in"), QStringLiteral("Password")});
    m_tree->setUniformRowHeights(true);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    // Wide enough for the longest place in every theme; the name gives the room.
    // A little more: the box shares out what is there.
    const auto widthOf = [this](std::initializer_list<QString> texts, int beside) {
        int width = 0;
        for (const auto &text : texts)
            width = qMax(width, m_tree->fontMetrics().horizontalAdvance(text));
        return (width + beside + 2 * (m_tree->style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, m_tree) + 1) + 4) * 21 / 20;
    };
    const int placeWidth = widthOf({QStringLiteral("Vault"), QStringLiteral("System"), QStringLiteral("2 places")}, SignWidth);
    const int kindWidth = widthOf({QStringLiteral("SSH tunnel"), QStringLiteral("Kubernetes")}, 0);
    for (const auto &[column, width] : {std::pair{NameColumn, 367 - placeWidth - kindWidth}, std::pair{KindColumn, kindWidth}, std::pair{UserColumn, 72}, std::pair{PlacesColumn, placeWidth}, std::pair{PasswordColumn, 220}})
        m_tree->setColumnWidth(column, width); // size: a first wish, TableBox fits the columns
    auto *box = new TableBox(m_tree);
    box->keepDoubleClick(); // opens the line
    box->keepRightClick();
    m_tree->setItemDelegateForColumn(PlacesColumn, new Cells(this, m_tree));
    m_tree->setItemDelegateForColumn(PasswordColumn, new Cells(this, m_tree));
    m_tree->viewport()->installEventFilter(this); // before the box's own
    m_stack->addWidget(box);
    new PanelMenu(m_tree, [] { return QStringList{QStringLiteral("passwords")}; });
    layout->addWidget(m_stack, 1);

    m_state = new StatusLine(this);
    layout->addWidget(m_state);
    auto *below = new QHBoxLayout;
    m_merge = new QPushButton(QStringLiteral("Merge Different…"), this);
    m_copyMissing = new QPushButton(QStringLiteral("Copy Missing…"), this);
    m_showAll = new QPushButton(QStringLiteral("Show All"), this);
    // Its other text is shorter: nothing beside it moves.
    LookChange::follow(m_showAll, "width", [this] {
        QPushButton longest(QStringLiteral("Show All"));
        longest.setFont(m_showAll->font());
        m_showAll->setMinimumWidth(longest.sizeHint().width());
    });
    m_export = new QPushButton(QStringLiteral("Export All"), this);
    auto *exports = new QMenu(m_export);
    exports->addAction(QStringLiteral("With Passwords…"), this, [this] { exportAll(true); });
    exports->addAction(QStringLiteral("Without Passwords…"), this, [this] { exportAll(false); });
    m_export->setMenu(exports);
    below->addWidget(m_merge);
    below->addWidget(m_copyMissing);
    below->addStretch();
    below->addWidget(m_showAll);
    below->addWidget(m_export);
    layout->addLayout(below);

    connect(m_unlock, &QPushButton::clicked, this, &PasswordsPanel::unlock);
    connect(m_search, &QLineEdit::textChanged, this, &PasswordsPanel::filter);
    connect(m_filter, &QComboBox::currentIndexChanged, this, &PasswordsPanel::filter);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &PasswordsPanel::openMenu);
    connect(m_tree, &QTreeWidget::itemExpanded, this, [this](const QTreeWidgetItem *item) { m_expanded.insert(item->data(0, KeyRole).toString()); });
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [this](const QTreeWidgetItem *item) { m_expanded.remove(item->data(0, KeyRole).toString()); });
    connect(m_merge, &QPushButton::clicked, this, &PasswordsPanel::merge);
    connect(m_copyMissing, &QPushButton::clicked, this, &PasswordsPanel::copyMissing);
    connect(m_showAll, &QPushButton::clicked, this, &PasswordsPanel::showAll);
    m_watch.setInterval(500);
    connect(&m_watch, &QTimer::timeout, this, [this] {
        if (!m_sources.vaultOpen() || m_used.hasExpired(IdleMilliseconds))
            lock();
    });
    m_said.setSingleShot(true);
    connect(&m_said, &QTimer::timeout, this, &PasswordsPanel::updateBelow);
    updateLocked();
}

PasswordsPanel::~PasswordsPanel()
{
    qApp->removeEventFilter(this);
}

void PasswordsPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!isOpen())
        updateLocked(); // a vault may be there by now
}

void PasswordsPanel::unlock()
{
    if (isOpen() || !m_sources.ask(window()))
        return;
    m_list = std::make_unique<PasswordList>(m_sources.places());
    load();
    m_used.start();
    m_watch.start();
    // Every window of the page, and Preferences closing.
    qApp->installEventFilter(this);
    updateLocked();
}

void PasswordsPanel::lock()
{
    if (!isOpen())
        return;
    m_watch.stop();
    m_said.stop();
    qApp->removeEventFilter(this);
    // Their answers are not used any more: run() sees that the page is locked.
    const auto dialogs = m_dialogs;
    for (auto *dialog : dialogs)
        dialog->reject();
    m_tree->clear();
    m_shown.clear();
    m_expanded.clear();
    m_allShown = false;
    m_list.reset();
    updateLocked();
}

void PasswordsPanel::updateLocked()
{
    const bool open = isOpen();
    const bool vault = m_sources.vaultExists();
    m_lockedText->setText(vault ? QStringLiteral("Enter the master password to see and manage them.")
                                : QStringLiteral("Create a vault with a master password to see and manage them."));
    m_unlock->setText(vault ? QStringLiteral("Unlock…") : QStringLiteral("Create Vault…"));
    m_stack->setCurrentIndex(open ? 1 : 0);
    for (QWidget *each : std::initializer_list<QWidget *>{m_search, m_filter, m_showAll, m_export})
        each->setEnabled(open);
    updateBelow();
}

void PasswordsPanel::load()
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_list->load(m_sources.known(), m_sources.describe);
    QApplication::restoreOverrideCursor();
    for (const auto &key : m_list->different())
        m_expanded.insert(key);
    fill();
}

void PasswordsPanel::fill()
{
    const int scrolled = m_tree->verticalScrollBar()->value();
    const auto expanded = m_expanded; // filling closes the lines
    m_tree->clear();
    m_hotLine = QPersistentModelIndex();
    const QColor base = m_tree->palette().color(QPalette::Base);
    const QBrush grey(Readable::quieter(m_tree->palette().color(QPalette::Text), base, 0.65, Readable::Texts));
    for (const auto &entry : m_list->entries()) {
        QStringList places;
        for (auto at = entry.passwords.cbegin(); at != entry.passwords.cend(); ++at)
            places << m_list->places()[at.key()].name;
        const bool none = places.isEmpty();
        // Their names are on the lines below it.
        const QString overview = none ? nothing() : places.size() == 1 ? places.constFirst() : QStringLiteral("%1 places").arg(places.size());
        auto *item = new QTreeWidgetItem(m_tree, {entry.what.name, entry.what.kind, entry.what.user,
                                                  overview, none ? nothing() : QString()});
        if (entry.what.deleted) {
            item->setForeground(NameColumn, grey);
            item->setToolTip(NameColumn, QStringLiteral("%1\nFrom a deleted session").arg(entry.what.name));
        }
        for (int column = 0; column < m_tree->columnCount(); ++column) {
            item->setData(column, KeyRole, entry.what.key);
            item->setData(column, PlaceRole, -1);
        }
        item->setData(PlacesColumn, PlacesRole, places.join(QLatin1Char(' ')));
        item->setData(PlacesColumn, SignRole, int(places.size() < 2 ? Sign::None : entry.differs() ? Sign::Different : Sign::Same));
        if (places.size() > 1)
            item->setToolTip(PlacesColumn, (entry.differs() ? QStringLiteral("Different passwords: %1") : QStringLiteral("The same password: %1")).arg(places.join(QStringLiteral(", "))));
        for (auto at = entry.passwords.cbegin(); at != entry.passwords.cend(); ++at) {
            auto *child = new QTreeWidgetItem(item, {QString(), QString(), QString(), m_list->places()[at.key()].name, QStringLiteral("********")});
            for (int column = 0; column < m_tree->columnCount(); ++column) {
                child->setData(column, KeyRole, entry.what.key);
                child->setData(column, PlaceRole, at.key());
            }
        }
    }
    m_expanded = expanded;
    for (int row = 0; row < m_tree->topLevelItemCount(); ++row) {
        auto *item = m_tree->topLevelItem(row);
        item->setExpanded(expanded.contains(item->data(0, KeyRole).toString()));
    }
    filter();
    m_tree->verticalScrollBar()->setValue(scrolled);
    updateBelow();
}

void PasswordsPanel::filter()
{
    if (!isOpen())
        return;
    const auto words = m_search->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const int which = m_filter->currentIndex();
    for (int row = 0; row < m_tree->topLevelItemCount(); ++row) {
        auto *item = m_tree->topLevelItem(row);
        const auto &entry = m_list->entries()[row];
        bool match = which == 0 || (which == 1 && !entry.passwords.isEmpty()) || (which == 2 && entry.passwords.isEmpty()) || (which == 3 && entry.differs());
        const QString text = item->text(NameColumn) + QLatin1Char(' ') + item->text(KindColumn) + QLatin1Char(' ') + item->text(UserColumn) + QLatin1Char(' ') + item->data(PlacesColumn, PlacesRole).toString();
        for (const auto &word : words)
            match = match && text.contains(word, Qt::CaseInsensitive);
        item->setHidden(!match);
    }
}

void PasswordsPanel::updateBelow()
{
    if (!isOpen()) {
        m_merge->setEnabled(false);
        m_copyMissing->setEnabled(false);
        m_showAll->setText(QStringLiteral("Show All"));
        m_state->clearStatus();
        return;
    }
    const auto different = m_list->different().size();
    QSet<QString> missing;
    for (const auto &change : m_list->missing(-1, -1))
        missing.insert(change.key);
    m_merge->setEnabled(different > 0);
    m_copyMissing->setEnabled(!missing.isEmpty());
    m_showAll->setText(m_allShown ? QStringLiteral("Hide All") : QStringLiteral("Show All"));
    if (m_said.isActive())
        return;
    QStringList problems;
    int usable = 0;
    for (int place = 0; place < m_list->places().size(); ++place) {
        if (m_list->usable(place))
            ++usable;
        else
            problems << QStringLiteral("%1 cannot be read: %2").arg(m_list->places()[place].name, m_list->problem(place));
    }
    if (!problems.isEmpty()) {
        m_state->setStatus(problems.join(QLatin1Char(' ')), true);
        return;
    }
    if (usable < 2 || (different == 0 && missing.isEmpty())) {
        m_state->setStatus(usable < 2 ? QString() : QStringLiteral("The places have the same passwords."));
        return;
    }
    QStringList parts;
    if (different > 0)
        parts << (different == 1 ? QStringLiteral("1 name differs") : QStringLiteral("%1 names differ").arg(different));
    if (!missing.isEmpty())
        parts << (missing.size() == 1 ? QStringLiteral("1 is missing somewhere") : QStringLiteral("%1 are missing somewhere").arg(missing.size()));
    m_state->setStatus(QStringLiteral("Make the places the same: %1.").arg(parts.join(QStringLiteral(", "))));
}

// For a moment, in the place of the line about the places.
void PasswordsPanel::say(const QString &text, bool problem)
{
    m_state->setStatus(text, problem);
    m_said.start(problem ? 12000 : 5000);
}

// ---- One password ----

QString PasswordsPanel::nameOf(const QString &key) const
{
    const auto *entry = m_list ? m_list->find(key) : nullptr;
    return entry ? entry->what.name : QString();
}

PasswordsPanel::Target PasswordsPanel::targetOf(const QModelIndex &index) const
{
    return {index.data(KeyRole).toString(), index.data(PlaceRole).toInt()};
}

bool PasswordsPanel::offers(const QModelIndex &index, Action action) const
{
    if (!isOpen() || !index.isValid() || index.column() != PasswordColumn)
        return false;
    const auto target = targetOf(index);
    const auto *entry = m_list->find(target.key);
    if (!entry)
        return false;
    return target.place >= 0 || (action == Action::Change && entry->passwords.isEmpty());
}

QList<int> PasswordsPanel::otherPlaces(const Target &target) const
{
    QList<int> places;
    const auto *entry = m_list->find(target.key);
    if (entry && target.place >= 0)
        for (int place = 0; place < m_list->places().size(); ++place)
            if (place != target.place && m_list->usable(place) && entry->passwords.value(place) != entry->passwords.value(target.place))
                places << place;
    return places;
}

bool PasswordsPanel::enabled(const Target &target, Action action) const
{
    return action != Action::CopyTo || !otherPlaces(target).isEmpty();
}

bool PasswordsPanel::isShown(const Target &target) const
{
    return m_allShown != m_shown.contains(shownKey(target.key, target.place));
}

QString PasswordsPanel::tip(const Target &target, Action action) const
{
    switch (action) {
    case Action::Show:
        return isShown(target) ? QStringLiteral("Hide the password") : QStringLiteral("Show the password");
    case Action::Copy:
        return QStringLiteral("Copy the password");
    case Action::CopyTo: {
        const auto places = otherPlaces(target);
        if (places.isEmpty())
            return m_list->places().size() < 2 ? QStringLiteral("There is no other place to copy to") : QStringLiteral("The other places have this password");
        return places.size() == 1 ? QStringLiteral("Copy to %1").arg(m_list->places()[places.constFirst()].inText) : QStringLiteral("Copy to another place");
    }
    case Action::Change:
        return target.place < 0 ? QStringLiteral("Set a password") : QStringLiteral("Change the password");
    case Action::Delete:
        return QStringLiteral("Delete the password");
    case Action::None:
        break;
    }
    return {};
}

// The pencil of a line without a password stands alone: in the bin's place.
QRect PasswordsPanel::actionPlace(const QRect &cell, const Target &target, Action action) const
{
    if (target.place < 0)
        action = Action::Delete;
    return QRect(cell.right() - 2 - (Actions - int(action)) * ActionWidth, cell.top() + (cell.height() - 20) / 2, ActionWidth, 20);
}

PasswordsPanel::Action PasswordsPanel::actionAt(const QModelIndex &index, const QPoint &where) const
{
    const QRect cell = m_tree->visualRect(index);
    for (int i = 0; i < Actions; ++i)
        if (offers(index, Action(i)) && actionPlace(cell, targetOf(index), Action(i)).contains(where))
            return Action(i);
    return Action::None;
}

bool PasswordsPanel::eventFilter(QObject *object, QEvent *event)
{
    const auto type = event->type();
    if (object == m_tree->viewport()) {
        if (type == QEvent::MouseMove || type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick || type == QEvent::MouseButtonRelease) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            const QPoint where = mouse->position().toPoint();
            const auto index = m_tree->indexAt(where);
            const auto action = actionAt(index, where);
            if (action != m_hot || m_hotLine != index) {
                m_hot = action;
                m_hotLine = index;
                m_tree->viewport()->update();
            }
            if (mouse->button() == Qt::LeftButton) {
                if (type == QEvent::MouseButtonRelease) {
                    const auto pressed = std::exchange(m_pressed, Action::None);
                    if (pressed != Action::None) {
                        if (pressed == action && enabled(targetOf(index), action))
                            // After this event: the list may be filled again.
                            QTimer::singleShot(0, this, [this, target = targetOf(index), action, at = m_tree->viewport()->mapToGlobal(actionPlace(m_tree->visualRect(index), targetOf(index), action).bottomLeft())] { act(target, action, at); });
                        return true;
                    }
                } else if (action != Action::None) {
                    m_pressed = action; // the line is not selected
                    return true;
                }
            }
        } else if (type == QEvent::Leave) {
            m_hot = Action::None;
            m_hotLine = QPersistentModelIndex();
            m_tree->viewport()->update();
        }
    }
    if (!isOpen())
        return false;
    // Anybody using Preferences or a window of this page.
    if (type == QEvent::MouseMove || type == QEvent::MouseButtonPress || type == QEvent::KeyPress || type == QEvent::Wheel) {
        if (const auto *widget = qobject_cast<QWidget *>(object); widget && (widget->window() == window() || m_dialogs.contains(widget->window())))
            m_used.restart();
    } else if (object == window() && type == QEvent::Hide && !event->spontaneous()) {
        lock();
    }
    return false;
}

void PasswordsPanel::act(const Target &target, Action action, const QPoint &where)
{
    if (!isOpen() || !m_list->find(target.key))
        return;
    switch (action) {
    case Action::Show: {
        const auto key = shownKey(target.key, target.place);
        if (!m_shown.remove(key))
            m_shown.insert(key);
        m_tree->viewport()->update();
        break;
    }
    case Action::Copy:
        say(SecretCopy::copy(m_list->find(target.key)->passwords.value(target.place)));
        break;
    case Action::CopyTo: {
        const auto places = otherPlaces(target);
        if (places.size() == 1) {
            copyTo(target, places.constFirst());
        } else if (!places.isEmpty()) {
            auto *menu = new QMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            for (const int place : places)
                menu->addAction(m_list->places()[place].name, this, [this, target, place] { copyTo(target, place); });
            menu->popup(where);
        }
        break;
    }
    case Action::Change:
        change(target);
        break;
    case Action::Delete:
        remove(target);
        break;
    case Action::None:
        break;
    }
}

bool PasswordsPanel::run(QDialog *dialog)
{
    m_dialogs.append(dialog);
    const int answer = dialog->exec();
    m_dialogs.removeAll(dialog);
    m_used.restart();
    if (const auto *box = qobject_cast<QMessageBox *>(dialog))
        return isOpen() && box->clickedButton() && box->buttonRole(box->clickedButton()) == QMessageBox::DestructiveRole;
    return isOpen() && answer == QDialog::Accepted;
}

void PasswordsPanel::copyTo(const Target &target, int place)
{
    if (!isOpen())
        return;
    const auto *entry = m_list->find(target.key);
    if (!entry || !entry->passwords.contains(target.place))
        return;
    if (entry->passwords.contains(place)) {
        QMessageBox question(QMessageBox::Question, QStringLiteral("Copy Password"),
                             QStringLiteral("Replace the password of %1 in %2 with the one in %3?").arg(entry->what.name, m_list->places()[place].inText, m_list->places()[target.place].inText),
                             QMessageBox::Cancel, window());
        question.addButton(QStringLiteral("Replace"), QMessageBox::DestructiveRole);
        if (!run(&question))
            return;
    }
    applied({{target.key, target.place, place}}, QStringLiteral("Copy Password"), QStringLiteral("Copied to %1.").arg(m_list->places()[place].inText));
}

void PasswordsPanel::change(const Target &target)
{
    const auto *entry = m_list->find(target.key);
    if (!entry)
        return;
    const auto places = target.place >= 0 ? QList<int>{target.place} : m_sources.newPlaces(target.key);
    QStringList names;
    for (const int place : places)
        names << m_list->places()[place].inText;
    const QString before = entry->passwords.value(target.place);
    const bool lines = target.key.startsWith(QStringLiteral("kube:")); // a whole kubeconfig
    EditPasswordDialog dialog(target.place < 0 ? QStringLiteral("Set Password") : QStringLiteral("Change Password"),
                              QStringLiteral("%1 of %2, kept in %3:").arg(lines ? QStringLiteral("Kubeconfig") : QStringLiteral("New password"), entry->what.name, names.join(QStringLiteral(" and "))),
                              before, lines, window());
    if (!run(&dialog))
        return;
    QString password = dialog.password(), error;
    bool good = true;
    for (const int place : places)
        good = good && m_list->set(target.key, place, password, &error);
    password.fill(QChar(0));
    m_sources.changed(target.key, !m_list->find(target.key)->passwords.isEmpty());
    if (target.place < 0)
        m_expanded.insert(target.key);
    fill();
    if (good)
        say(QStringLiteral("Saved."));
    else
        say(error, true);
}

void PasswordsPanel::remove(const Target &target)
{
    const auto &place = m_list->places()[target.place];
    QMessageBox question(QMessageBox::Warning, QStringLiteral("Delete Password"),
                         QStringLiteral("Delete the password of %1 in %2?").arg(nameOf(target.key), place.inText), QMessageBox::Cancel, window());
    question.addButton(QStringLiteral("Delete"), QMessageBox::DestructiveRole);
    if (!run(&question))
        return;
    QString error;
    const bool good = m_list->remove(target.key, target.place, &error);
    const auto *left = m_list->find(target.key);
    m_sources.changed(target.key, left && !left->passwords.isEmpty());
    m_shown.remove(shownKey(target.key, target.place));
    fill();
    if (good)
        say(QStringLiteral("Deleted."));
    else
        say(error, true);
}

void PasswordsPanel::openMenu(const QPoint &where)
{
    const auto index = m_tree->indexAt(where).siblingAtColumn(PasswordColumn);
    if (!isOpen() || !index.isValid())
        return;
    const auto line = targetOf(index);
    const auto *entry = m_list->find(line.key);
    if (!entry)
        return;
    const QPoint at = m_tree->viewport()->mapToGlobal(where);
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const auto add = [this, at](QMenu *to, const Target &target) {
        const auto entryOf = [&](const QString &text, Action action) {
            to->addAction(text, this, [this, target, action, at] { act(target, action, at); })->setEnabled(enabled(target, action));
        };
        entryOf(isShown(target) ? QStringLiteral("Hide Password") : QStringLiteral("Show Password"), Action::Show);
        entryOf(QStringLiteral("Copy Password"), Action::Copy);
        for (int place = 0; place < m_list->places().size(); ++place)
            if (place != target.place)
                to->addAction(QStringLiteral("Copy to %1").arg(m_list->places()[place].name), this, [this, target, place] { copyTo(target, place); })
                    ->setEnabled(otherPlaces(target).contains(place));
        to->addSeparator();
        entryOf(QStringLiteral("Change…"), Action::Change);
        entryOf(QStringLiteral("Delete…"), Action::Delete);
    };
    if (line.place >= 0)
        add(menu, line);
    else if (entry->passwords.isEmpty())
        menu->addAction(QStringLiteral("Set Password…"), this, [this, line, at] { act(line, Action::Change, at); });
    else if (entry->passwords.size() == 1)
        add(menu, {line.key, entry->passwords.firstKey()});
    else
        for (auto one = entry->passwords.cbegin(); one != entry->passwords.cend(); ++one)
            add(menu->addMenu(m_list->places()[one.key()].name), {line.key, one.key()});
    menu->popup(at);
}

// ---- All of them ----

void PasswordsPanel::applied(const QList<PasswordList::Change> &changes, const QString &title, const QString &done)
{
    QStringList problems;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const int copied = m_list->apply(changes, &problems);
    QApplication::restoreOverrideCursor();
    for (const auto &change : changes)
        m_sources.changed(change.key, true);
    fill();
    if (problems.isEmpty()) {
        say(done);
        return;
    }
    QMessageBox box(QMessageBox::Warning, title,
                    QStringLiteral("%1 of %2 could be copied.\n\n%3").arg(copied).arg(changes.size()).arg(problems.join(QLatin1Char('\n'))), QMessageBox::Ok, window());
    run(&box);
}

void PasswordsPanel::merge()
{
    MergePasswordsDialog dialog(*m_list, [this](const QString &key) {
        const auto *entry = m_list ? m_list->find(key) : nullptr;
        if (!entry || entry->what.deleted)
            return -1;
        // Of more than one the system's is read first (CredentialVault).
        for (const int place : m_sources.newPlaces(key).size() > 1 ? QList<int>{1, 0} : m_sources.newPlaces(key))
            if (entry->passwords.contains(place))
                return place;
        return -1;
    }, window());
    if (!run(&dialog))
        return;
    const auto changes = dialog.changes();
    QSet<QString> names;
    for (const auto &change : changes)
        names.insert(change.key);
    applied(changes, dialog.windowTitle(), names.size() == 1 ? QStringLiteral("1 name has the same password everywhere now.") : QStringLiteral("%1 names have the same password everywhere now.").arg(names.size()));
}

void PasswordsPanel::copyMissing()
{
    CopyMissingDialog dialog(*m_list, window());
    if (!run(&dialog))
        return;
    const auto changes = dialog.changes();
    applied(changes, dialog.windowTitle(), changes.size() == 1 ? QStringLiteral("1 password copied.") : QStringLiteral("%1 passwords copied.").arg(changes.size()));
}

void PasswordsPanel::showAll()
{
    m_allShown = !m_allShown;
    m_shown.clear();
    if (m_allShown)
        m_tree->expandAll();
    m_tree->viewport()->update();
    updateBelow();
}

void PasswordsPanel::exportAll(bool withPasswords)
{
    const QPointer<PasswordsPanel> self(this);
    const QString path = FileDialogs::saveFileName(window(), withPasswords ? QStringLiteral("Export With Passwords") : QStringLiteral("Export Without Passwords"),
                                                   FileDialogs::proposedName({QStringLiteral("passwords")}, QStringLiteral("csv")), QStringLiteral("CSV files (*.csv)"));
    if (path.isEmpty() || !self || !isOpen())
        return;
    m_used.restart();
    QByteArray content = Csv::file(m_list->rows(withPasswords), withPasswords ? 4 : -1);
    QString error;
    const bool good = savePrivateFile(path, content, &error);
    content.fill('\0');
    if (good)
        say(QStringLiteral("Saved: %1").arg(path));
    else
        say(QStringLiteral("Could not be saved: %1").arg(error), true);
}
