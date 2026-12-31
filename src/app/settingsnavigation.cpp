// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "settingsnavigation.h"

#include "readable.h"
#include "tabactivity.h"

#include <QFile>
#include <QIconEngine>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QSvgRenderer>

namespace {

constexpr int IconSide = 16;
constexpr int PageIndent = 23; // a page's icon stands under its category's text
constexpr int IdRole = Qt::UserRole;
constexpr int IconLeft = 10, IconGap = 7;

// One of our line drawings, in one colour, sharp at every scale.
class LineIcon final : public QIconEngine
{
public:
    LineIcon(const QByteArray &drawing, int indent) : m_drawing(drawing), m_indent(indent) {}

    QIconEngine *clone() const override { return new LineIcon(*this); }
    QSize actualSize(const QSize &, QIcon::Mode, QIcon::State) override { return {m_indent + IconSide, IconSide}; }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode, QIcon::State) override
    {
        const qreal side = qMin<qreal>(rect.height(), rect.width() * qreal(IconSide) / (m_indent + IconSide));
        QSvgRenderer(m_drawing).render(painter, QRectF(rect.x() + rect.width() - side,
                                                       rect.y() + (rect.height() - side) / 2, side, side));
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap drawn(size);
        drawn.fill(Qt::transparent);
        QPainter painter(&drawn);
        painter.setRenderHint(QPainter::Antialiasing);
        paint(&painter, QRect(QPoint(), size), mode, state);
        return drawn;
    }

private:
    QByteArray m_drawing;
    int m_indent;
};

QIcon lineIcon(const QString &id, const QColor &colour, int indent)
{
    QFile file(QStringLiteral(":/icons/settings/%1.svg").arg(id));
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("Preferences: no icon for %s", qPrintable(id));
        return {};
    }
    return QIcon(new LineIcon(file.readAll().replace("currentColor", colour.name().toLatin1()), indent));
}

// The ground as the look draws it; the icon and the name at places of ours, so
// that every theme has room for them (WhiteSur's own rows are 36 px, no. 175).
class RowDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    int row = 0;

    static QRect nameRoom(const QRect &line, int iconWidth)
    {
        return line.adjusted(IconLeft + iconWidth + IconGap, 0, -4, 0);
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {0, qMax(row, option.fontMetrics.height() + 10)};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem ground(option);
        initStyleOption(&ground, index);
        const QString name = std::exchange(ground.text, QString());
        const QIcon icon = std::exchange(ground.icon, QIcon());
        option.widget->style()->drawControl(QStyle::CE_ItemViewItem, &ground, painter, option.widget);
        const int width = icon.actualSize(option.decorationSize).width();
        icon.paint(painter, QRect(option.rect.left() + IconLeft, option.rect.top() + (option.rect.height() - IconSide) / 2, width, IconSide));
        const QRect room = nameRoom(option.rect, width);
        painter->save();
        painter->setFont(ground.font);
        const QColor own = option.palette.color(QPalette::Text), behind = Readable::groundUnder(painter, room);
        painter->setPen(behind.isValid() ? Readable::onGround(own, behind, option.state & QStyle::State_Enabled ? Readable::Texts : Readable::Faint) : own);
        painter->drawText(room, Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(ground.font).elidedText(name, Qt::ElideRight, room.width()));
        painter->restore();
    }
};

}

SettingsNavigation::SettingsNavigation(QWidget *parent) : QListWidget(parent)
{
    setObjectName(QStringLiteral("settingsNavigation"));
    setIconSize(QSize(PageIndent + IconSide, IconSide));
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setItemDelegate(new RowDelegate(this));
    connect(this, &QListWidget::currentItemChanged, this, &SettingsNavigation::currentChangedTo);
}

void SettingsNavigation::addCategory(const QString &id, const QString &title)
{
    auto *item = new QListWidgetItem(title, this);
    item->setData(IdRole, id);
    m_categories.append(item);
}

void SettingsNavigation::addPage(const QString &id, const QString &title)
{
    auto *item = new QListWidgetItem(title, this);
    item->setData(IdRole, id);
    item->setHidden(true);
    m_pages.append({item, int(m_categories.size()) - 1});
}

void SettingsNavigation::startOver()
{
    const QSignalBlocker blocker(this);
    m_categories.clear();
    m_pages.clear();
    m_matches.clear();
    m_pressed = nullptr;
    m_page = -1;
    clear();
}

QString SettingsNavigation::pageName(int page) const
{
    const auto &entry = m_pages.at(page);
    return m_categories.at(entry.category)->text() + QStringLiteral(" / ") + entry.item->text();
}

void SettingsNavigation::showPage(int page)
{
    if (page >= 0 && page < m_pages.size())
        setCurrentItem(m_pages.at(page).item);
}

void SettingsNavigation::setMatches(const QList<bool> &matches)
{
    m_matches = matches;
    arrange();
    if (m_page >= 0 && !this->matches(m_page))
        showPage(int(m_matches.indexOf(true)));
    else
        showOpenPages();
}

void SettingsNavigation::setRowHeight(int height)
{
    static_cast<RowDelegate *>(itemDelegate())->row = height;
    scheduleDelayedItemsLayout();
}

QStringList SettingsNavigation::cutNames() const
{
    QStringList cut;
    for (int row = 0; row < count(); ++row) {
        const auto *line = item(row);
        const int icon = line->icon().actualSize(iconSize()).width();
        if (!line->isHidden() && QFontMetrics(line->font().resolve(font())).horizontalAdvance(line->text()) > RowDelegate::nameRoom(visualItemRect(line), icon).width())
            cut << line->text();
    }
    return cut;
}

int SettingsNavigation::neededWidth() const
{
    int widest = 0;
    for (int row = 0; row < count(); ++row) {
        QFont bold(item(row)->font().resolve(font()));
        bold.setBold(bold.bold() || categoryOf(item(row)) >= 0);
        const int icon = item(row)->icon().actualSize(iconSize()).width();
        const int around = -RowDelegate::nameRoom(QRect(0, 0, 0, 0), icon).width();
        widest = qMax(widest, around + QFontMetrics(bold).horizontalAdvance(item(row)->text()));
    }
    return widest + 2 * frameWidth() + style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, verticalScrollBar());
}

void SettingsNavigation::drawIcons()
{
    // The window's colours: the list keeps the text colour of the look before
    // when the look changes, and its icons stayed white on white (no. 223).
    const QPalette colours = window()->palette();
    const QColor ground = colours.color(QPalette::Window);
    const QColor accent = markColour(colours, ground);
    const QColor quiet = Readable::quieter(colours.color(QPalette::Text), ground, 0.7, Readable::Texts);
    for (auto *item : std::as_const(m_categories))
        item->setIcon(lineIcon(item->data(IdRole).toString(), accent, 0));
    for (const auto &page : std::as_const(m_pages))
        page.item->setIcon(lineIcon(page.item->data(IdRole).toString(), quiet, PageIndent));
}

int SettingsNavigation::firstPage(int category) const
{
    for (int page = 0; page < m_pages.size(); ++page)
        if (m_pages.at(page).category == category && matches(page))
            return page;
    return -1;
}

int SettingsNavigation::lastPageBefore(int page) const
{
    while (--page >= 0 && !matches(page)) { }
    return page;
}

// The keyboard can stop at a category: that opens it, like a click.
void SettingsNavigation::currentChangedTo(QListWidgetItem *item)
{
    if (const int category = categoryOf(item); category >= 0) {
        showPage(firstPage(category));
        return;
    }
    for (int page = 0; page < m_pages.size(); ++page) {
        if (m_pages.at(page).item != item || page == m_page)
            continue;
        const bool opens = m_page < 0 || m_pages.at(m_page).category != m_pages.at(page).category;
        m_page = page;
        if (opens) {
            arrange();
            showOpenPages();
        }
        emit pageShown(page);
        return;
    }
}

// All pages of the open category, or as many as there is room for. Not before
// the list is on screen: the rows would keep the heights of a look not set yet.
void SettingsNavigation::showOpenPages()
{
    if (!isVisible() || m_page < 0)
        return;
    int last = m_page;
    while (last + 1 < m_pages.size() && m_pages.at(last + 1).category == m_pages.at(m_page).category)
        ++last;
    scrollToItem(m_pages.at(last).item);
    scrollToItem(m_pages.at(m_page).item);
}

void SettingsNavigation::showEvent(QShowEvent *event)
{
    QListWidget::showEvent(event);
    showOpenPages();
}

void SettingsNavigation::arrange()
{
    const int open = m_page < 0 ? -1 : m_pages.at(m_page).category;
    for (int category = 0; category < m_categories.size(); ++category) {
        QFont font; // only its weight counts
        font.setBold(category == open);
        m_categories.at(category)->setFont(font);
        m_categories.at(category)->setHidden(firstPage(category) < 0);
    }
    for (int page = 0; page < m_pages.size(); ++page)
        m_pages.at(page).item->setHidden(!matches(page) || (m_matches.isEmpty() && m_pages.at(page).category != open));
}

// A category opens when the button is let go: the rows move then, and a drag
// would choose what comes under the pointer.
void SettingsNavigation::mousePressEvent(QMouseEvent *event)
{
    auto *item = itemAt(event->position().toPoint());
    if (item && categoryOf(item) >= 0) {
        m_pressed = event->button() == Qt::LeftButton ? item : nullptr;
        return;
    }
    QListWidget::mousePressEvent(event);
}

void SettingsNavigation::mouseDoubleClickEvent(QMouseEvent *event)
{
    mousePressEvent(event);
}

void SettingsNavigation::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_pressed)
        QListWidget::mouseMoveEvent(event);
}

void SettingsNavigation::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_pressed) {
        QListWidget::mouseReleaseEvent(event);
        return;
    }
    auto *pressed = std::exchange(m_pressed, nullptr);
    if (itemAt(event->position().toPoint()) == pressed)
        showPage(firstPage(categoryOf(pressed)));
}

void SettingsNavigation::keyPressEvent(QKeyEvent *event)
{
    // Up from a category's first page: the last page of the one before, not
    // the category itself, which would lead back here.
    if (event->key() == Qt::Key_Up && event->modifiers() == Qt::NoModifier && m_page >= 0
        && m_page == firstPage(m_pages.at(m_page).category)) {
        showPage(lastPageBefore(m_page));
        return;
    }
    QListWidget::keyPressEvent(event);
}
