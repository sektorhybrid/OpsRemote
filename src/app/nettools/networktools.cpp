// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "networktools.h"

#include "accentbutton.h"
#include "readable.h"
#include "picturecolours.h"
#include "elidedcombobox.h"
#include "filedialogs.h"
#include "panelmenu.h"
#include "statuspanel.h"
#include "toolpage.h"
#include "windowfit.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QAbstractItemView>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QSaveFile>
#include <QCloseEvent>
#include <QMessageBox>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>

namespace {

constexpr int IdRole = Qt::UserRole;        // the tool; empty: a group
constexpr int WordsRole = Qt::UserRole + 1; // what the search looks in
constexpr int WhatRole = Qt::UserRole + 2;  // the quiet words after the name
constexpr int RunningRole = Qt::UserRole + 3;
constexpr int WhatGap = 7;
constexpr double DotSize = 4.5;

// A readable tone of the accent colour for the group names.
QColor groupColour(const QPalette &palette)
{
    const QColor accent = accentColour(palette);
    const QColor text = palette.color(QPalette::Text);
    // Some themes paint a list a little darker in a window behind another one.
    const QColor base = palette.color(QPalette::Active, QPalette::Base);
    return readableShade(mixed(accent, text, 0.25), {base, base.darker(106)}, Readable::Texts);
}

// One line, always: what does not fit ends in "…" and is whole on hover.
class LineLabel final : public QLabel
{
public:
    using QLabel::QLabel;
    QSize minimumSizeHint() const override { return {0, QLabel::minimumSizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const QString shown = fontMetrics().elidedText(text(), Qt::ElideRight, width());
        painter.setPen(palette().color(foregroundRole()));
        painter.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, shown);
        if (const QString tip = shown == text() ? QString() : text(); tip != toolTip())
            setToolTip(tip);
    }
};

// The program's name, then in quiet what it does; at the end a dot while it
// runs.
class ToolDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        // The name of a group cannot be chosen: no shade under the pointer, on
        // which its colour was hard to read (Windows, dark; no. 256).
        QStyleOptionViewItem line(option);
        if (!index.flags().testFlag(Qt::ItemIsSelectable))
            line.state &= ~QStyle::State_MouseOver;
        QStyledItemDelegate::paint(painter, line, index);
        const QString what = index.data(WhatRole).toString();
        const bool runs = index.data(RunningRole).toBool();
        if (what.isEmpty() && !runs)
            return;
        QStyleOptionViewItem item(option);
        initStyleOption(&item, index);
        QRect room = item.widget->style()->subElementRect(QStyle::SE_ItemViewItemText, &item, item.widget);
        room.translate(0, -1); // on the name's line
        if (runs) {
            // At half the height of the small letters.
            const auto &metrics = item.fontMetrics;
            const double middle = room.top() + (room.height() - metrics.height()) / 2.0 + metrics.ascent() - metrics.xHeight() / 2.0;
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(item.state.testFlag(QStyle::State_Selected) ? item.palette.color(QPalette::HighlightedText) : groupColour(item.palette));
            painter->drawEllipse(QPointF(room.right() - 6, middle), DotSize / 2, DotSize / 2);
            painter->restore();
        }
        if (what.isEmpty())
            return;
        room.setLeft(room.left() + item.fontMetrics.horizontalAdvance(item.text) + WhatGap + 2);
        QColor colour = item.palette.color(QPalette::PlaceholderText);
        if (item.state.testFlag(QStyle::State_Selected)) {
            // On the row as the look paints it, which is not always the
            // palette's colour (WhiteSur, dark: grey).
            QStyleOptionViewItem empty(item);
            empty.text.clear();
            empty.rect = QRect(0, 0, 60, option.rect.height());
            QImage row(empty.rect.size(), QImage::Format_RGB32);
            row.fill(item.palette.color(QPalette::Base));
            QPainter drawn(&row);
            item.widget->style()->drawControl(QStyle::CE_ItemViewItem, &empty, &drawn, item.widget);
            drawn.end();
            const QColor ground = row.pixelColor(row.rect().center());
            colour = Readable::quieter(Readable::onAccent(item.palette.color(QPalette::HighlightedText), ground), ground, 0.75, Readable::OnAccent);
        }
        painter->save();
        painter->setPen(colour);
        painter->setFont(item.font);
        painter->drawText(room, Qt::AlignLeft | Qt::AlignVCenter, item.fontMetrics.elidedText(what, Qt::ElideRight, room.width()));
        painter->restore();
    }
};

}

NetworkToolsWindow::NetworkToolsWindow(Servers servers, QWidget *parent)
    : QWidget(parent, Qt::Window), m_servers(std::move(servers)), m_place(new ToolPlace(this))
{
    setWindowTitle(QStringLiteral("Network Tools"));
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(18);

    auto *side = new QVBoxLayout;
    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("findTool"));
    m_search->setPlaceholderText(QStringLiteral("Find a tool"));
    m_search->setClearButtonEnabled(true);
    m_search->installEventFilter(this);
    side->addWidget(m_search);
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("toolList"));
    m_list->setItemDelegate(new ToolDelegate(m_list));
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    side->addWidget(m_list, 1);
    layout->addLayout(side);

    auto *right = new QVBoxLayout;
    right->setSpacing(7);
    layout->addLayout(right, 1);
    auto *top = new QHBoxLayout;
    m_title = new QLabel(this);
    top->addWidget(m_title, 1);
    // Always there; greyed for a tool that makes no sense from a server.
    m_fromLabel = new QLabel(QStringLiteral("Run from:"), this);
    m_from = new ElidedComboBox(this);
    m_from->setObjectName(QStringLiteral("runFrom"));
    m_from->setFixedWidth(210);
    m_from->installEventFilter(this);
    m_fromLabel->setBuddy(m_from);
    top->addWidget(m_fromLabel);
    top->addWidget(m_from);
    right->addLayout(top);
    m_hint = new LineLabel(this);
    m_hint->setForegroundRole(QPalette::PlaceholderText);
    right->addWidget(m_hint);

    m_stack = new QStackedWidget(this);
    right->addWidget(m_stack, 1);

    using namespace ToolPages;
    addGroup(QStringLiteral("Reach a host"));
    for (auto *create : {ping, path, portScan, largestPacket, devices, wakeOnLan})
        addPage(create(m_place, m_stack));
    addGroup(QStringLiteral("Names and addresses"));
    for (auto *create : {dnsLookup, whois, myAddresses, subnet})
        addPage(create(m_place, m_stack));
    addGroup(QStringLiteral("Check a service"));
    for (auto *create : {certificate, sshServer, mailDomain, timeServer, snmp})
        addPage(create(m_place, m_stack));
    addGroup(QStringLiteral("Connect and transfer"));
    for (auto *create : {httpRequest, rawConnection, download, bandwidth})
        addPage(create(m_place, m_stack));
    addGroup(QStringLiteral("This computer"));
    m_computerGroup = m_list->item(m_list->count() - 1);
    for (auto *create : {openPorts, routes})
        addPage(create(m_place, m_stack));
    addGroup(QStringLiteral("Passwords and text"));
    for (auto *create : {passwords, hashes, encodings, tokens, timeStamps})
        addPage(create(m_place, m_stack));

    connect(m_list, &QListWidget::currentItemChanged, this, &NetworkToolsWindow::showCurrent);
    m_panel = new StatusPanel(this);
    right->addWidget(m_panel);
    m_said = new QTimer(this);
    m_said->setSingleShot(true);
    m_said->setInterval(4000);
    connect(m_said, &QTimer::timeout, this, &NetworkToolsWindow::updateStatus);
    connect(m_search, &QLineEdit::textChanged, this, &NetworkToolsWindow::filter);
    connect(m_from, &QComboBox::activated, this, &NetworkToolsWindow::choosePlace);
    connect(m_place, &ToolPlace::changed, this, &NetworkToolsWindow::placeChanged);
    connect(m_place, &ToolPlace::lost, this, [this](const QString &name) {
        for (auto *page : std::as_const(m_pages))
            if (page->running() && page->about().runs != ToolPage::Runs::Here)
                page->stop();
        m_lost = name;
        listServers();
        updateStatus();
    });
    listServers();
    applyFonts();
    updateList();
    showTool(QStringLiteral("ping"));
    // As tall as the tallest tool asks, so no card is hidden below the edge
    // and choosing another tool changes nothing; a small screen gives less.
    layout->activate();
    resize(1060, qMax(680, sizeHint().height()));
}

void NetworkToolsWindow::addGroup(const QString &name)
{
    auto *item = new QListWidgetItem(name, m_list);
    item->setFlags(Qt::ItemIsEnabled); // not chosen, but not dimmed either
}

void NetworkToolsWindow::addPage(ToolPage *page)
{
    const auto &about = page->about();
    auto *item = new QListWidgetItem(QStringLiteral("  ") + about.title, m_list);
    item->setData(WhatRole, about.what);
    item->setData(IdRole, about.id);
    item->setData(WordsRole, QStringList{about.title, about.what, about.hint, about.words}.join(QLatin1Char(' ')));
    m_pages.insert(about.id, page);
    page->ready();
    // On a small screen a crowded form scrolls.
    m_stack->addWidget(WindowFit::scrollablePage(page));
    const auto current = [this, page](void (NetworkToolsWindow::*update)()) {
        return [this, page, update] {
            if (page == m_current)
                (this->*update)();
        };
    };
    connect(page, &ToolPage::statusChanged, this, current(&NetworkToolsWindow::updateStatus));
    for (auto *menu : page->findChildren<PanelMenu *>())
        connect(menu, &PanelMenu::said, this, &NetworkToolsWindow::sayBriefly);
    connect(page, &ToolPage::runningChanged, this, [this, page, item] {
        item->setData(RunningRole, page->running());
        if (page->running())
            m_lost.clear(); // read, and gone on
    });
    connect(page, &ToolPage::lookUpWanted, this, [this](const QString &name) {
        auto *dns = m_pages.value(QStringLiteral("dns"));
        if (dns->running())
            dns->stop();
        dns->setHost(name);
        showTool(QStringLiteral("dns"));
        dns->toggle();
    });
}

void NetworkToolsWindow::showCurrent()
{
    auto *item = m_list->currentItem();
    auto *page = item ? m_pages.value(item->data(IdRole).toString()) : nullptr;
    if (!page)
        return;
    m_current = page;
    for (int i = 0; i < m_stack->count(); ++i)
        if (m_stack->widget(i)->isAncestorOf(page))
            m_stack->setCurrentIndex(i);
    m_title->setText(page->about().title);
    QString what = page->about().what;
    if (!what.isEmpty())
        what = what.left(1).toUpper() + what.mid(1) + QStringLiteral(". ");
    m_hint->setText(what + page->about().hint);
    listServers();
    updateStatus();
}

void NetworkToolsWindow::showTool(const QString &id)
{
    for (int row = 0; row < m_list->count(); ++row) {
        if (m_list->item(row)->data(IdRole).toString() != id)
            continue;
        if (m_list->item(row)->isHidden())
            m_search->clear();
        m_list->setCurrentRow(row);
    }
}

void NetworkToolsWindow::setHost(const QString &host)
{
    if (host.isEmpty())
        return;
    for (auto *page : std::as_const(m_pages))
        if (!page->running())
            page->setHost(host);
}

void NetworkToolsWindow::showPortScan(const QString &host)
{
    showTool(QStringLiteral("ports"));
    auto *scan = page(QStringLiteral("ports"));
    if (!scan->running())
        scan->setHost(host);
    show();
    raise();
    activateWindow();
}

// ---- The list ----

void NetworkToolsWindow::filter(const QString &text)
{
    const auto words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QListWidgetItem *group = nullptr, *first = nullptr;
    for (int row = 0; row < m_list->count(); ++row) {
        auto *item = m_list->item(row);
        if (item->data(IdRole).isNull()) {
            group = item;
            group->setHidden(true);
            continue;
        }
        bool found = true;
        for (const QString &word : words)
            found = found && item->data(WordsRole).toString().contains(word, Qt::CaseInsensitive);
        item->setHidden(!found);
        if (!found)
            continue;
        group->setHidden(false);
        // The one whose name fits goes before one that only mentions it.
        if (!first || (!words.isEmpty() && !first->text().contains(words.constFirst(), Qt::CaseInsensitive) && item->text().contains(words.constFirst(), Qt::CaseInsensitive)))
            first = item;
    }
    if (first && !words.isEmpty())
        m_list->setCurrentItem(first);
    else if (m_list->currentItem())
        m_list->scrollToItem(m_list->currentItem());
}

// Dimmed: does not work where the tools run now (its page says why).
void NetworkToolsWindow::updateList()
{
    m_computerGroup->setText(m_place->remote() ? QStringLiteral("On %1").arg(m_place->name()) : QStringLiteral("This computer"));
    m_computerGroup->setToolTip(m_place->remote() ? m_place->name() : QString());
    const QColor groups = groupColour(palette()), dim = palette().color(QPalette::PlaceholderText);
    QFont bold = m_list->font();
    bold.setBold(true);
    for (int row = 0; row < m_list->count(); ++row) {
        auto *item = m_list->item(row);
        const auto *page = m_pages.value(item->data(IdRole).toString());
        if (!page) {
            item->setForeground(groups);
            item->setFont(bold);
            continue;
        }
        const auto fitness = page->fitness();
        item->setData(Qt::ForegroundRole, fitness.works ? QVariant() : QVariant(QBrush(dim)));
        item->setToolTip(fitness.works ? QString() : fitness.headline + QLatin1Char(' ') + fitness.detail);
    }
}

// ---- Where the tools run ----

void NetworkToolsWindow::listServers()
{
    const auto servers = m_servers ? m_servers() : QList<Server>();
    m_from->clear();
    m_from->addItem(QStringLiteral("This computer"));
    int current = 0;
    for (const auto &server : servers) {
        m_from->addItem(QStringLiteral("%1 (SSH)").arg(server.name), QVariant::fromValue<QObject *>(server.ssh));
        m_from->setItemData(m_from->count() - 1, server.name, Qt::UserRole + 1);
        if (server.ssh == m_place->ssh())
            current = m_from->count() - 1;
    }
    // A tool that only runs here says so in the same place.
    const bool here = m_current && m_current->about().runs == ToolPage::Runs::Here;
    m_from->setCurrentIndex(here ? 0 : current);
    m_from->setEnabled(!here);
    m_fromLabel->setEnabled(!here);
    m_from->setToolTip(here ? QStringLiteral("This tool always runs on this computer.") : servers.isEmpty() ? QStringLiteral("Servers of open SSH sessions are listed here too.") : QString());
}

void NetworkToolsWindow::choosePlace(int index)
{
    auto *ssh = qobject_cast<SshSession *>(m_from->itemData(index).value<QObject *>());
    if (ssh == m_place->ssh())
        return;
    for (auto *page : std::as_const(m_pages))
        if (page->running() && page->about().runs != ToolPage::Runs::Here)
            page->stop();
    m_lost.clear();
    m_place->choose(ssh, m_from->itemData(index, Qt::UserRole + 1).toString());
}

bool NetworkToolsWindow::runFrom(const QString &name)
{
    listServers();
    for (int i = 0; i < m_from->count(); ++i) {
        if (m_from->itemData(i, Qt::UserRole + 1).toString() != name)
            continue;
        choosePlace(i);
        listServers();
        return true;
    }
    return false;
}

void NetworkToolsWindow::placeChanged()
{
    for (auto *page : std::as_const(m_pages))
        page->placeChanged();
    updateList();
    updateStatus();
}

// What the server lacks, what is used instead, or that it is gone.
QString NetworkToolsWindow::note() const
{
    const auto fitness = m_current->fitness();
    if (!fitness.works)
        return QStringList{fitness.headline, fitness.detail, fitness.command}.join(QLatin1Char(' ')).trimmed();
    if (!fitness.instead.isEmpty())
        return fitness.instead;
    return m_lost.isEmpty() || m_current->about().runs == ToolPage::Runs::Here
               ? QString() : QStringLiteral("The connection to %1 ended: the tools run from this computer again.").arg(m_lost);
}

// ---- Status ----

// One place for all OpsRemote says about a tool. In this order: the server is
// still asked, it cannot do this, its connection ended, the tool's own status
// (with the program used instead of the best one).
void NetworkToolsWindow::updateStatus()
{
    if (!m_current)
        return;
    m_said->stop();
    using Mood = ToolPage::Mood;
    const auto fitness = m_current->fitness();
    const bool here = m_current->about().runs == ToolPage::Runs::Here;
    if (!fitness.works) {
        QList<ToolPage::Action> actions;
        if (!fitness.command.isEmpty())
            actions << ToolPage::Action{QStringLiteral("Copy command"), [this, command = fitness.command] {
                QApplication::clipboard()->setText(command);
                sayBriefly(QStringLiteral("The command is on the clipboard"), QStringLiteral("Type it on the server, then press Check again."), true);
            }};
        if (m_place->remote())
            actions << ToolPage::Action{QStringLiteral("Check again"), [this] { m_place->checkPrograms(); }};
        const QString system = m_place->system().isEmpty() ? QStringLiteral("To install it:") : QStringLiteral("On %1:").arg(m_place->system());
        m_panel->show(Mood::Bad, fitness.headline, fitness.command.isEmpty() ? fitness.detail : fitness.detail + QLatin1Char(' ') + system, fitness.command, actions);
        return;
    }
    if (m_place->checking() && m_current->about().runs == ToolPage::Runs::Programs) {
        m_panel->show(Mood::Running, QStringLiteral("Asking %1 which programs it has…").arg(m_place->name()), {}, {}, {});
        return;
    }
    if (!m_lost.isEmpty() && !here) {
        m_panel->show(Mood::Doubtful, QStringLiteral("The connection to %1 ended").arg(m_lost), QStringLiteral("The tools run from this computer again."), {}, m_current->actions());
        return;
    }
    QStringList detail{m_current->detail(), m_current->mood() == Mood::Question ? QString() : fitness.instead};
    detail.removeAll(QString());
    m_panel->show(m_current->mood(), m_current->headline(), detail.join(QLatin1Char(' ')), {}, m_current->actions());
}

// For a moment, then the tool's own status again.
void NetworkToolsWindow::sayBriefly(const QString &headline, const QString &detail, bool good)
{
    m_panel->show(good ? ToolPage::Mood::Good : ToolPage::Mood::Doubtful, headline, detail, {}, {});
    m_said->start();
}

// ---- Looks ----

// size: again at every change (changeEvent).
void NetworkToolsWindow::applyFonts()
{
    m_styling = true;
    QFont font = QApplication::font();
    font.setPointSizeF(font.pointSizeF() * 1.6);
    font.setBold(true);
    m_title->setFont(font);
    // Wide enough for every name with its words.
    int width = 0;
    for (const auto *page : std::as_const(m_pages))
        width = qMax(width, fontMetrics().horizontalAdvance(QStringLiteral("  ") + page->about().title) + WhatGap + fontMetrics().horizontalAdvance(page->about().what));
    width += 34; // frame, margins and a scroll bar
    m_list->setFixedWidth(width);
    m_search->setFixedWidth(width);
    m_styling = false;
}

// Tools would go on unseen, some without an end.
void NetworkToolsWindow::closeEvent(QCloseEvent *event)
{
    QStringList names;
    for (int row = 0; row < m_list->count(); ++row)
        if (const auto *page = m_pages.value(m_list->item(row)->data(IdRole).toString()); page && page->running())
            names << page->about().title;
    // With OpsRemote itself everything ends.
    if (names.isEmpty() || (parentWidget() && !parentWidget()->isVisible())) {
        QWidget::closeEvent(event);
        return;
    }
    QMessageBox box(QMessageBox::Question, QStringLiteral("Close Network Tools"),
                    names.size() == 1 ? QStringLiteral("1 tool is still running. Stop it?") : QStringLiteral("%1 tools are still running. Stop them?").arg(names.size()),
                    QMessageBox::Cancel, this);
    box.setInformativeText(QStringLiteral("• ") + names.join(QStringLiteral("\n• ")));
    auto *stop = box.addButton(QStringLiteral("Stop"), QMessageBox::AcceptRole);
    auto *keep = box.addButton(QStringLiteral("Keep Running"), QMessageBox::ActionRole);
    box.setDefaultButton(stop);
    box.exec();
    if (box.clickedButton() != stop && box.clickedButton() != keep) {
        event->ignore();
        return;
    }
    if (box.clickedButton() == stop)
        for (auto *page : std::as_const(m_pages))
            if (page->running())
                page->stop();
    QWidget::closeEvent(event);
}

void NetworkToolsWindow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (m_styling || !m_current)
        return;
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange) {
        applyFonts();
        updateList();
        updateStatus();
    }
}

bool NetworkToolsWindow::eventFilter(QObject *object, QEvent *event)
{
    // Sessions opened or closed since.
    if (object == m_from && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::KeyPress || event->type() == QEvent::Enter)
        && !m_from->view()->isVisible())
        listServers();
    // From the search field, the arrows walk the list.
    if (object == m_search && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Down || key == Qt::Key_Up) {
            QApplication::sendEvent(m_list, event);
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}
