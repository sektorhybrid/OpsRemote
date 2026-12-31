// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "growthlimits.h"
#include "preferenceswindow.h"
#include "readable.h"
#include "panelmenu.h"
#include "passwordspanel.h"
#include "tablebox.h"

#include "toolpreferences.h"
#include "capabilities.h"
#include "filedialogs.h"
#include "formcard.h"
#include "programpicker.h"
#include "reconnect.h"
#include "tabactivity.h"
#include "kvantumthemes.h"
#include "availabilitynote.h"
#include "statusline.h"
#include "infoicon.h"
#include "looknamedialog.h"
#include "tabactivity.h"
#include "themes.h"
#include "localresources.h"
#include "systemcredentials.h"
#include "appdirs.h"
#include "icons.h"
#include "mainwindow.h"
#include "masterpassworddialog.h"
#include "preferences.h"
#include "rdpoptions.h"
#include "proxy.h"
#include "sshauth.h"
#include "automation.h"
#include "desktopentry.h"
#include "scripts.h"
#include "localsessions.h"
#include "vncoptions.h"
#include "ftpoptions.h"
#include "lookchange.h"
#include "rshoptions.h"
#include "telnetoptions.h"
#include "xdmcp.h"
#include "terminalappearance.h"
#include "picturecolours.h"
#include "seethrough.h"
#include "settingsnavigation.h"

#include <cstdio>
#include <QApplication>
#include <QColorDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QSvgRenderer>
#include <QPixmapCache>
#include <QMenu>
#include <QToolTip>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QHelpEvent>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QSaveFile>
#include <QTableWidget>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFontComboBox>
#include <QGuiApplication>
#include <QKeySequenceEdit>
#include <QMap>
#include <QToolButton>
#include <QAbstractButton>
#include <QEnterEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPushButton>
#include <QStandardItemModel>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyleHints>
#include <QSysInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStyledItemDelegate>
#include <QPainterPath>
#include <QTimer>

#include <optional>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

#include <libssh/libssh.h>
#include <sodium.h>

#ifndef OPSREMOTE_VERSION
#define OPSREMOTE_VERSION "dev"
#endif

namespace {
QLabel *secondaryLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral("color: palette(placeholder-text);"));
    return label;
}

// A colour to click on. Painted here, not as a button icon: styles (Kvantum)
// turn a disabled button's icon grey, and a greyed-out swatch should still
// show its colour, only fainter.
class ColourSwatch final : public QAbstractButton
{
public:
    explicit ColourSwatch(QWidget *parent = nullptr) : QAbstractButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return {40, fontMetrics().height() + 10}; }

    void setColour(const QColor &colour)
    {
        m_colour = colour;
        update();
    }
    QColor colour() const { return m_colour; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool enabled = isEnabled();
        QPen border(palette().color(enabled && (underMouse() || hasFocus()) ? QPalette::Highlight
                                                                           : QPalette::Mid));
        border.setWidthF(enabled ? 1.0 : 0.8);
        if (!enabled)
            border.setStyle(Qt::DashLine);
        // A see-through colour (the faint pulse colour) shows as it does on
        // the tab bar: over the window colour.
        const QRectF box = QRectF(rect()).adjusted(1.5, 3.5, -1.5, -3.5);
        painter.setOpacity(enabled ? 1.0 : 0.45);
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(QPalette::Window));
        painter.drawRoundedRect(box, 4, 4);
        painter.setBrush(m_colour);
        painter.drawRoundedRect(box, 4, 4);
        painter.setOpacity(1.0);
        painter.setPen(border);
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(box, 4, 4);
    }
    void enterEvent(QEnterEvent *event) override
    {
        QAbstractButton::enterEvent(event);
        update();
    }
    void leaveEvent(QEvent *event) override
    {
        QAbstractButton::leaveEvent(event);
        update();
    }

private:
    QColor m_colour;
};

// A combo box of (value, label) choices showing current.
QComboBox *choiceBox(const QList<QPair<QString, QString>> &choices, const QString &current)
{
    auto *box = new QComboBox;
    for (const auto &choice : choices)
        box->addItem(choice.second, choice.first);
    box->setCurrentIndex(qMax(0, box->findData(current)));
    return box;
}

// Bold heading text, scale times the interface font. PreferencesWindow
// re-applies it when the interface font changes.
void setHeadingFont(QLabel *label, qreal scale)
{
    label->setProperty("headingScale", scale);
    QFont font = QApplication::font();
    font.setPointSizeF(font.pointSizeF() * scale);
    font.setBold(true);
    label->setFont(font);
}

// An on/off switch in the style of Windows 11, drawn from the palette so it
// is visible in every colour mode. It is a QCheckBox, so it works like one.
class ToggleSwitch final : public QCheckBox
{
public:
    using QCheckBox::QCheckBox;

    QSize sizeHint() const override
    {
        const int textWidth = text().isEmpty() ? 0 : fontMetrics().horizontalAdvance(text()) + 8;
        return {TrackWidth + textWidth, qMax(TrackHeight + 4, fontMetrics().height())};
    }

protected:
    bool hitButton(const QPoint &position) const override { return rect().contains(position); }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF track(0.5, (height() - TrackHeight) / 2.0 + 0.5, TrackWidth - 1, TrackHeight - 1);
        const bool on = isChecked();
        const auto accent = palette().color(QPalette::Highlight);
        QColor border = palette().color(QPalette::Text);
        border.setAlphaF(isEnabled() ? 0.6 : 0.3);
        painter.setPen(on ? QPen(accent) : QPen(border, 1));
        QColor fill = accent;
        if (!isEnabled())
            fill.setAlphaF(0.4);
        painter.setBrush(on ? fill : Qt::transparent);
        painter.drawRoundedRect(track, TrackHeight / 2.0, TrackHeight / 2.0);
        const qreal knob = TrackHeight - 8;
        const qreal x = on ? track.right() - 4 - knob : track.left() + 4;
        painter.setPen(Qt::NoPen);
        painter.setBrush(on ? palette().color(QPalette::HighlightedText) : border);
        painter.drawEllipse(QRectF(x, track.center().y() - knob / 2, knob, knob));
        if (hasFocus()) {
            painter.setPen(QPen(accent, 1, Qt::DotLine));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(track.adjusted(-2, -2, 2, 2), TrackHeight / 2.0 + 2, TrackHeight / 2.0 + 2);
        }
        if (!text().isEmpty()) {
            painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                           QPalette::WindowText));
            painter.drawText(QRect(TrackWidth + 8, 0, width() - TrackWidth - 8, height()),
                             Qt::AlignVCenter | Qt::AlignLeft, this->text());
        }
    }

private:
    static constexpr int TrackWidth = 40;
    static constexpr int TrackHeight = 20;
};

QCheckBox *toggle(bool checked)
{
    auto *box = new ToggleSwitch;
    box->setChecked(checked);
    return box;
}
}

// One rounded card of setting rows. Each row remembers the text it can be
// found by.
// A full-width row's frame: the rows' usual space above and below, none
// while its content hides itself (an availability note with nothing to say).
class WideRow final : public QWidget
{
public:
    WideRow(QWidget *content, QWidget *parent)
        : QWidget(parent), m_layout(new QVBoxLayout(this))
    {
        setObjectName(QStringLiteral("settingsRow"));
        content->setParent(this);
        m_layout->addWidget(content);
        content->installEventFilter(this);
        fit(!content->isHidden());
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Show || event->type() == QEvent::Hide)
            fit(event->type() == QEvent::Show);
        return QWidget::eventFilter(watched, event);
    }

private:
    void fit(bool shown) { m_layout->setContentsMargins(0, shown ? 8 : 0, 0, shown ? 8 : 0); }

    QVBoxLayout *m_layout;
};

class SettingsCard final : public QFrame
{
public:
    explicit SettingsCard(const QString &title, QWidget *parent)
        : QFrame(parent)
    {
        setObjectName(QStringLiteral("settingsCard"));
        SeeThrough::card(this, {.line = [](const QPalette &palette) {
                                   return mixed(palette.color(QPalette::Window), palette.color(QPalette::Text), 0.18);
                               }});
        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(16, 12, 16, 12);
        m_layout->setSpacing(0);
        if (!title.isEmpty()) {
            auto *label = new QLabel(title, this);
            setHeadingFont(label, 1.0);
            label->setContentsMargins(0, 0, 0, 6);
            m_layout->addWidget(label);
        }
    }

    // A row: title and description on the left, the control on the right.
    QWidget *addRow(const QString &title, const QString &description, QWidget *control,
                    const QString &keywords = QString())
    {
        auto *row = new QWidget(this);
        row->setMinimumHeight(48);
        row->setObjectName(QStringLiteral("settingsRow"));
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 8, 0, 8);
        auto *texts = new QVBoxLayout;
        texts->setSpacing(2);
        texts->setContentsMargins(0, 0, 16, 0);
        if (!title.isEmpty())
            texts->addWidget(new QLabel(title, row));
        if (!description.isEmpty())
            texts->addWidget(secondaryLabel(description, row));
        layout->addLayout(texts, 1);
        if (control) {
            control->setParent(row);
            layout->addWidget(control, 0, Qt::AlignVCenter);
        }
        registerRow(row, title + QLatin1Char(' ') + description + QLatin1Char(' ') + keywords);
        return row;
    }

    // A row whose content spans the card's width, with the same space above
    // and below as the other rows (not right against the dividers).
    QWidget *addWideRow(QWidget *content, const QString &keywords)
    {
        auto *row = new WideRow(content, this);
        registerRow(row, keywords);
        return row;
    }

    // A heading over the next rows, which are its own: no line between.
    void addGroup(const QString &title, const QString &keywords)
    {
        auto *heading = new QLabel(title);
        setHeadingFont(heading, 1.0);
        addWideRow(heading, keywords);
        m_afterHeading = true;
    }

    // Shows the rows matching every word of the search; returns whether any did.
    bool filter(const QStringList &words)
    {
        bool any = false;
        for (auto *row : std::as_const(m_rows)) {
            const auto text = row->property("searchText").toString();
            bool match = true;
            for (const auto &word : words)
                match = match && text.contains(word, Qt::CaseInsensitive);
            row->setVisible(match);
            if (auto *divider = qobject_cast<QWidget *>(row->property("divider").value<QObject *>()))
                divider->setVisible(match && any);
            any = any || match;
        }
        setVisible(any);
        return any;
    }

private:
    void registerRow(QWidget *row, const QString &searchText)
    {
        // A thin divider above every row but the first, hidden with its row.
        if (!m_rows.isEmpty() && !std::exchange(m_afterHeading, false)) {
            auto *divider = new QFrame(this);
            divider->setObjectName(QStringLiteral("settingsDivider"));
            divider->setFixedHeight(1);
            m_layout->addWidget(divider);
            row->setProperty("divider", QVariant::fromValue<QObject *>(divider));
        }
        row->setProperty("searchText", searchText);
        m_layout->addWidget(row);
        m_rows.append(row);
    }

    QVBoxLayout *m_layout = nullptr;
    QList<QWidget *> m_rows;
    bool m_afterHeading = false;
};

// One page: a large title, then cards, scrolling as a whole.
class SettingsPage final : public QScrollArea
{
public:
    SettingsPage(const QString &id, QWidget *parent)
        : QScrollArea(parent), m_id(id)
    {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        auto *content = new QWidget(this);
        SeeThrough::card(content, {.ground = QPalette::Window, .part = SeeThrough::Part::Background, .corners = SeeThrough::Corners::Square});
        m_layout = new QVBoxLayout(content);
        m_layout->setContentsMargins(20, 16, 20, 24);
        m_layout->setSpacing(12);
        m_layout->addStretch();
        setWidget(content);
    }

    QString id() const { return m_id; }

    SettingsCard *addCard(const QString &title = QString())
    {
        auto *card = new SettingsCard(title, widget());
        m_layout->insertWidget(m_layout->count() - 1, card);
        m_cards.append(card);
        return card;
    }

    // The card gets the height the others leave, instead of empty space below.
    void fillWith(SettingsCard *card)
    {
        m_layout->setStretchFactor(card, 1);
        delete m_layout->takeAt(m_layout->count() - 1);
    }

    bool filter(const QStringList &words)
    {
        bool any = false;
        for (auto *card : std::as_const(m_cards))
            any = card->filter(words) || any;
        return any;
    }

private:
    QString m_id;
    QVBoxLayout *m_layout = nullptr;
    QList<SettingsCard *> m_cards;
};

// One theme, or one look of the user's, in the Looks list, on one line: its
// sign, its name and its flavors as small previews, applied with one click
// (user, 2026-12-29).
class LookDelegate final : public QStyledItemDelegate
{
public:
    // Qt::UserRole: the id of the look the row stands for, one of its flavors.
    enum Role { NameRole = Qt::UserRole + 1, InUseRole, MissingRole, OtherSystemRole, IconRole, HeadingRole,
                FlavorIdsRole, FlavorNamesRole, FlavorColorsRole, ThemeRole };

    LookDelegate(QListWidget *list, std::function<void(QListWidgetItem *, const QString &)> pick)
        : QStyledItemDelegate(list), m_list(list), m_pick(std::move(pick))
    {
        list->installEventFilter(this);
    }

    static constexpr int PaddingX = 12;
    static constexpr int IconSide = 24;
    static constexpr int FlavorWidth = 40, FlavorHeight = 26, FlavorGap = 12;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const int text = option.fontMetrics.height();
        return {200, index.data(HeadingRole).toBool() ? text + 8 : qMax(FlavorHeight, text) + 14};
    }

    // The flavor at a place of the row, or -1.
    static int flavorAt(const QRect &row, const QModelIndex &index, const QPoint &place)
    {
        const int count = int(index.data(FlavorIdsRole).toStringList().size());
        for (int flavor = 0; flavor < count; ++flavor)
            if (flavorRect(row, flavor, count).adjusted(-FlavorGap / 2, -6, FlavorGap / 2, 6).contains(place))
                return flavor;
        return -1;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        const QColor ground = option.palette.color(QPalette::Base);
        const QColor plain = option.palette.color(QPalette::Active, QPalette::Text);
        const QString name = index.data(NameRole).toString();
        if (index.data(HeadingRole).toBool()) {
            painter->setPen(Readable::quieter(plain, ground, 0.65, Readable::Texts));
            painter->drawText(option.rect.adjusted(PaddingX, 0, -PaddingX, 0), Qt::AlignLeft | Qt::AlignVCenter, name);
            return;
        }
        QStyleOptionViewItem base(option);
        initStyleOption(&base, index);
        base.text.clear();
        base.icon = QIcon();
        option.widget->style()->drawControl(QStyle::CE_ItemViewItem, &base, painter, option.widget);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const bool missing = index.data(MissingRole).toBool(), inUse = index.data(InUseRole).toBool();
        const bool selected = option.state & QStyle::State_Selected;
        // Some themes draw the selected row in a colour of their own.
        const QColor behind = selected ? selectedGround(base, option.widget, ground) : ground;
        const QRect rect = option.rect.adjusted(PaddingX, 0, -PaddingX, 0);
        const auto line = [&](int left, int width) { return QRect(left, rect.top(), width, rect.height()); };
        if (missing)
            painter->setOpacity(0.5); // its files are missing, or it is another system's
        const QRect sign(rect.left(), rect.top() + (rect.height() - IconSide) / 2, IconSide, IconSide);
        paintSign(painter, sign, index.data(IconRole).toString());
        const QStringList ids = index.data(FlavorIdsRole).toStringList();
        const QVariantList colours = index.data(FlavorColorsRole).toList();
        const QString current = index.data(Qt::UserRole).toString();
        for (int flavor = 0; flavor < ids.size(); ++flavor) {
            const QRectF place = flavorRect(option.rect, flavor, int(ids.size()));
            paintTile(painter, place, colours.value(flavor).toList(), option.palette.color(QPalette::Mid));
            if (ids[flavor] == current && (inUse || selected)) {
                painter->setBrush(Qt::NoBrush);
                painter->setPen(QPen(selected ? Readable::onAccent(option.palette.color(QPalette::HighlightedText), behind) : markColour(option.palette, ground), 2));
                painter->drawRoundedRect(place.adjusted(-3, -3, 3, 3), 6, 6);
                if (inUse)
                    paintTick(painter, QPointF(place.right() - 2, place.top() + 2));
            }
        }
        painter->setOpacity(1); // its name is to be read
        const int right = ids.isEmpty() ? rect.right() : flavorRect(option.rect, 0, int(ids.size())).left() - FlavorGap;
        const QColor text = selected  ? Readable::onAccent(option.palette.color(QPalette::HighlightedText), behind)
                            : missing ? Readable::quieter(plain, ground, 0.65, Readable::Texts)
                                      : option.palette.color(QPalette::Text);
        QFont nameFont = option.font;
        nameFont.setBold(true);
        const QFontMetrics metrics(nameFont);
        int left = sign.right() + 1 + 10;
        const int room = right - left - (missing ? option.fontMetrics.height() + 10 : 0);
        const QString shown = metrics.elidedText(name, Qt::ElideRight, room);
        painter->setFont(nameFont);
        painter->setPen(text);
        painter->drawText(line(left, room), Qt::AlignLeft | Qt::AlignVCenter, shown);
        left += metrics.horizontalAdvance(shown) + 10;
        if (missing) {
            const int side = option.fontMetrics.height() + 2;
            InfoIcon::sign(index.data(OtherSystemRole).toBool() ? InfoIcon::Kind::OtherSystem : InfoIcon::Kind::Warning)
                .paint(painter, QRect(left, rect.top() + (rect.height() - side) / 2, side, side));
        }
        painter->restore();
    }

    bool editorEvent(QEvent *event, QAbstractItemModel *, const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        if (event->type() != QEvent::MouseButtonRelease)
            return false;
        const auto *mouse = static_cast<QMouseEvent *>(event);
        const int flavor = mouse->button() == Qt::LeftButton ? flavorAt(option.rect, index, mouse->position().toPoint()) : -1;
        if (flavor < 0)
            return false;
        // After this event: applying fills the list again.
        QTimer::singleShot(0, m_list, [this, row = index.row(), id = index.data(FlavorIdsRole).toStringList().value(flavor)] {
            if (auto *item = m_list->item(row); item && item->data(FlavorIdsRole).toStringList().contains(id))
                m_pick(item, id);
        });
        return true;
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        const int flavor = event->type() == QEvent::ToolTip ? flavorAt(option.rect, index, event->pos()) : -1;
        if (flavor < 0 || index.data(MissingRole).toBool())
            return QStyledItemDelegate::helpEvent(event, view, option, index);
        QToolTip::showText(event->globalPos(), index.data(FlavorNamesRole).toStringList().value(flavor), view);
        return true;
    }

protected:
    // Left and right: the flavor beside, for the keyboard.
    bool eventFilter(QObject *object, QEvent *event) override
    {
        auto *item = object == m_list && event->type() == QEvent::KeyPress ? m_list->currentItem() : nullptr;
        const int key = item ? static_cast<QKeyEvent *>(event)->key() : 0;
        // Not to Qt's own filter: it takes the list for a field being edited, eats
        // its Tab and Esc, and warns at every change of look (no. 231).
        if (key != Qt::Key_Left && key != Qt::Key_Right)
            return object != m_list && QStyledItemDelegate::eventFilter(object, event);
        const QStringList ids = item->data(FlavorIdsRole).toStringList();
        const auto next = ids.indexOf(item->data(Qt::UserRole).toString()) + (key == Qt::Key_Right ? 1 : -1);
        if (next >= 0 && next < ids.size())
            m_pick(item, ids[next]);
        return true;
    }

private:
    static void paintSign(QPainter *painter, const QRect &place, const QString &file)
    {
        const qreal scale = painter->device()->devicePixelRatioF();
        const QString key = QStringLiteral("%1@%2").arg(file).arg(scale);
        QPixmap pixmap;
        if (!QPixmapCache::find(key, &pixmap)) {
            pixmap = QPixmap(place.size() * scale);
            pixmap.fill(Qt::transparent);
            QPainter sign(&pixmap);
            sign.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
            if (file.endsWith(QStringLiteral(".svg")))
                QSvgRenderer(file).render(&sign, QRectF(pixmap.rect()));
            else
                sign.drawPixmap(pixmap.rect(), QPixmap(file));
            sign.end();
            QPixmapCache::insert(key, pixmap);
        }
        painter->drawPixmap(place, pixmap);
    }

    static QColor selectedGround(QStyleOptionViewItem row, const QWidget *widget, const QColor &ground)
    {
        row.rect = QRect(0, 0, 64, 32);
        QImage image(row.rect.size(), QImage::Format_RGB32);
        image.fill(ground);
        QPainter painter(&image);
        widget->style()->drawControl(QStyle::CE_ItemViewItem, &row, &painter, widget);
        painter.end();
        return image.pixelColor(row.rect.center());
    }

    static QRect flavorRect(const QRect &row, int flavor, int count)
    {
        const int right = row.right() + 1 - PaddingX;
        return {right - (count - flavor) * FlavorWidth - (count - flavor - 1) * FlavorGap,
                row.top() + (row.height() - FlavorHeight) / 2, FlavorWidth, FlavorHeight};
    }

    // On the corner of the flavor in use (user, 2026-12-29): never the theme is
    // in use, always one of its flavors. White on green in every look.
    static void paintTick(QPainter *painter, const QPointF &middle)
    {
        painter->setPen(QPen(Qt::white, 1.2));
        painter->setBrush(QColor(0x1f, 0x8f, 0x4e));
        painter->drawEllipse(middle, 7, 7);
        painter->setPen(QPen(Qt::white, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        painter->drawPolyline(QPolygonF({middle + QPointF(-3.1, 0.2), middle + QPointF(-0.9, 2.5), middle + QPointF(3.2, -2.2)}));
    }

    // Window colour, a panel in the base colour with a line of text, and the
    // accent.
    static void paintTile(QPainter *painter, const QRectF &tile, const QVariantList &colors, const QColor &line)
    {
        constexpr qreal inset = 4;
        // With two variants (light, dark) the dark one fills the lower right.
        for (qsizetype variant = 0; variant + 3 < colors.size(); variant += 4) {
            painter->save();
            if (variant > 0) {
                QPainterPath half;
                half.moveTo(tile.topRight());
                half.lineTo(tile.bottomRight());
                half.lineTo(tile.bottomLeft());
                half.closeSubpath();
                painter->setClipPath(half);
            }
            painter->setPen(QPen(line, 1));
            painter->setBrush(colors[variant].value<QColor>());
            painter->drawRoundedRect(tile, 5, 5);
            painter->setPen(Qt::NoPen);
            painter->setBrush(colors[variant + 1].value<QColor>());
            painter->drawRoundedRect(tile.adjusted(inset, inset, -inset, -inset), 3, 3);
            painter->setBrush(colors[variant + 2].value<QColor>());
            painter->drawRoundedRect(QRectF(tile.left() + inset + 4, tile.top() + inset + 4, tile.width() * 0.38, 3), 1.5, 1.5);
            painter->setBrush(colors[variant + 3].value<QColor>());
            painter->drawRoundedRect(QRectF(tile.left() + inset + 4, tile.bottom() - inset - 7, tile.width() * 0.54, 4), 2, 2);
            painter->restore();
        }
        // The icons' colour, where that is the difference.
        if (colors.size() % 4 == 1) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(colors.last().value<QColor>());
            painter->drawEllipse(QPointF(tile.right() - inset - 6, tile.bottom() - inset - 5), 3, 3);
        }
    }

    QListWidget *m_list;
    std::function<void(QListWidgetItem *, const QString &)> m_pick;
};

PreferencesWindow::PreferencesWindow(MainWindow *mainWindow)
    : QWidget(mainWindow, Qt::Window), m_mainWindow(mainWindow)
{
    setWindowTitle(QStringLiteral("Preferences"));
    resize(980, 700);
    applyStyleSheet();

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *side = new QWidget(this);
    side->setFixedWidth(215);
    auto *sideLayout = new QVBoxLayout(side);
    sideLayout->setContentsMargins(12, 16, 8, 12);
    auto *title = new QLabel(QStringLiteral("Preferences"), side);
    setHeadingFont(title, 1.0);
    sideLayout->addWidget(title);
    m_search = new QLineEdit(side);
    m_search->setPlaceholderText(QStringLiteral("Find a setting"));
    m_search->setClearButtonEnabled(true);
    sideLayout->addWidget(m_search);
    m_navigation = new SettingsNavigation(side);
    sideLayout->addWidget(m_navigation, 1);
    layout->addWidget(side);

    m_pages = new QStackedWidget(this);
    layout->addWidget(m_pages, 1);

    buildPages();
    // A look changes many settings at once: show them all anew. Not at once,
    // or the list would be gone under its own click; the change goes on until
    // the new pages are there, so that all is seen in one step (no. 240).
    connect(m_mainWindow, &MainWindow::looksChanged, this, [this] {
        const auto change = isVisible() ? std::make_shared<LookChange>() : nullptr;
        QTimer::singleShot(0, this, [this, change] { rebuild(); });
    });

    connect(m_navigation, &SettingsNavigation::pageShown, m_pages, &QStackedWidget::setCurrentIndex);
    connect(m_search, &QLineEdit::textChanged, this, &PreferencesWindow::filter);
    m_navigation->showPage(0);
}

void PreferencesWindow::buildPages()
{
    addCategory(QStringLiteral("appearance"), QStringLiteral("Appearance"));
    buildAppearancePage();
    buildEffectsPage();
    buildSessionListPage();
    addCategory(QStringLiteral("workspace"), QStringLiteral("Workspace"));
    buildStartupPage();
    buildShortcutsPage();
    buildPresentationPage();
    addCategory(QStringLiteral("terminal-category"), QStringLiteral("Terminals"));
    buildTerminalPage();
    buildLocalShellPage();
    buildHighlightsPage();
    buildSnippetsPage();
    buildAutomationPage();
    buildLoggingPage();
    // One page per session type.
    addCategory(QStringLiteral("connections"), QStringLiteral("Connections"));
    buildSshPage();
    buildRdpPage();
    buildVncPage();
    buildFtpPage();
    buildTelnetPage();
    buildRshPage();
    buildXdmcpPage();
    buildDockerPage();
    buildKubernetesPage();
    buildWslPage();
    buildConnectionInfoPage();
    // Shared by several protocols.
    addCategory(QStringLiteral("network"), QStringLiteral("Network"));
    buildProxyPage();
    buildSftpPage();
    addCategory(QStringLiteral("security"), QStringLiteral("Security & vault"));
    buildSecurityPage();
    buildKeysPage();
    buildKerberosPage();
    addCategory(QStringLiteral("tools"), QStringLiteral("Tools"));
    buildRunCommandPage();
    buildNetworkToolsPage();
    buildHttpRequestPage();
    buildScriptsPage();
    buildLimitsPage();
    addCategory(QStringLiteral("data"), QStringLiteral("Data & backup"));
    buildDataPage();
    addCategory(QStringLiteral("about"), QStringLiteral("About"));
    buildAboutPage();
    m_navigation->drawIcons();
    m_navigation->setRowHeight(themeValues(m_mainWindow->uiStyle()).pageRow);
    LookChange::follow(m_navigation, "width", [this] { fitNavigation(); });
}

// The letters of macOS are wider than those of Linux and Windows: a fixed
// width cut the longest name there (no. 195). size: followed.
void PreferencesWindow::fitNavigation()
{
    auto *side = m_navigation->parentWidget();
    const auto around = side->layout()->contentsMargins();
    side->setFixedWidth(qMax(215, m_navigation->neededWidth() + around.left() + around.right()));
}

// Keeps the page that was showing, where it was scrolled to and which of its
// fields had the keyboard. The new pages are first seen when everything on them
// has its place: drawn earlier, the page was squeezed together for a moment
// (no. 224).
void PreferencesWindow::rebuild()
{
    const int page = m_navigation->currentPage();
    const auto *before = m_settingsPages.value(page);
    const int scrolled = before ? before->verticalScrollBar()->value() : 0;
    const auto *focused = focusWidget();
    const QString field = before && focused && before->isAncestorOf(focused) ? focused->objectName() : QString();
    const LookChange change;
    m_navigation->startOver();
    while (m_pages->count() > 0) {
        auto *old = m_pages->widget(0);
        m_pages->removeWidget(old);
        old->hide();
        old->deleteLater();
    }
    m_categories.clear();
    m_settingsPages.clear();
    buildPages();
    m_navigation->showPage(qMax(0, page));
    filter(m_search->text());
    // A widget that gets its size asks the one around it to look again: all of
    // them now, those that come of it too.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    if (const auto *now = m_settingsPages.value(page)) {
        now->verticalScrollBar()->setValue(scrolled);
        if (auto *again = field.isEmpty() ? nullptr : now->findChild<QWidget *>(field))
            again->setFocus();
    }
}

// A setting kept on another page, related to this one: its name and a
// button that goes there. The setting itself stays in one place.
void PreferencesWindow::addLinkRow(SettingsCard *card, const QString &title, const QString &description,
                                   const QString &where, const QString &pageId, const QString &keywords,
                                   const QStringList &targets)
{
    auto *go = new QPushButton(QString(where).replace(QLatin1Char('&'), QStringLiteral("&&"))
                               + QStringLiteral(" ›"));
    go->setFlat(true);
    go->setCursor(Qt::PointingHandCursor);
    go->setToolTip(QStringLiteral("Go to %1").arg(where));
    connect(go, &QPushButton::clicked, this, [this, pageId, targets] { showPage(pageId, targets); });
    card->addRow(title, description, go, keywords);
}

void PreferencesWindow::showPage(const QString &id, const QStringList &targets)
{
    int page = -1;
    for (int index = 0; index < m_settingsPages.size() && page < 0; ++index)
        if (m_settingsPages[index]->id() == id)
            page = index;
    for (const auto &category : std::as_const(m_categories))
        if (category.id == id)
            page = category.firstPage;
    if (page >= 0) {
        m_search->clear();
        m_navigation->showPage(page);
    }
    QWidget *shown = page < 0 ? nullptr : m_settingsPages[page];
    show();
    raise();
    activateWindow();
    if (shown && !targets.isEmpty())
        // Once the page is laid out, so it scrolls to the right place.
        QTimer::singleShot(0, shown, [this, shown, targets] { markTargets(shown, targets); });
}

// Scrolls to the rows (or cards) with these titles and tints them for a
// moment, so a link's destination is seen at once.
void PreferencesWindow::markTargets(QWidget *page, const QStringList &targets)
{
    auto *scroll = qobject_cast<QScrollArea *>(page);
    QList<QWidget *> marked;
    for (auto *label : page->findChildren<QLabel *>()) {
        if (!targets.contains(label->text()))
            continue;
        QWidget *target = label;
        while (target && target->objectName() != QStringLiteral("settingsRow")
               && target->objectName() != QStringLiteral("settingsCard"))
            target = target->parentWidget();
        if (target && !marked.contains(target))
            marked.append(target);
    }
    if (marked.isEmpty())
        return;
    // The first one near the top, with the others below it in view.
    if (scroll && scroll->widget())
        scroll->verticalScrollBar()->setValue(marked.first()->mapTo(scroll->widget(), QPoint()).y() - 40);
    QColor tint = palette().color(QPalette::Highlight);
    tint.setAlpha(70);
    const auto style = QStringLiteral("#%1 { background-color: rgba(%2, %3, %4, %5); border-radius: 6px; }");
    for (auto *target : std::as_const(marked)) {
        const QPointer<QWidget> guarded(target);
        const auto before = target->styleSheet();
        target->setStyleSheet(style.arg(target->objectName()).arg(tint.red()).arg(tint.green())
                                  .arg(tint.blue()).arg(tint.alpha()));
        QTimer::singleShot(1800, this, [guarded, before] {
            if (guarded)
                guarded->setStyleSheet(before);
        });
    }
}

void PreferencesWindow::addCategory(const QString &id, const QString &title)
{
    m_navigation->addCategory(id, title);
    m_categories.append({id, int(m_settingsPages.size())});
}

// A page, under its name, which stays in place while the page scrolls.
SettingsPage *PreferencesWindow::addPage(const QString &id, const QString &title)
{
    auto *container = new QWidget(m_pages);
    SeeThrough::card(container, {.ground = QPalette::Window, .part = SeeThrough::Part::Background, .corners = SeeThrough::Corners::Square});
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(28, 20, 28, 0);
    layout->setSpacing(10);
    auto *heading = new QLabel(title, container);
    setHeadingFont(heading, 1.6);
    layout->addWidget(heading);
    auto *page = new SettingsPage(id, container);
    layout->addWidget(page, 1);
    m_pages->addWidget(container);
    m_navigation->addPage(id, title);
    m_settingsPages.append(page);
    return page;
}

// Hides rows, cards, pages and categories without a match.
void PreferencesWindow::filter(const QString &text)
{
    const auto words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<bool> matches;
    for (auto *page : std::as_const(m_settingsPages))
        matches.append(page->filter(words));
    m_navigation->setMatches(words.isEmpty() ? QList<bool>() : matches);
}

// Looks: ready-made combinations of the settings on the Interface and
// Terminal tabs, and the user's own (up to MaximumUserLooks).
// One page for the whole appearance: the looks, and below them what a look
// sets (interface and terminal), changed by hand there.
SettingsPage *PreferencesWindow::buildLooksPage()
{
    auto *mainWindow = m_mainWindow;
    auto *page = addPage(QStringLiteral("appearance-looks"), QStringLiteral("Looks"));
    auto *card = page->addCard(QStringLiteral("Themes"));
    // Faded, like the explanations under every setting.
    auto *intro = secondaryLabel(QStringLiteral(
        "A look sets the interface colours, style, icons and fonts, the window border, the corners, the transparency and the "
        "terminal colours and font together; all of them are below. Changing one by hand makes "
        "the appearance Custom: save it as a new look, into one of your own looks, or go back "
        "to the look it came from."), nullptr);
    card->addWideRow(intro, QStringLiteral("look theme preset"));

    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    auto *list = new QListWidget(content);
    list->setObjectName(QStringLiteral("looksList"));
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(list);
    // One line: what is in use, what to do with it, and the rest in a menu.
    auto *current = new StatusLine(content);
    auto *revert = new QPushButton(QStringLiteral("Revert Unsaved Changes"), content);
    auto *saveNew = new QPushButton(QStringLiteral("Save as New Look…"), content);
    auto *more = new QPushButton(QStringLiteral("More"), content);
    auto *menu = new QMenu(more);
    menu->setToolTipsVisible(true);
    auto *duplicate = menu->addAction(QStringLiteral("Duplicate…"));
    auto *rename = menu->addAction(QStringLiteral("Rename…"));
    auto *remove = menu->addAction(QStringLiteral("Delete"));
    menu->addSeparator();
    auto *saveInto = menu->addAction(QStringLiteral("Save into Selected Look…"));
    menu->addSeparator();
    auto *exportAction = menu->addAction(QStringLiteral("Export…"));
    auto *importAction = menu->addAction(QStringLiteral("Import…"));
    exportAction->setToolTip(QStringLiteral("Saves the selected look to a file, to use it on another "
                                            "computer or share it."));
    more->setMenu(menu);
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    row->addWidget(current, 1);
    for (auto *button : {revert, saveNew, more})
        row->addWidget(button);
    layout->addLayout(row);
    card->addWideRow(content, QStringLiteral("look theme flavor in use save rename delete custom duplicate export import revert"));

    const auto describe = [mainWindow](const Look &look) {
        QString colours;
        for (const auto &choice : mainWindow->colorThemeChoices()) {
            if (choice.first == look.colorTheme)
                colours = choice.second;
        }
        const QHash<QString, QString> styles{{QStringLiteral("opsremote"), QStringLiteral("OpsRemote style")},
                                             {QStringLiteral("fusion"), QStringLiteral("Fusion")},
                                             {QStringLiteral("windows11"), QStringLiteral("Windows 11")},
                                             {QStringLiteral("windowsvista"), QStringLiteral("Windows Vista")},
                                             {QStringLiteral("system"), QStringLiteral("System style")}};
        const QString styleKey = look.style.isEmpty() ? QStringLiteral("system") : look.style.toLower();
        QStringList parts{colours.isEmpty() ? look.colorTheme : colours,
                          styles.value(styleKey, mainWindow->uiStyleLabel(look.style)),
                          look.iconTheme.isEmpty() ? QStringLiteral("built-in icons") : look.iconTheme};
        if (!look.terminalScheme.isEmpty())
            parts.append(look.darkTerminalScheme.isEmpty()
                             ? look.terminalScheme
                             : QStringLiteral("%1 / %2").arg(look.terminalScheme, look.darkTerminalScheme));
        return parts.join(QStringLiteral(" · "));
    };
    const auto lookById = [mainWindow](const QString &id) -> std::optional<Look> {
        for (const auto &look : mainWindow->looks()) {
            if (look.id == id)
                return look;
        }
        return std::nullopt;
    };
    // Window, base, text and accent; of a look that follows the OS both, light
    // and dark.
    const auto coloursOf = [mainWindow](const Look &look) {
        QVariantList colors;
        // A Kvantum look with the style's own colours shows the theme's
        // colours, not the ones in use now.
        if (look.colorTheme == QStringLiteral("system") && KvantumThemes::isKvantumKey(look.style)) {
            for (const auto &colour : KvantumThemes::colours(look.style))
                colors << colour;
            if (colors.size() == 4)
                return colors;
            colors.clear();
        }
        const QStringList variants = look.colorTheme == QStringLiteral("auto")
                                         ? QStringList{QStringLiteral("light"), QStringLiteral("dark")}
                                         : QStringList{look.colorTheme};
        for (const auto &variant : variants) {
            const QPalette colours = mainWindow->paletteFor(variant, look.customColors);
            colors << colours.color(QPalette::Window) << colours.color(QPalette::Base)
                   << colours.color(QPalette::Text) << colours.color(QPalette::Highlight);
        }
        return colors;
    };
    // What the row stands for: one flavor of its theme, or the user's look.
    const auto setLook = [mainWindow](QListWidgetItem *item, const Look &look) {
        item->setData(Qt::UserRole, look.id);
        const QString missing = mainWindow->missingForLook(look);
        const qsizetype flavor = item->data(LookDelegate::FlavorIdsRole).toStringList().indexOf(look.id);
        item->setData(LookDelegate::MissingRole, !missing.isEmpty());
        item->setData(LookDelegate::OtherSystemRole, !missing.isEmpty() && !KvantumThemes::isKvantumKey(look.style));
        item->setToolTip(missing);
        const bool inUse = look.id == mainWindow->matchingLookId();
        item->setData(LookDelegate::InUseRole, inUse);
        QStringList spoken{item->data(LookDelegate::NameRole).toString(), item->data(LookDelegate::FlavorNamesRole).toStringList().value(flavor)};
        spoken << (inUse ? QStringLiteral("in use") : missing);
        spoken.removeAll(QString());
        item->setData(Qt::AccessibleTextRole, spoken.join(QStringLiteral(", ")));
    };
    // The theme a look of the user's comes from, for its sign.
    const auto signOf = [](const Look &look) {
        const auto all = themes(true);
        QString best = all.first().icon;
        for (const auto &theme : all) {
            for (const auto &flavor : theme.flavors) {
                if (flavor.look.style.compare(look.style, Qt::CaseInsensitive) != 0)
                    continue;
                if (flavor.look.colorTheme == look.colorTheme)
                    return theme.icon;
                if (KvantumThemes::isKvantumKey(look.style))
                    best = theme.icon;
            }
        }
        return best;
    };
    // Fills the list, one row for each theme; the look in use is marked and
    // selected.
    const auto refresh = [mainWindow, list, current, describe, lookById, coloursOf, setLook, signOf] {
        const QString selected = list->currentItem() ? list->currentItem()->data(Qt::UserRole).toString()
                                                     : QString();
        const QString active = mainWindow->matchingLookId();
        const QString base = mainWindow->baseLookId();
        const QString wanted = selected.isEmpty() ? (active.isEmpty() ? base : active) : selected;
        QHash<QString, QString> shown; // the flavor each theme's row showed
        for (int row = 0; row < list->count(); ++row)
            shown.insert(list->item(row)->data(LookDelegate::ThemeRole).toString(), list->item(row)->data(Qt::UserRole).toString());
        const int scrolled = list->verticalScrollBar()->value();
        list->clear();
        const auto setFlavors = [describe, coloursOf](QListWidgetItem *item, const QList<Theme::Flavor> &flavors) {
            QStringList ids, names;
            QVariantList colours;
            for (const auto &flavor : flavors) {
                ids << flavor.look.id;
                names << (flavor.name.isEmpty() ? describe(flavor.look) : flavor.name + QStringLiteral(" · ") + describe(flavor.look));
                QVariantList own = coloursOf(flavor.look);
                if (flavor.accent.isValid() && own.size() == 4)
                    own[3] = flavor.accent;
                if (flavor.iconColor.isValid())
                    own << flavor.iconColor;
                colours << QVariant(own);
            }
            item->setData(LookDelegate::FlavorIdsRole, ids);
            item->setData(LookDelegate::FlavorNamesRole, names);
            item->setData(LookDelegate::FlavorColorsRole, colours);
            return ids;
        };
        for (const auto &theme : themes(true)) {
            auto *item = new QListWidgetItem(theme.name, list);
            item->setData(LookDelegate::NameRole, theme.name);
            item->setData(LookDelegate::ThemeRole, theme.id);
            item->setData(LookDelegate::IconRole, theme.icon);
            const QStringList ids = setFlavors(item, theme.flavors);
            qsizetype at = 0;
            for (const auto &id : {base, shown.value(theme.id), active, selected})
                if (ids.contains(id))
                    at = ids.indexOf(id);
            setLook(item, theme.flavors[at].look);
            if (ids.contains(wanted))
                list->setCurrentItem(item);
        }
        bool headed = false;
        QList<QList<Theme::Flavor>> own; // the user's themes, with their variants
        for (const auto &look : mainWindow->looks()) {
            if (look.isBuiltIn())
                continue;
            if (!std::exchange(headed, true)) {
                auto *heading = new QListWidgetItem(list);
                heading->setData(LookDelegate::NameRole, QStringLiteral("Yours"));
                heading->setData(LookDelegate::HeadingRole, true);
                heading->setData(Qt::AccessibleTextRole, QStringLiteral("Yours"));
                heading->setFlags(Qt::NoItemFlags);
            }
            if (const auto known = std::find_if(own.begin(), own.end(), [&](const auto &variants) { return variants.first().look.name == look.name; }); known != own.end())
                known->append({look.variant, look, QColor(), QColor()});
            else
                own.append({{look.variant, look, QColor(), QColor()}});
        }
        for (const auto &variants : std::as_const(own)) {
            const QString theme = variants.first().look.name, key = QStringLiteral("user:") + theme;
            auto *item = new QListWidgetItem(theme, list);
            item->setData(LookDelegate::NameRole, theme);
            item->setData(LookDelegate::ThemeRole, key);
            item->setData(LookDelegate::IconRole, signOf(variants.first().look));
            const QStringList ids = setFlavors(item, variants);
            qsizetype at = 0;
            for (const auto &id : {base, shown.value(key), active, selected})
                if (ids.contains(id))
                    at = ids.indexOf(id);
            setLook(item, variants[at].look);
            if (ids.contains(wanted))
                list->setCurrentItem(item);
        }
        // Every theme in sight, and a few of the user's before it scrolls.
        int height = 2 * list->frameWidth();
        for (int row = 0; row < qMin(list->count(), int(themes(true).size()) + 4); ++row)
            height += list->sizeHintForRow(row);
        list->setFixedHeight(height + 2); // size: again at every change of look (refresh)
        list->verticalScrollBar()->setValue(scrolled);
        QString inUse = QStringLiteral("Custom");
        if (const auto look = lookById(active)) {
            inUse = look->fullName();
        } else if (const auto from = lookById(base)) {
            inUse = QStringLiteral("Custom, from %1 (changed: %2)")
                        .arg(from->fullName(), lookDifferences(*from, mainWindow->currentLook()).join(QStringLiteral(", ")));
        }
        current->setStatus(QStringLiteral("In use: ") + inUse);
        current->setForegroundRole(QPalette::WindowText);
    };
    const auto selectedLook = [list, lookById]() -> std::optional<Look> {
        return list->currentItem() ? lookById(list->currentItem()->data(Qt::UserRole).toString())
                                   : std::nullopt;
    };
    const auto ownCount = [mainWindow] {
        int own = 0;
        for (const auto &each : mainWindow->looks())
            own += each.isBuiltIn() ? 0 : 1;
        return own;
    };
    const auto updateButtons = [=] {
        const auto look = selectedLook();
        const Look now = mainWindow->currentLook();
        rename->setEnabled(look && !look->isBuiltIn());
        remove->setEnabled(look && !look->isBuiltIn());
        exportAction->setEnabled(look.has_value());
        const bool room = ownCount() < MaximumUserLooks;
        const QString full = QStringLiteral("Up to %1 looks of your own; delete one first.").arg(MaximumUserLooks);
        saveNew->setEnabled(room);
        saveNew->setToolTip(room ? QString() : full);
        for (auto *action : {duplicate, importAction}) {
            action->setEnabled(room && (action != duplicate || look.has_value()));
            action->setToolTip(room ? action->text() : full);
        }
        const bool own = look && !look->isBuiltIn();
        saveInto->setToolTip(own ? QStringLiteral("Replaces \"%1\" with the current appearance.").arg(look->fullName())
                                 : QStringLiteral("Select one of your own looks first."));
        saveInto->setEnabled(own && !look->sameAppearance(now));
        const auto base = lookById(mainWindow->baseLookId());
        revert->setToolTip(base ? QStringLiteral("Undoes the changes made by hand since \"%1\" was applied.").arg(base->fullName())
                                : QStringLiteral("Undoes the changes made by hand since a look was applied."));
        revert->setEnabled(base && !base->sameAppearance(now));
    };
    // The names a new look starts with: beside the user's own it comes from, or
    // a theme of their own from one of OpsRemote's.
    const auto namesFrom = [mainWindow](const std::optional<Look> &from, QString *said) {
        Look named;
        named.name = QStringLiteral("My theme");
        for (const auto &theme : themes(true))
            for (const auto &flavor : theme.flavors)
                if (from && flavor.look.id == from->id) {
                    named.name = QStringLiteral("My %1").arg(theme.name);
                    named.variant = flavor.name;
                    *said = theme.name + QStringLiteral(", ") + flavor.name;
                }
        if (from && !from->isBuiltIn()) {
            named.name = from->name;
            *said = from->fullName();
        }
        if (!lookNameProblem(mainWindow->ownLooks(), named.name, named.variant).isEmpty())
            named.variant.clear();
        return named;
    };
    // A flavor's preview: chosen and applied at once.
    const auto pick = [=](QListWidgetItem *item, const QString &id) {
        const auto look = lookById(id);
        if (!look)
            return;
        setLook(item, *look);
        list->setCurrentItem(item);
        updateButtons();
        if (mainWindow->missingForLook(*look).isEmpty())
            mainWindow->applyLook(*look);
    };
    list->setItemDelegate(new LookDelegate(list, pick));
    refresh();
    updateButtons();
    connect(list, &QListWidget::currentItemChanged, this, updateButtons);
    // Enter or a double click on the row: the flavor it shows.
    connect(list, &QListWidget::itemActivated, this, [pick, list](QListWidgetItem *item) {
        QTimer::singleShot(0, list, [pick, list, row = list->row(item)] {
            if (auto *item = list->item(row))
                pick(item, item->data(Qt::UserRole).toString());
        });
    });
    connect(saveNew, &QPushButton::clicked, this, [this, mainWindow, lookById, namesFrom] {
        QString from;
        Look named = namesFrom(lookById(mainWindow->baseLookId()), &from);
        if (askLookName(this, {QStringLiteral("Save as New Look"), from, QStringLiteral("Save")}, mainWindow->ownLooks(), &named)
            && !mainWindow->saveCurrentLookAs(named))
            QMessageBox::information(this, QStringLiteral("Save Look"),
                                     QStringLiteral("You can keep up to %1 looks of your own. "
                                                    "Delete one first.").arg(MaximumUserLooks));
    });
    connect(saveInto, &QAction::triggered, this, [this, mainWindow, selectedLook] {
        const auto look = selectedLook();
        if (!look || look->isBuiltIn())
            return;
        // Named and with what changes, so the wrong look is not replaced by mistake.
        QMessageBox confirm(this);
        confirm.setIcon(QMessageBox::Question);
        confirm.setWindowTitle(QStringLiteral("Save into Look"));
        confirm.setText(QStringLiteral("Replace your look \"%1\" with the current appearance?").arg(look->fullName()));
        confirm.setInformativeText(QStringLiteral("Changes: %1. This cannot be undone.")
                                       .arg(lookDifferences(*look, mainWindow->currentLook())
                                                .join(QStringLiteral(", "))));
        auto *replace = confirm.addButton(QStringLiteral("Replace \"%1\"").arg(look->fullName()),
                                          QMessageBox::AcceptRole);
        confirm.addButton(QMessageBox::Cancel);
        confirm.setDefaultButton(QMessageBox::Cancel);
        confirm.exec();
        if (confirm.clickedButton() == replace)
            mainWindow->overwriteLook(look->id);
    });
    connect(revert, &QPushButton::clicked, this, [mainWindow, lookById] {
        if (const auto look = lookById(mainWindow->baseLookId()))
            mainWindow->applyLook(*look);
    });
    connect(duplicate, &QAction::triggered, this, [this, mainWindow, selectedLook, namesFrom] {
        auto look = selectedLook();
        if (!look)
            return;
        QString from;
        Look named = namesFrom(look, &from);
        if (!askLookName(this, {QStringLiteral("Duplicate Look"), from, QStringLiteral("Duplicate")}, mainWindow->ownLooks(), &named))
            return;
        look->name = named.name;
        look->variant = named.variant;
        mainWindow->addLook(*look);
    });
    connect(rename, &QAction::triggered, this, [this, mainWindow, selectedLook] {
        auto look = selectedLook();
        if (look && !look->isBuiltIn()
            && askLookName(this, {QStringLiteral("Rename Look"), QString(), QStringLiteral("Rename"), true}, mainWindow->ownLooks(), &*look))
            mainWindow->renameLook(look->id, look->name, look->variant);
    });
    connect(remove, &QAction::triggered, this, [this, mainWindow, selectedLook] {
        const auto look = selectedLook();
        if (look && !look->isBuiltIn()
            && QMessageBox::question(this, QStringLiteral("Delete Look"),
                                     QStringLiteral("Delete the look \"%1\"?").arg(look->fullName()))
                   == QMessageBox::Yes)
            mainWindow->deleteLook(look->id);
    });
    connect(exportAction, &QAction::triggered, this, [this, selectedLook] {
        const auto look = selectedLook();
        if (!look)
            return;
        const QString path = FileDialogs::saveFileName(
            this, QStringLiteral("Export Look"),
            FileDialogs::proposedName({look->fullName()}, QStringLiteral("opsremote-look.yaml")),
            QStringLiteral("OpsRemote looks (*.opsremote-look.yaml *.yaml)"));
        if (!path.isEmpty() && !exportLook(*look, path))
            QMessageBox::warning(this, QStringLiteral("Export Look"),
                                 QStringLiteral("Could not write %1.").arg(QDir::toNativeSeparators(path)));
    });
    connect(importAction, &QAction::triggered, this, [this, mainWindow] {
        const QString path = FileDialogs::openFileName(
            this, QStringLiteral("Import Look"), QDir::homePath(),
            QStringLiteral("OpsRemote looks (*.opsremote-look.yaml *.yaml)"));
        if (path.isEmpty())
            return;
        QString error;
        const auto look = importLook(path, &error);
        if (!look)
            QMessageBox::warning(this, QStringLiteral("Import Look"), error);
        else if (!mainWindow->addLook(*look))
            QMessageBox::information(this, QStringLiteral("Import Look"),
                                     QStringLiteral("You can keep up to %1 looks of your own. "
                                                    "Delete one first.").arg(MaximumUserLooks));
    });
    // Settings changed one by one only move the "in use" mark.
    connect(mainWindow, &MainWindow::appearanceChanged, list, [refresh, updateButtons] {
        refresh();
        updateButtons();
    });
    return page;
}

void PreferencesWindow::buildAppearancePage()
{
    auto *mainWindow = m_mainWindow;
    // What a look sets, on the Looks page below the looks themselves.
    auto *page = buildLooksPage();

    // Colours and style
    auto *colours = page->addCard(QStringLiteral("Interface: colours & style"));
    auto *colourMode = new QComboBox;
    for (const auto &choice : mainWindow->colorThemeChoices())
        colourMode->addItem(choice.second, choice.first);
    colourMode->setCurrentIndex(qMax(0, colourMode->findData(mainWindow->colorTheme())));
    colours->addRow(QStringLiteral("Colour mode"),
                    QStringLiteral("Automatic follows your operating system's light or dark "
                                   "setting and switches with it. With a Kvantum style, System "
                                   "uses the theme's own colours."),
                    colourMode, QStringLiteral("theme dark light palette automatic os"));
    auto *customButton = new QPushButton(QStringLiteral("Edit…"));
    colours->addRow(QStringLiteral("Custom colours"),
                    QStringLiteral("Window, panel, text, and accent colours for the Custom mode."),
                    customButton, QStringLiteral("accent palette"));
    connect(colourMode, &QComboBox::activated, this, [mainWindow, colourMode] {
        const auto key = colourMode->currentData().toString();
        if (key == QStringLiteral("custom"))
            mainWindow->editCustomColors();
        else
            mainWindow->setColorTheme(key);
        colourMode->setCurrentIndex(qMax(0, colourMode->findData(mainWindow->colorTheme())));
    });
    connect(customButton, &QPushButton::clicked, this, [mainWindow, colourMode] {
        mainWindow->editCustomColors();
        colourMode->setCurrentIndex(qMax(0, colourMode->findData(mainWindow->colorTheme())));
    });

    auto *style = new QComboBox;
    style->addItem(QStringLiteral("System default"), QStringLiteral("system"));
    for (const auto &key : mainWindow->availableUiStyles())
        style->addItem(mainWindow->uiStyleLabel(key), key);
    style->setCurrentIndex(qMax(0, style->findData(mainWindow->uiStyle(), Qt::UserRole,
                                                   Qt::MatchFixedString)));
    colours->addRow(QStringLiteral("Style"),
                    QStringLiteral("The look of buttons, menus, and other controls."), style,
                    QStringLiteral("ui feel widget style fusion"));
    connect(style, &QComboBox::activated, this, [mainWindow, style] {
        mainWindow->setUiStyle(style->currentData().toString());
    });
    auto *windowBorder = new ToggleSwitch;
    windowBorder->setChecked(mainWindow->windowBorders());
    colours->addRow(QStringLiteral("Window border"),
                         QStringLiteral("A thin outline around every window, so overlapping "
                                        "windows of the same colour stand apart."),
                         windowBorder, QStringLiteral("frame edge outline shadow separate"));
    connect(windowBorder, &QCheckBox::toggled, this,
            [mainWindow](bool enabled) { mainWindow->setWindowBorders(enabled); });
    auto *corners = new QComboBox;
    corners->addItem(QStringLiteral("Square"), 0);
    for (int radius = 2; radius <= 10; radius += 2)
        corners->addItem(QStringLiteral("%1 px").arg(radius), radius);
    corners->setCurrentIndex(qMax(0, corners->findData(mainWindow->cornerRadius())));
    colours->addRow(QStringLiteral("Rounded corners"),
                    QStringLiteral("Of tabs, lists, tables, cards and boxes. Buttons and fields keep the "
                                   "shape of the look, windows that of your desktop."),
                    corners, QStringLiteral("radius round corner square soft"));
    connect(corners, &QComboBox::activated, this, [mainWindow, corners] {
        mainWindow->setCornerRadius(corners->currentData().toInt());
    });

    auto *arrows = new QComboBox;
    for (const auto &[text, kind] : {std::pair{QStringLiteral("As the theme"), ListArrow::Kind::AsTheme}, std::pair{QStringLiteral("Triangle"), ListArrow::Kind::Triangle},
                                     std::pair{QStringLiteral("Pointed"), ListArrow::Kind::Pointed}, std::pair{QStringLiteral("Thin"), ListArrow::Kind::Thin}})
        arrows->addItem(text, int(kind));
    arrows->setCurrentIndex(qMax(0, arrows->findData(int(ListArrow::chosen()))));
    colours->addRow(QStringLiteral("List arrows"),
                    QStringLiteral("Open and close the lines of a list. Stays the same when you change the look."),
                    arrows, QStringLiteral("tree expand collapse folder triangle pointed thin"));
    connect(arrows, &QComboBox::activated, this, [mainWindow, arrows] {
        mainWindow->setListArrow(ListArrow::Kind(arrows->currentData().toInt()));
    });

    // Icons and text
    auto *iconsAndText = page->addCard(QStringLiteral("Interface: icons & text"));
    auto *iconTheme = new QComboBox;
    iconTheme->addItem(QStringLiteral("Built-in"), QString());
    for (const auto &theme : availableIconThemes())
        iconTheme->addItem(theme.second, theme.first);
    iconTheme->setCurrentIndex(qMax(0, iconTheme->findData(mainWindow->iconThemeChoice())));
    iconsAndText->addRow(QStringLiteral("Icon theme"),
                         QStringLiteral("Icons for the toolbar, menus, session tree, and SFTP file "
                                        "types."),
                         iconTheme, QStringLiteral("icons papirus breeze adwaita"));
    connect(iconTheme, &QComboBox::activated, this, [mainWindow, iconTheme] {
        mainWindow->setIconThemeChoice(iconTheme->currentData().toString());
    });

    auto *fontControls = new QWidget;
    auto *fontLayout = new QHBoxLayout(fontControls);
    fontLayout->setContentsMargins(0, 0, 0, 0);
    auto *useSystemFont = new ToggleSwitch(QStringLiteral("System"), fontControls);
    auto *fontFamily = new QFontComboBox(fontControls);
    fontFamily->setMaximumWidth(200);
    auto *fontSize = new QSpinBox(fontControls);
    fontSize->setRange(6, 48);
    fontSize->setSuffix(QStringLiteral(" pt"));
    const auto family = mainWindow->interfaceFontFamily();
    const int size = mainWindow->interfaceFontSize();
    useSystemFont->setChecked(family.isEmpty() && size == 0);
    fontFamily->setCurrentFont(QFont(family.isEmpty() ? mainWindow->systemFont().family() : family));
    fontSize->setValue(size > 0 ? size : mainWindow->systemFont().pointSize());
    fontLayout->addWidget(useSystemFont);
    fontLayout->addWidget(fontFamily);
    fontLayout->addWidget(fontSize);
    iconsAndText->addRow(QStringLiteral("Interface font"),
                         QStringLiteral("Menus, panels, and dialogs. Terminals have their own "
                                        "font, below."),
                         fontControls, QStringLiteral("text size font family"));
    auto applyFont = [mainWindow, useSystemFont, fontFamily, fontSize] {
        fontFamily->setEnabled(!useSystemFont->isChecked());
        fontSize->setEnabled(!useSystemFont->isChecked());
        if (useSystemFont->isChecked())
            mainWindow->setInterfaceFont(QString(), 0);
        else
            mainWindow->setInterfaceFont(fontFamily->currentFont().family(), fontSize->value());
    };
    fontFamily->setEnabled(!useSystemFont->isChecked());
    fontSize->setEnabled(!useSystemFont->isChecked());
    connect(useSystemFont, &QCheckBox::toggled, this, applyFont);
    connect(fontFamily, &QFontComboBox::currentFontChanged, this, applyFont);
    connect(fontSize, &QSpinBox::valueChanged, this, applyFont);

    // Terminal
    auto *terminal = page->addCard(QStringLiteral("Terminal: colours & font"));
    auto *editor = new TerminalAppearanceEditor(mainWindow->defaultTerminalAppearance(), false);
    editor->changed = [mainWindow, editor] {
        mainWindow->setDefaultTerminalAppearance(editor->value());
    };
    connect(mainWindow, &MainWindow::terminalBehaviourChanged, editor, [editor] { editor->updatePreview(); });
    terminal->addWideRow(editor, QStringLiteral("terminal colour scheme font size preview "
                                                "import"));
    auto *darkScheme = new QComboBox;
    darkScheme->addItem(QStringLiteral("Same as above"), QString());
    for (const auto &scheme : availableColorSchemes())
        darkScheme->addItem(scheme, scheme);
    darkScheme->setCurrentIndex(qMax(0, darkScheme->findData(mainWindow->darkTerminalColorScheme())));
    terminal->addRow(QStringLiteral("Colour scheme in dark mode"),
                     QStringLiteral("Used while the interface is dark; with the Automatic colour "
                                    "mode it switches with your operating system."),
                     darkScheme, QStringLiteral("terminal dark night automatic"));
    connect(darkScheme, &QComboBox::activated, this, [mainWindow, darkScheme] {
        mainWindow->setDarkTerminalColorScheme(darkScheme->currentData().toString());
    });
}

void PreferencesWindow::buildTerminalPage()
{
    auto *mainWindow = m_mainWindow;
    auto *page = addPage(QStringLiteral("terminal"), QStringLiteral("Behaviour"));
    // Every control edits one field and applies it to all open terminals.
    auto update = [mainWindow](auto change) {
        auto behaviour = mainWindow->terminalBehaviour();
        change(behaviour);
        mainWindow->setTerminalBehaviour(behaviour);
    };
    auto connectChoice = [this, update](QComboBox *box, QString TerminalBehaviour::*field) {
        connect(box, &QComboBox::activated, this, [update, box, field] {
            update([&](TerminalBehaviour &b) { b.*field = box->currentData().toString(); });
        });
    };
    auto connectToggle = [this, update](QCheckBox *box, bool TerminalBehaviour::*field) {
        connect(box, &QCheckBox::toggled, this, [update, field](bool on) {
            update([&](TerminalBehaviour &b) { b.*field = on; });
        });
    };
    const auto current = mainWindow->terminalBehaviour();

    auto *display = page->addCard(QStringLiteral("Cursor & display"));
    auto *cursor = choiceBox({{QStringLiteral("block"), QStringLiteral("Block")},
                              {QStringLiteral("underline"), QStringLiteral("Underline")},
                              {QStringLiteral("ibeam"), QStringLiteral("Bar")}},
                             current.cursorShape);
    display->addRow(QStringLiteral("Cursor shape"), QString(), cursor, QStringLiteral("caret"));
    connectChoice(cursor, &TerminalBehaviour::cursorShape);
    auto *blink = toggle(current.cursorBlinks);
    display->addRow(QStringLiteral("Blinking cursor"), QString(), blink, QStringLiteral("caret"));
    connectToggle(blink, &TerminalBehaviour::cursorBlinks);
    auto *scrollBar = choiceBox({{QStringLiteral("right"), QStringLiteral("Right")},
                                 {QStringLiteral("left"), QStringLiteral("Left")},
                                 {QStringLiteral("hidden"), QStringLiteral("Hidden")}},
                                current.scrollBar);
    display->addRow(QStringLiteral("Scroll bar"), QString(), scrollBar);
    connectChoice(scrollBar, &TerminalBehaviour::scrollBar);
    auto *padding = new QSpinBox;
    padding->setRange(0, 32);
    padding->setSuffix(QStringLiteral(" px"));
    padding->setValue(current.padding);
    display->addRow(QStringLiteral("Padding"), QStringLiteral("Space between the text and the "
                                                              "terminal's edges."),
                    padding, QStringLiteral("margin border"));
    connect(padding, &QSpinBox::valueChanged, this, [update](int value) {
        update([&](TerminalBehaviour &b) { b.padding = value; });
    });

    auto *readable = toggle(current.readableText);
    display->addRow(QStringLiteral("Readable text"),
                    QStringLiteral("Text hard to tell from its background, such as PowerShell's yellow on "
                                   "white, is drawn darker, or lighter on a dark background. Off: colours "
                                   "exactly as programs send them. Saved sessions can choose for "
                                   "themselves."),
                    readable, QStringLiteral("contrast colour color yellow white powershell legible"));
    connectToggle(readable, &TerminalBehaviour::readableText);

    auto *scrollback = page->addCard(QStringLiteral("Scrollback"));
    auto *lines = new QSpinBox;
    lines->setRange(0, 1000000);
    lines->setSingleStep(1000);
    lines->setSpecialValueText(QStringLiteral("Unlimited"));
    lines->setSuffix(QStringLiteral(" lines"));
    lines->setValue(current.scrollbackLines);
    scrollback->addRow(QStringLiteral("Lines kept"),
                       QStringLiteral("How much output you can scroll back to. 0 keeps "
                                      "everything (memory use grows with output)."),
                       lines, QStringLiteral("history buffer"));
    connect(lines, &QSpinBox::valueChanged, this, [update](int value) {
        update([&](TerminalBehaviour &b) { b.scrollbackLines = value; });
    });

    auto *mouse = page->addCard(QStringLiteral("Mouse, copy & paste"));
    addLinkRow(mouse, QStringLiteral("Selecting, copying, pasting, links"),
               QStringLiteral("The same in terminals and every other place of OpsRemote, on every system."),
               QStringLiteral("Workspace → Mouse & clipboard"), QStringLiteral("mouse"),
               QStringLiteral("copy on select paste middle right click word characters links multiline"));

    auto *dropping = page->addCard(QStringLiteral("Dropping files"));
    auto *uploadDropped = toggle(current.uploadDroppedFiles);
    dropping->addRow(QStringLiteral("Upload files dropped on a terminal"),
                     QStringLiteral("Files and folders dropped on a terminal go into the folder of the "
                                    "program in it, found when you drop them, after asking. Off, or "
                                    "with Shift held: their paths are typed, as before. Saved sessions "
                                    "can turn it on or off for themselves."),
                     uploadDropped, QStringLiteral("drag drop upload files folder paths"));
    connectToggle(uploadDropped, &TerminalBehaviour::uploadDroppedFiles);

    auto *notifications = page->addCard(QStringLiteral("Notifications"));
    auto *bell = choiceBox({{QStringLiteral("visual"), QStringLiteral("Flash the terminal")},
                            {QStringLiteral("sound"), QStringLiteral("Play the system sound")},
                            {QStringLiteral("none"), QStringLiteral("Nothing")}},
                           current.bell);
    notifications->addRow(QStringLiteral("Terminal bell"),
                          QStringLiteral("When a program rings the bell (for example Tab completion "
                                         "with nothing to complete). Flash: the terminal dims for a "
                                         "moment. A background tab is also marked, as for new output."),
                          bell, QStringLiteral("beep alert flash visual sound"));
    connectChoice(bell, &TerminalBehaviour::bell);
}

// On Workspace → Tabs; the settings are the terminals' (settings.yaml "behaviour:").
void PreferencesWindow::buildTabActivityCard(SettingsPage *page)
{
    auto *mainWindow = m_mainWindow;
    auto update = [mainWindow](auto change) {
        auto behaviour = mainWindow->terminalBehaviour();
        change(behaviour);
        mainWindow->setTerminalBehaviour(behaviour);
    };
    const auto current = mainWindow->terminalBehaviour();

    auto *card = page->addCard(QStringLiteral("Activity in background tabs"));
    // A dot as the tabs show it, beside the choice.
    auto *preview = new ActivityDot;
    preview->setToolTip(QStringLiteral("How a marked tab looks"));
    auto *style = choiceBox({{QStringLiteral("pulse"), QStringLiteral("Pulsing dot")},
                             {QStringLiteral("steady"), QStringLiteral("Steady dot")},
                             {QStringLiteral("text"), QStringLiteral("Title colour")},
                             {QStringLiteral("off"), QStringLiteral("Off")}},
                            current.markActivity ? current.activityStyle : QStringLiteral("off"));
    auto *styleRow = new QWidget;
    auto *styleLayout = new QHBoxLayout(styleRow);
    styleLayout->setContentsMargins(0, 0, 0, 0);
    styleLayout->addWidget(preview);
    styleLayout->addWidget(style);
    card->addRow(QStringLiteral("Mark background tabs"),
                 QStringLiteral("A tab that prints something while another is shown is marked until "
                                "you open it. Title colour does not show with Kvantum styles: they "
                                "colour tab titles themselves."),
                 styleRow, QStringLiteral("activity monitor tab highlight blink pulse dot"));

    // One colour: Automatic or Custom, and a swatch of the colour in use.
    // The swatch chooses a colour only with Custom; with Automatic it is
    // greyed out but still shows what OpsRemote picked.
    struct ColourRow
    {
        QWidget *row;
        ColourSwatch *swatch;
        QComboBox *source;
    };
    auto addColour = [&](const QString &label, const QString &description,
                         QColor TerminalBehaviour::*field) {
        auto *swatch = new ColourSwatch;
        auto *source = choiceBox({{QStringLiteral("auto"), QStringLiteral("Automatic")},
                                  {QStringLiteral("custom"), QStringLiteral("Custom")}},
                                 (current.*field).isValid() ? QStringLiteral("custom") : QStringLiteral("auto"));
        auto *row = new QWidget;
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(source);
        layout->addWidget(swatch);
        card->addRow(label, description, row, QStringLiteral("activity tab colour color"));
        connect(swatch, &QAbstractButton::clicked, this, [this, update, swatch, field] {
            const auto chosen = QColorDialog::getColor(swatch->colour(), this);
            if (chosen.isValid())
                update([&](TerminalBehaviour &b) { b.*field = chosen; });
        });
        // Custom starts from the colour in use; the swatch then changes it.
        connect(source, &QComboBox::activated, this, [update, source, swatch, field] {
            const bool custom = source->currentData().toString() == QStringLiteral("custom");
            const auto colour = custom ? swatch->colour() : QColor();
            update([&](TerminalBehaviour &b) { b.*field = colour; });
        });
        return ColourRow{row, swatch, source};
    };
    const auto first = addColour(QStringLiteral("Dot colour"),
                                 QStringLiteral("Also the title's colour with Title colour. "
                                                "Automatic: the accent colour of your look, or "
                                                "another one if the accent would be hard to see on "
                                                "the tab bar."),
                                 &TerminalBehaviour::activityColor);
    const auto second = addColour(QStringLiteral("Pulse colour"),
                                  QStringLiteral("The colour the dot fades into while it pulses. "
                                                 "Automatic: a faint dot colour."),
                                  &TerminalBehaviour::activityPulseColor);

    // Swatches, preview and what can be changed follow the settings.
    auto refresh = [mainWindow, preview, style, first, second] {
        const auto behaviour = mainWindow->terminalBehaviour();
        const auto [colour, pulse] = mainWindow->activityColors();
        const auto shown = behaviour.markActivity ? behaviour.activityStyle : QStringLiteral("off");
        for (const auto &[row, value, own] : {std::tuple{first, colour, behaviour.activityColor},
                                              std::tuple{second, pulse, behaviour.activityPulseColor}}) {
            row.swatch->setColour(value);
            row.swatch->setEnabled(own.isValid());
            row.swatch->setToolTip(own.isValid() ? QStringLiteral("Choose a colour")
                                                 : QStringLiteral("Chosen automatically; pick Custom "
                                                                  "to choose your own"));
            row.source->setCurrentIndex(row.source->findData(own.isValid() ? QStringLiteral("custom")
                                                                            : QStringLiteral("auto")));
        }
        first.row->setEnabled(shown != QStringLiteral("off"));
        second.row->setEnabled(shown == QStringLiteral("pulse"));
        preview->setColors(colour, pulse);
        preview->setPulsing(shown == QStringLiteral("pulse"));
        preview->setActive(shown == QStringLiteral("pulse") || shown == QStringLiteral("steady"));
    };
    refresh();
    connect(style, &QComboBox::activated, this, [update, style] {
        const auto chosen = style->currentData().toString();
        update([&](TerminalBehaviour &b) {
            b.markActivity = chosen != QStringLiteral("off");
            if (b.markActivity)
                b.activityStyle = chosen;
        });
    });
    // Also after a change of look, which changes the colours from the look.
    connect(mainWindow, &MainWindow::terminalBehaviourChanged, preview, refresh);
    connect(mainWindow, &MainWindow::appearanceChanged, preview,
            [preview, refresh] { LookChange::whenSettled(preview, preview, refresh); });
}

void PreferencesWindow::buildStartupPage()
{
    auto *mainWindow = m_mainWindow;
    auto *page = addPage(QStringLiteral("startup"), QStringLiteral("Startup & exit"));
    auto update = [mainWindow](auto change) {
        auto preferences = mainWindow->startupPreferences();
        change(preferences);
        mainWindow->setStartupPreferences(preferences);
    };
    auto connectToggle = [this, update](QCheckBox *box, bool StartupPreferences::*field) {
        connect(box, &QCheckBox::toggled, this, [update, field](bool on) {
            update([&](StartupPreferences &p) { p.*field = on; });
        });
    };
    const auto current = mainWindow->startupPreferences();

    auto *startup = page->addCard(QStringLiteral("When OpsRemote starts"));
    const QList<QPair<QString, QString>> startChoices{
        {QStringLiteral("nothing"), QStringLiteral("Show the session list")},
        {QStringLiteral("local"), QStringLiteral("Open a local terminal")},
        {QStringLiteral("restore"), QStringLiteral("Reopen the last tabs")}};
    auto *onStartup = choiceBox(startChoices, current.onStartup);
    startup->addRow(QStringLiteral("Open"),
                    QStringLiteral("Reopening asks for the vault password first when sessions "
                                   "need it."),
                    onStartup, QStringLiteral("restore session launch"));
    connect(onStartup, &QComboBox::activated, this, [update, onStartup] {
        update([&](StartupPreferences &p) { p.onStartup = onStartup->currentData().toString(); });
    });
    auto *remember = toggle(current.rememberWindow);
    startup->addRow(QStringLiteral("Remember window size and position"), QString(), remember,
                    QStringLiteral("geometry maximized"));
    connectToggle(remember, &StartupPreferences::rememberWindow);
    auto *single = toggle(current.singleInstance);
    startup->addRow(QStringLiteral("Run only one copy of OpsRemote"),
                    Platform::has(Platform::Feature::WaylandActivation)
                        ? QStringLiteral("Starting it again brings the open window to the front (on "
                                         "Wayland only with the next setting on).")
                        : QStringLiteral("Starting it again brings the open window to the front."),
                    single, QStringLiteral("instance single multiple second window"));
    connectToggle(single, &StartupPreferences::singleInstance);
    auto *activation = toggle(current.waylandActivation);
    startup->addRow(QStringLiteral("Bring windows to the front (Wayland)"),
                    QStringLiteral("Lets OpsRemote raise its windows, such as the open window when it "
                                   "is started again. On GNOME each time shows the busy pointer for "
                                   "several seconds, after most menus and dialogs. Applies after a "
                                   "restart."),
                    activation, QStringLiteral("activation raise focus busy cursor pointer wayland gnome"));
    connectToggle(activation, &StartupPreferences::waylandActivation);
    AvailabilityNote::otherSystem(activation, Platform::Feature::WaylandActivation);
    auto *taskbar = toggle(current.taskbarIcon);
    startup->addRow(QStringLiteral("Show the OpsRemote icon in the taskbar"),
                    QStringLiteral("Keeps a hidden launcher entry for this copy in your desktop's "
                                   "applications folder (%1.desktop, not listed in menus), so the "
                                   "taskbar and dock show OpsRemote's icon. Nothing is written when "
                                   "that folder is missing or read-only; off removes the entry.")
                        .arg(QLatin1String(DesktopEntry::Id)),
                    taskbar, QStringLiteral("icon taskbar dock desktop file launcher gear gnome kde"));
    connect(taskbar, &QAbstractButton::toggled, this, [update](bool on) {
        update([on](StartupPreferences &p) { p.taskbarIcon = on; });
        qInfo("Taskbar icon: %s", qUtf8Printable(DesktopEntry::update(on)));
    });
    AvailabilityNote::otherSystem(taskbar, Platform::Feature::DesktopEntry);

    auto *closing = page->addCard(QStringLiteral("When OpsRemote closes"));
    auto *exit = toggle(current.confirmExit);
    closing->addRow(QStringLiteral("Ask before exiting with open terminals"), QString(), exit,
                    QStringLiteral("confirm quit close"));
    connectToggle(exit, &StartupPreferences::confirmExit);

    page = addPage(QStringLiteral("tabs"), QStringLiteral("Tabs"));
    auto *tabs = page->addCard(QStringLiteral("General"));
    auto *title = choiceBox({{QStringLiteral("name"), QStringLiteral("Session name")},
                             {QStringLiteral("userhost"), QStringLiteral("user@host")},
                             {QStringLiteral("both"), QStringLiteral("Session name (user@host)")}},
                            current.tabTitle);
    tabs->addRow(QStringLiteral("Tab title"), QStringLiteral("Applies to newly opened tabs."),
                 title, QStringLiteral("label name"));
    connect(title, &QComboBox::activated, this, [update, title] {
        update([&](StartupPreferences &p) { p.tabTitle = title->currentData().toString(); });
    });
    auto *nextTo = toggle(current.newTabNextToCurrent);
    tabs->addRow(QStringLiteral("Open new tabs next to the current one"),
                 QStringLiteral("Otherwise new tabs open at the end."), nextTo,
                 QStringLiteral("position order"));
    connectToggle(nextTo, &StartupPreferences::newTabNextToCurrent);
    auto *duplicates = toggle(current.allowDuplicateSessionTabs);
    tabs->addRow(QStringLiteral("Allow the same saved session in multiple tabs"),
                 QStringLiteral("Off: opening an already-open saved session selects its tab. "
                                "On: every Open command creates an independent connection. "
                                "Applies to every session type."),
                 duplicates, QStringLiteral("duplicate same session multiple tabs connections"));
    connectToggle(duplicates, &StartupPreferences::allowDuplicateSessionTabs);

    auto *closeConnected = toggle(current.confirmCloseConnected);
    tabs->addRow(QStringLiteral("Ask before closing a connected SSH tab"), QString(),
                 closeConnected, QStringLiteral("confirm disconnect"));
    connectToggle(closeConnected, &StartupPreferences::confirmCloseConnected);
    buildTabActivityCard(page);

    // Workspace → Panes: the bar on each pane, and moving terminals.
    page = addPage(QStringLiteral("panes"), QStringLiteral("Panes"));
    auto *bar = page->addCard(QStringLiteral("Pane bar"));
    auto *strip = choiceBox({{QStringLiteral("top"), QStringLiteral("Top")},
                             {QStringLiteral("bottom"), QStringLiteral("Bottom")},
                             {QStringLiteral("off"), QStringLiteral("Off")}},
                            current.messageStrip);
    bar->addRow(QStringLiteral("Place"),
                 QStringLiteral("A bar at the top or bottom of each terminal and remote screen (each pane of a "
                                "split tab too) with its questions, messages and transfers. Every message also "
                                "goes to Messages at the bottom right, with where it came from. Off: no bars; "
                                "questions show inside the tab."),
                 strip, QStringLiteral("status notice message band strip bar top bottom pane"));
    auto *barMode = choiceBox({{QStringLiteral("fixed"), QStringLiteral("Always shown")},
                               {QStringLiteral("auto"), QStringLiteral("Only when needed")}},
                              current.messageBar);
    bar->addRow(QStringLiteral("Show the pane bar"),
                 QStringLiteral("Always shown: every pane keeps its bar, empty when there is nothing to say, so "
                                "nothing ever moves. Only when needed: the bar comes with a message, question or "
                                "transfer and goes again; it pushes a terminal down, and covers the top edge of a "
                                "remote screen (which keeps its size)."),
                 barMode, QStringLiteral("status bar fixed always auto push cover overlay"));
    barMode->setEnabled(current.messageStrip != QStringLiteral("off"));
    connect(strip, &QComboBox::activated, this, [update, strip, barMode] {
        update([&](StartupPreferences &p) { p.messageStrip = strip->currentData().toString(); });
        barMode->setEnabled(strip->currentData().toString() != QStringLiteral("off"));
    });
    connect(barMode, &QComboBox::activated, this, [update, barMode] {
        update([&](StartupPreferences &p) { p.messageBar = barMode->currentData().toString(); });
    });
    auto *parts = choiceBox({{QStringLiteral("fixed"), QStringLiteral("Fixed, with dividers")},
                             {QStringLiteral("used"), QStringLiteral("Only when used")}},
                            current.paneBarParts);
    bar->addRow(QStringLiteral("Parts of the bar"),
                QStringLiteral("Fixed: the handle, the message and the transfer each keep their own place, "
                               "between dividers, so nothing shifts when a transfer starts (on a narrow pane the "
                               "message gets about half the width). Only when used: the message takes the whole "
                               "width until a transfer starts."),
                parts, QStringLiteral("divider separator transfer message layout parts"));
    parts->setEnabled(current.messageStrip != QStringLiteral("off"));
    connect(parts, &QComboBox::activated, this, [update, parts] {
        update([&](StartupPreferences &p) { p.paneBarParts = parts->currentData().toString(); });
    });
    connect(strip, &QComboBox::activated, this,
            [strip, parts] { parts->setEnabled(strip->currentData().toString() != QStringLiteral("off")); });

    auto *moving = page->addCard(QStringLiteral("Moving terminals"));
    auto *move = toggle(current.moveTerminals);
    moving->addRow(QStringLiteral("Move terminals"),
                   QStringLiteral("Drag a terminal to another place in its tab, to another tab or to a tab of its "
                                  "own. Off: no handle, no grip and no Move menu; terminals stay where they are."),
                   move, QStringLiteral("move drag drop rearrange split handle grip"));
    auto *dragBy = choiceBox({{QStringLiteral("bar"), QStringLiteral("The whole bar")},
                              {QStringLiteral("handle"), QStringLiteral("Only the handle")}},
                             current.moveDragBy);
    moving->addRow(QStringLiteral("Drag a terminal by"),
                   QStringLiteral("The handle is the dots at the left end of the pane bar. With no bar (Off, or "
                                  "hidden while there is nothing to show), the grip at the terminal's top edge "
                                  "is used either way."),
                   dragBy, QStringLiteral("drag handle bar grip"));
    auto *click = choiceBox({{QStringLiteral("nothing"), QStringLiteral("Does nothing")},
                             {QStringLiteral("menu"), QStringLiteral("Opens the Move menu")}},
                            current.moveHandleClick);
    moving->addRow(QStringLiteral("Clicking the handle"),
                   QStringLiteral("The Move menu: Move to a New Tab, Move Next To a tab, and Pick Up and Move (the "
                                  "terminal follows the pointer, a click drops it, Esc cancels). The terminal's "
                                  "right-click menu has it too, under Move."),
                   click, QStringLiteral("click menu move pick up"));
    auto *pullOut = toggle(current.movePullTabs);
    moving->addRow(QStringLiteral("Pull tabs out of the tab strip"),
                   QStringLiteral("Pull a tab down out of the strip to move it whole (a split tab keeps its "
                                  "arrangement). Off: dragging a tab only reorders the tabs."),
                   pullOut, QStringLiteral("tab pull drag out strip"));
    auto *openHeld = toggle(current.moveOpenTab);
    moving->addRow(QStringLiteral("Open a tab held over while dragging"),
                   QStringLiteral("To drop the terminal into that tab's panes."), openHeld,
                   QStringLiteral("hover open tab switch"));
    auto *openAfter = new QSpinBox;
    openAfter->setRange(100, 3000);
    openAfter->setSingleStep(100);
    openAfter->setSuffix(QStringLiteral(" ms"));
    openAfter->setValue(current.moveOpenTabMs);
    moving->addRow(QStringLiteral("Open it after"), QString(), openAfter, QStringLiteral("delay wait hover"));
    const auto followMove = [=](bool on) {
        for (QWidget *row : {static_cast<QWidget *>(dragBy), static_cast<QWidget *>(click),
                             static_cast<QWidget *>(pullOut), static_cast<QWidget *>(openHeld)})
            row->setEnabled(on);
        openAfter->setEnabled(on && openHeld->isChecked());
    };
    followMove(current.moveTerminals);
    connect(move, &QCheckBox::toggled, this, followMove);
    connect(openHeld, &QCheckBox::toggled, this, [=](bool on) { openAfter->setEnabled(on && move->isChecked()); });
    connectToggle(move, &StartupPreferences::moveTerminals);
    connectToggle(pullOut, &StartupPreferences::movePullTabs);
    connectToggle(openHeld, &StartupPreferences::moveOpenTab);
    connect(dragBy, &QComboBox::activated, this, [update, dragBy] {
        update([&](StartupPreferences &p) { p.moveDragBy = dragBy->currentData().toString(); });
    });
    connect(click, &QComboBox::activated, this, [update, click] {
        update([&](StartupPreferences &p) { p.moveHandleClick = click->currentData().toString(); });
    });
    connect(openAfter, &QSpinBox::valueChanged, this,
            [update](int ms) { update([&](StartupPreferences &p) { p.moveOpenTabMs = ms; }); });

    buildMouseClipboardPage();
}

// Workspace → Mouse and clipboard: selecting, copying and pasting, the same
// in terminals, on every system (clipboard.h); other fields behave as the
// system does.
void PreferencesWindow::buildMouseClipboardPage()
{
    auto *mainWindow = m_mainWindow;
    auto *page = addPage(QStringLiteral("mouse"), QStringLiteral("Mouse & clipboard"));
    auto update = [mainWindow](auto change) {
        auto preferences = mainWindow->mouseClipboardPreferences();
        change(preferences);
        mainWindow->setMouseClipboardPreferences(preferences);
    };
    auto connectToggle = [this, update](QCheckBox *box, bool MouseClipboardPreferences::*field) {
        connect(box, &QCheckBox::toggled, this, [update, field](bool on) {
            update([&](MouseClipboardPreferences &p) { p.*field = on; });
        });
    };
    auto connectChoice = [this, update](QComboBox *box, QString MouseClipboardPreferences::*field) {
        connect(box, &QComboBox::activated, this, [update, box, field] {
            update([&](MouseClipboardPreferences &p) { p.*field = box->currentData().toString(); });
        });
    };
    const auto current = mainWindow->mouseClipboardPreferences();

    auto *copying = page->addCard(QStringLiteral("Selecting & copying"));
    // Faded, like the explanations under every setting.
    copying->addWideRow(secondaryLabel(QStringLiteral(
        "These settings are for terminals. Every other field of OpsRemote (the Files path, the "
        "session window, Preferences, search boxes) selects, copies and pastes as on any other "
        "program of this system."), nullptr), QStringLiteral("text fields clipboard system"));
    auto *doubleClick = choiceBox({{QStringLiteral("word-characters"), QStringLiteral("Words with these characters too")},
                                   {QStringLiteral("letters"), QStringLiteral("Letters and digits only")}},
                                  current.doubleClick);
    copying->addRow(QStringLiteral("Double-click selects"),
                    QStringLiteral("In terminals. With the characters below, paths, "
                                   "web addresses and user@host are one word."),
                    doubleClick, QStringLiteral("double click word selection"));
    connectChoice(doubleClick, &MouseClipboardPreferences::doubleClick);
    auto *wordChars = new QLineEdit(current.wordCharacters);
    wordChars->setMaximumWidth(200);
    copying->addRow(QStringLiteral("Word characters"),
                    QStringLiteral("Characters a double-click keeps in a word, besides letters and digits."),
                    wordChars, QStringLiteral("double click selection path url"));
    connect(wordChars, &QLineEdit::editingFinished, this, [update, wordChars] {
        update([&](MouseClipboardPreferences &p) { p.wordCharacters = wordChars->text(); });
    });
    wordChars->setEnabled(current.doubleClick != QStringLiteral("letters"));
    connect(doubleClick, &QComboBox::activated, wordChars, [doubleClick, wordChars] {
        wordChars->setEnabled(doubleClick->currentData().toString() != QStringLiteral("letters"));
    });
    auto *copyOnSelect = toggle(current.copyOnSelect);
    copying->addRow(QStringLiteral("Copy on select"),
                    QStringLiteral("Text selected in a terminal also goes to the clipboard when you "
                                   "finish selecting, like PuTTY."),
                    copyOnSelect, QStringLiteral("clipboard selection putty"));
    connectToggle(copyOnSelect, &MouseClipboardPreferences::copyOnSelect);

    auto *pasting = page->addCard(QStringLiteral("Pasting"));
    auto *paste = choiceBox({{QStringLiteral("newest"), QStringLiteral("The newest")},
                             {QStringLiteral("clipboard"), QStringLiteral("Always the clipboard")},
                             {QStringLiteral("system"), QStringLiteral("System standard")}},
                            current.paste);
    pasting->addRow(QStringLiteral("Paste"),
                    QStringLiteral("What every paste gives (middle-click, right-click, Ctrl+Shift+V, the "
                                   "menu), in terminals. The newest: your last selection "
                                   "in OpsRemote or your last copy in any program, whichever came last. "
                                   "System standard: on Linux middle-click pastes the selection, the rest "
                                   "the clipboard."),
                    paste, QStringLiteral("clipboard selection primary newest middle"));
    connectChoice(paste, &MouseClipboardPreferences::paste);
    auto *otherPrograms = toggle(current.otherProgramsSelection);
    pasting->addRow(QStringLiteral("Selections in other programs count too"),
                    QStringLiteral("With The newest: text only selected (not copied) in another program "
                                   "counts as well. Off: reading a web page does not change what you paste."),
                    otherPrograms, QStringLiteral("primary selection linux browser"));
    connectToggle(otherPrograms, &MouseClipboardPreferences::otherProgramsSelection);
    otherPrograms->setEnabled(current.paste == QStringLiteral("newest"));
    connect(paste, &QComboBox::activated, otherPrograms, [paste, otherPrograms] {
        otherPrograms->setEnabled(Platform::has(Platform::Feature::SelectionClipboard) && paste->currentData().toString() == QStringLiteral("newest"));
    });
    AvailabilityNote::otherSystem(otherPrograms, Platform::Feature::SelectionClipboard);

    auto *buttons = page->addCard(QStringLiteral("Mouse buttons"));
    auto *rightClick = choiceBox({{QStringLiteral("menu"), QStringLiteral("Show menu")},
                                  {QStringLiteral("paste"), QStringLiteral("Paste")},
                                  {QStringLiteral("none"), QStringLiteral("Nothing")}},
                                 current.rightClick);
    buttons->addRow(QStringLiteral("Right-click"),
                    QStringLiteral("In terminals. Shift+right-click does the other: the "
                                   "menu, or with the menu set, a paste."),
                    rightClick, QStringLiteral("context menu mouse button putty mobaxterm"));
    connectChoice(rightClick, &MouseClipboardPreferences::rightClick);
    auto *middleClick = choiceBox({{QStringLiteral("paste"), QStringLiteral("Paste")},
                                   {QStringLiteral("menu"), QStringLiteral("Show menu")},
                                   {QStringLiteral("none"), QStringLiteral("Nothing")}},
                                  current.middleClick);
    buttons->addRow(QStringLiteral("Middle-click"),
                    QStringLiteral("In terminals. Programs that use the mouse (vim, mc) "
                                   "still get the click unless Shift is held."),
                    middleClick, QStringLiteral("middle mouse button wheel paste"));
    connectChoice(middleClick, &MouseClipboardPreferences::middleClick);
    auto *closesTab = toggle(current.middleClickClosesTab);
    buttons->addRow(QStringLiteral("Middle-click closes a tab"), QString(), closesTab,
                    QStringLiteral("mouse wheel button tab"));
    connectToggle(closesTab, &MouseClipboardPreferences::middleClickClosesTab);
    auto *wheel = choiceBox({{QStringLiteral("focused"), QStringLiteral("Only after clicking the field")},
                             {QStringLiteral("always"), QStringLiteral("Always")},
                             {QStringLiteral("never"), QStringLiteral("Never")}},
                            current.wheelOnFields);
    buttons->addRow(QStringLiteral("Mouse wheel changes drop-down lists and number fields"),
                    QStringLiteral("In Preferences, the session window, and every other window. Only "
                                   "after clicking: scrolling over a field that is not selected scrolls "
                                   "the page, so a choice does not change by accident. Never: change "
                                   "them with a click or the keyboard."),
                    wheel, QStringLiteral("scroll wheel combo box spin accident change select"));
    connectChoice(wheel, &MouseClipboardPreferences::wheelOnFields);

    auto *lines = page->addCard(QStringLiteral("Pasting several lines"));
    auto *confirmPaste = toggle(current.confirmMultilinePaste);
    lines->addRow(QStringLiteral("Confirm multi-line paste"),
                  QStringLiteral("Asks first, so a pasted script does not run line by line by accident. "
                                 "Also for commands of several lines sent from the Commands tab. Saved "
                                 "sessions can turn it on or off for themselves."),
                  confirmPaste, QStringLiteral("safety clipboard confirm multiline commands snippets"));
    connectToggle(confirmPaste, &MouseClipboardPreferences::confirmMultilinePaste);
    auto *editPaste = toggle(current.editMultilinePaste);
    lines->addRow(QStringLiteral("Start in editing mode"),
                  QStringLiteral("The window that asks before several lines opens with its text "
                                 "editable, so you can change it before it is pasted or sent."),
                  editPaste, QStringLiteral("edit change multiline paste confirm commands"));
    connectToggle(editPaste, &MouseClipboardPreferences::editMultilinePaste);
    // Editing happens in the asking window: only while it asks.
    editPaste->setEnabled(current.confirmMultilinePaste);
    connect(confirmPaste, &QCheckBox::toggled, editPaste, &QWidget::setEnabled);
    auto *lineByLine = toggle(current.pasteLineByLine);
    lines->addRow(QStringLiteral("Send line by line"),
                  QStringLiteral("Off: a paste goes as one block and waits for Enter, where the shell "
                                 "supports it. On: each line runs as it arrives, as if typed. That avoids "
                                 "the garbled last line of long pastes on servers such as RHEL 9 and 10, "
                                 "but tabs are lost, and a command that asks something takes the next "
                                 "lines as its answer. The window that asks offers it for each paste, and "
                                 "saved sessions can turn it on or off for themselves."),
                  lineByLine, QStringLiteral("bracketed paste block multiline script heredoc eof squeezed"));
    connectToggle(lineByLine, &MouseClipboardPreferences::pasteLineByLine);
    auto *trim = toggle(current.trimPastedNewlines);
    lines->addRow(QStringLiteral("Remove trailing newlines when pasting"),
                  QStringLiteral("A pasted command waits for Enter instead of running."), trim,
                  QStringLiteral("clipboard"));
    connectToggle(trim, &MouseClipboardPreferences::trimPastedNewlines);

    auto *linksCard = page->addCard(QStringLiteral("Links"));
    auto *links = choiceBox({{QStringLiteral("ctrl-click"), QStringLiteral("Open with Ctrl+click or the menu")},
                             {QStringLiteral("menu"), QStringLiteral("Open from the menu only")},
                             {QStringLiteral("off"), QStringLiteral("Off")}},
                            current.links);
    linksCard->addRow(QStringLiteral("Links in terminal output"),
                      QStringLiteral("Web addresses and links programs print are underlined when the "
                                     "mouse is over them, and open in your browser. Off: not recognised. "
                                     "Saved sessions can turn them on or off for themselves."),
                      links, QStringLiteral("url hyperlink browser osc8 ctrl click open"));
    connectChoice(links, &MouseClipboardPreferences::links);

    auto *remote = page->addCard(QStringLiteral("Remote desktops clipboard & file transfers"));
    addLinkRow(remote, QStringLiteral("Clipboard of RDP sessions"),
               QStringLiteral("Sharing clipboard text and files with the remote computer."),
               QStringLiteral("Connections → RDP"), QStringLiteral("rdp"),
               QStringLiteral("rdp clipboard share files"),
               {QStringLiteral("Share clipboard text"), QStringLiteral("Share files through the clipboard")});
    addLinkRow(remote, QStringLiteral("Clipboard of VNC sessions"),
               QStringLiteral("Sharing clipboard text with the remote computer."),
               QStringLiteral("Connections → VNC"), QStringLiteral("vnc"),
               QStringLiteral("vnc clipboard share"), {QStringLiteral("Share clipboard text")});
    addLinkRow(remote, QStringLiteral("Copying files in the Files panel"),
               QStringLiteral("Copy, paste and drag files between this computer and a server: where "
                              "downloads go, uploads under a temporary name, and what happens when a "
                              "file already exists."),
               QStringLiteral("Network → Files & transfers"), QStringLiteral("sftp"),
               QStringLiteral("files copy paste drag drop upload download sftp ftp"),
               {QStringLiteral("Downloads"), QStringLiteral("Uploads"),
                QStringLiteral("When a file already exists")});
}

void PreferencesWindow::buildShortcutsPage()
{
    auto *mainWindow = m_mainWindow;
    auto *page = addPage(QStringLiteral("shortcuts"), QStringLiteral("Keyboard shortcuts"));

    auto *general = page->addCard();
    auto *conflicts = secondaryLabel(QString(), nullptr);
    conflicts->setStyleSheet(QStringLiteral("color: palette(highlight); font-weight: bold;"));
    auto *resetAll = new QPushButton(QStringLiteral("Reset all"));
    general->addRow(QStringLiteral("Shortcuts"),
                    QStringLiteral("Click a shortcut and press the new keys. Terminal shortcuts "
                                   "use Shift so that Ctrl+C and the like still reach the remote "
                                   "program."),
                    resetAll, QStringLiteral("keys keyboard bindings hotkeys"));
    general->addWideRow(conflicts, QStringLiteral("keys keyboard bindings hotkeys conflict"));
    conflicts->hide();

    QHash<QString, QKeySequenceEdit *> editors;
    QMap<QString, SettingsCard *> cards;
    for (const auto &definition : shortcutDefinitions()) {
        auto *&card = cards[definition.category];
        if (!card)
            card = page->addCard(definition.category);
        if (definition.fixed) {
            auto *key = secondaryLabel(definition.defaultKey.toString(QKeySequence::NativeText), nullptr);
            key->setToolTip(QStringLiteral("This key cannot be changed."));
            card->addRow(definition.label, QString(), key,
                         definition.category + QStringLiteral(" shortcut keys ")
                             + definition.defaultKey.toString(QKeySequence::NativeText));
            continue;
        }
        auto *controls = new QWidget;
        auto *layout = new QHBoxLayout(controls);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *editor = new QKeySequenceEdit(mainWindow->shortcuts().value(definition.id), controls);
        editor->setMaximumSequenceLength(1);
        editor->setClearButtonEnabled(true);
        editor->setMinimumWidth(170);
        auto *reset = new QToolButton(controls);
        followIcons(reset, [reset] { reset->setIcon(themedIcon(QStringLiteral("edit-undo"), QStyle::SP_BrowserReload)); });
        reset->setToolTip(QStringLiteral("Default: %1").arg(
            definition.defaultKey.toString(QKeySequence::NativeText)));
        layout->addWidget(editor);
        layout->addWidget(reset);
        card->addRow(definition.label, QString(), controls,
                     definition.category + QStringLiteral(" shortcut keys ")
                         + definition.defaultKey.toString(QKeySequence::NativeText));
        editors.insert(definition.id, editor);
        connect(reset, &QToolButton::clicked, editor, [editor, key = definition.defaultKey] {
            editor->setKeySequence(key);
            emit editor->editingFinished();
        });
    }

    // Saves every editor and lists keys used twice.
    auto apply = [mainWindow, editors, conflicts] {
        QHash<QString, QKeySequence> shortcuts;
        QHash<QKeySequence, QStringList> users;
        for (const auto &definition : shortcutDefinitions()) {
            if (definition.fixed)
                continue;
            const auto key = editors.value(definition.id)->keySequence();
            shortcuts.insert(definition.id, key);
            if (!key.isEmpty())
                users[key].append(definition.label);
        }
        QStringList clashes;
        for (auto it = users.cbegin(); it != users.cend(); ++it) {
            if (it.value().size() > 1)
                clashes.append(QStringLiteral("%1 is used by %2")
                                   .arg(it.key().toString(QKeySequence::NativeText),
                                        it.value().join(QStringLiteral(" and "))));
        }
        conflicts->setText(clashes.join(QLatin1Char('\n')));
        conflicts->setVisible(!clashes.isEmpty());
        mainWindow->setShortcuts(shortcuts);
    };
    for (auto *editor : std::as_const(editors)) {
        connect(editor, &QKeySequenceEdit::editingFinished, this, apply);
        connect(editor, &QKeySequenceEdit::keySequenceChanged, this, [editor, apply] {
            if (editor->keySequence().isEmpty())
                apply();
        });
    }
    connect(resetAll, &QPushButton::clicked, this, [editors, apply] {
        for (const auto &definition : shortcutDefinitions())
            if (!definition.fixed)
                editors.value(definition.id)->setKeySequence(definition.defaultKey);
        apply();
    });
}

// Edits one preferences struct of MainWindow: get, change a copy, set.
#define PREFERENCE_UPDATER(Type, getter, setter)                                    \
    [mainWindow = m_mainWindow](auto change) {                                      \
        Type value = mainWindow->getter();                                          \
        change(value);                                                              \
        mainWindow->setter(value);                                                  \
    }

namespace {
// Connects common controls to one field through an updater.
template <typename Type, typename Updater>
void bindToggle(QObject *context, QCheckBox *box, Updater update, bool Type::*field)
{
    QObject::connect(box, &QCheckBox::toggled, context,
                     [update, field](bool on) { update([&](Type &v) { v.*field = on; }); });
}

template <typename Type, typename Updater>
void bindSpin(QObject *context, QSpinBox *box, Updater update, int Type::*field)
{
    QObject::connect(box, &QSpinBox::valueChanged, context,
                     [update, field](int value) { update([&](Type &v) { v.*field = value; }); });
}

template <typename Type, typename Updater>
void bindChoice(QObject *context, QComboBox *box, Updater update, QString Type::*field)
{
    QObject::connect(box, &QComboBox::activated, context, [update, field, box] {
        update([&](Type &v) { v.*field = box->currentData().toString(); });
    });
}

QSpinBox *spinBox(int minimum, int maximum, int value, const QString &suffix,
                  const QString &zeroText = QString())
{
    auto *box = new QSpinBox;
    box->setRange(minimum, maximum);
    box->setSuffix(suffix);
    if (!zeroText.isEmpty())
        box->setSpecialValueText(zeroText);
    box->setValue(value);
    return box;
}

// A path field with a Browse… button; folder or file.
QWidget *pathPicker(const QString &value, const QString &placeholder, bool folder,
                    std::function<void(const QString &)> changed)
{
    auto *widget = new QWidget;
    auto *layout = new QHBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *edit = new QLineEdit(QDir::toNativeSeparators(value), widget);
    edit->setPlaceholderText(placeholder);
    edit->setClearButtonEnabled(true);
    edit->setMinimumWidth(220);
    auto *browse = new QPushButton(QStringLiteral("Browse…"), widget);
    layout->addWidget(edit);
    layout->addWidget(browse);
    QObject::connect(edit, &QLineEdit::editingFinished, widget,
                     [edit, changed] { changed(QDir::fromNativeSeparators(edit->text().trimmed())); });
    QObject::connect(browse, &QPushButton::clicked, widget, [widget, edit, folder, changed] {
        const auto start = edit->text().isEmpty() ? QDir::homePath() : edit->text();
        const auto chosen = folder ? FileDialogs::existingDirectory(widget, QString(), start)
                                   : FileDialogs::openFileName(widget, QString(), start);
        if (chosen.isEmpty())
            return;
        edit->setText(QDir::toNativeSeparators(chosen));
        changed(chosen);
    });
    return widget;
}

// "Wait before reconnecting" and "Tries" (reconnect.h), the same rows on every
// session type's tab, greyed out while its "Reconnect automatically" is off.
// A session type's reconnecting (reconnect.h), the same on every page: the
// switch, then Wait and Tries, usable while it is on; change edits the
// saved value.
using ReconnectChange = std::function<void(const std::function<void(ReconnectOptions &)> &)>;
void addReconnectPreferenceRows(SettingsCard *card, const ReconnectOptions &current, const QString &description,
                                const QString &keywords, const ReconnectChange &change)
{
    auto *enabled = toggle(current.autoReconnect == 1);
    card->addRow(QStringLiteral("Reconnect automatically"), description, enabled, keywords);
    QObject::connect(enabled, &QCheckBox::toggled, card, [change](bool on) {
        change([on](ReconnectOptions &o) { o.autoReconnect = on ? 1 : 0; });
    });
    const auto setDelay = [change](int v) { change([v](ReconnectOptions &o) { o.delay = v; }); };
    const auto setAttempts = [change](int v) { change([v](ReconnectOptions &o) { o.attempts = v; }); };
    const int delay = current.delay;
    const int attempts = current.attempts;
    auto *delayBox = reconnectDelayBox(delay);
    card->addRow(QStringLiteral("Wait before reconnecting"), QString(), delayBox,
                 QStringLiteral("reconnect retry delay wait"));
    auto *attemptsBox = reconnectAttemptsBox(attempts);
    card->addRow(QStringLiteral("Tries"),
                 QStringLiteral("How many times it tries before giving up; 0 keeps trying."),
                 attemptsBox, QStringLiteral("reconnect retry attempts tries forever"));
    QObject::connect(delayBox, &QSpinBox::valueChanged, card, setDelay);
    QObject::connect(attemptsBox, &QSpinBox::valueChanged, card, setAttempts);
    for (QWidget *box : {static_cast<QWidget *>(delayBox), static_cast<QWidget *>(attemptsBox)}) {
        box->setEnabled(enabled->isChecked());
        QObject::connect(enabled, &QCheckBox::toggled, box, &QWidget::setEnabled);
    }
}

// Trusted host keys in settings/known_hosts: host, key type, and the line.
struct KnownHost
{
    QString hosts;
    QString keyType;
    QString line;
};

QString knownHostsPath()
{
    return portableFilePath(QStringLiteral("settings/known_hosts"));
}

QList<KnownHost> readKnownHosts()
{
    QList<KnownHost> hosts;
    QFile file(knownHostsPath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return hosts;
    while (!file.atEnd()) {
        const auto line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const auto fields = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (fields.size() < 3)
            continue;
        const bool hashed = fields[0].startsWith(QStringLiteral("|1|"));
        hosts.append({hashed ? QStringLiteral("(hashed host name)") : fields[0], fields[1], line});
    }
    return hosts;
}

bool writeKnownHosts(const QList<KnownHost> &hosts)
{
    QSaveFile file(knownHostsPath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    for (const auto &host : hosts)
        file.write(host.line.toUtf8() + '\n');
    return file.commit();
}

QTableWidget *editorTable(const QStringList &headers)
{
    auto *table = new QTableWidget(0, headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    showRows(table); // five rows, more scroll
    return table;
}
}

void PreferencesWindow::buildSshPage()
{
    auto *page = addPage(QStringLiteral("ssh"), QStringLiteral("SSH"));
    auto update = PREFERENCE_UPDATER(SshPreferences, sshPreferences, setSshPreferences);
    const auto current = m_mainWindow->sshPreferences();

    auto *connection = page->addCard(QStringLiteral("Connecting"));
    auto *timeout = spinBox(3, 300, current.connectTimeout, QStringLiteral(" s"));
    connection->addRow(QStringLiteral("Connection timeout"),
                       QStringLiteral("How long to wait for a server before giving up."), timeout);
    bindSpin(this, timeout, update, &SshPreferences::connectTimeout);
    auto *keepalive = spinBox(0, 3600, current.keepaliveSeconds, QStringLiteral(" s"),
                              QStringLiteral("Off"));
    connection->addRow(QStringLiteral("Keepalive interval"),
                       QStringLiteral("Sends a small packet while idle, so routers and firewalls "
                                      "do not drop the connection."),
                       keepalive, QStringLiteral("idle timeout nat"));
    bindSpin(this, keepalive, update, &SshPreferences::keepaliveSeconds);
    auto *compression = toggle(current.compression);
    connection->addRow(QStringLiteral("Compression"),
                       QStringLiteral("Helps on slow links; costs a little CPU on fast ones."),
                       compression, QStringLiteral("zlib slow"));
    bindToggle(this, compression, update, &SshPreferences::compression);
    auto *terminalType = choiceBox({{QStringLiteral("xterm-256color"), QStringLiteral("xterm-256color")},
                                    {QStringLiteral("xterm"), QStringLiteral("xterm")},
                                    {QStringLiteral("linux"), QStringLiteral("linux")},
                                    {QStringLiteral("vt100"), QStringLiteral("vt100")}},
                                   current.terminalType);
    connection->addRow(QStringLiteral("Terminal type"),
                       QStringLiteral("Reported to the server as TERM. Try xterm on very old "
                                      "systems."),
                       terminalType, QStringLiteral("TERM emulation"));
    bindChoice(this, terminalType, update, &SshPreferences::terminalType);

    auto *reconnect = page->addCard(QStringLiteral("Dropped connections"));
    addReconnectPreferenceRows(reconnect, current.reconnect,
                               QStringLiteral("When a connection drops (not when you log out). SFTP and SCP "
                                              "file tabs too."),
                               QStringLiteral("retry"), [update](const auto &edit) {
                                   update([&edit](SshPreferences &p) { edit(p.reconnect); });
                               });

    auto *browser = page->addCard(QStringLiteral("File browser"));
    auto *follow = toggle(current.followTerminalFolder);
    browser->addRow(QStringLiteral("Follow the terminal's folder"),
                    QStringLiteral("Off by default. Sets the default for new SSH tabs: after each "
                                   "command, the Files pane can show the remote shell's folder. "
                                   "Saved sessions can explicitly enable or disable this. "
                                   "Right-click a terminal or its Files pane to change the current tab."),
                    follow, QStringLiteral("sftp cd directory cwd sync follow"));
    bindToggle(this, follow, update, &SshPreferences::followTerminalFolder);
    auto *fileTransfer = choiceBox(sshFileTransferChoices(), current.fileTransfer);
    browser->addRow(QStringLiteral("File transfer"),
                    QStringLiteral("How the file browser reaches a server's files. SCP suits devices "
                                   "without SFTP (routers, switches, appliances). Sessions can "
                                   "choose their own."),
                    fileTransfer, QStringLiteral("sftp scp protocol files router switch"));
    connect(fileTransfer, &QComboBox::activated, this, [update, fileTransfer] {
        update([&](SshPreferences &preferences) {
            preferences.fileTransfer = fileTransfer->currentData().toString();
        });
    });

    auto *keys = page->addCard(QStringLiteral("Keys"));
    auto *publicKeys = toggle(current.tryPublicKeys);
    keys->addRow(QStringLiteral("Use my SSH keys and agent"),
                 QStringLiteral("Tries the keys in your .ssh folder and the SSH agent before "
                                "asking for a password."),
                 publicKeys, QStringLiteral("public key authentication agent id_ed25519 id_rsa"));
    bindToggle(this, publicKeys, update, &SshPreferences::tryPublicKeys);
    auto *forwardAgent = toggle(current.forwardAgent);
    keys->addRow(QStringLiteral("Forward my SSH agent"),
                 QStringLiteral("Servers can use your local keys to log on further (ssh -A). "
                                "Only for servers you trust; sessions can turn it on or off."),
                 forwardAgent, QStringLiteral("agent forwarding -A"));
    bindToggle(this, forwardAgent, update, &SshPreferences::forwardAgent);
    auto *forwardX11 = toggle(current.forwardX11);
    keys->addRow(QStringLiteral("Forward X11"),
                 QStringLiteral("Graphical programs started on servers show on this computer "
                                "(ssh -Y). Needs a local X server; on Windows VcXsrv or Xming, on macOS XQuartz. "
                                "Only for servers you trust; sessions can turn it on or off."),
                 forwardX11, QStringLiteral("x11 xorg display gui -X -Y vcxsrv xming xquartz"));
    bindToggle(this, forwardX11, update, &SshPreferences::forwardX11);
    AvailabilityNote::beside(forwardX11, &LocalResources::x11Problem, [forwardX11](bool available) {
        forwardX11->setEnabled(available || forwardX11->isChecked());
    }, AvailabilityNote::Run::Background);
    auto *agent = choiceBox({{QStringLiteral("auto"), QStringLiteral("Automatic")},
                             {QStringLiteral("openssh"), QStringLiteral("OpenSSH agent")},
                             {QStringLiteral("pageant"), QStringLiteral("Pageant (PuTTY)")}},
                            current.agent);
    keys->addRow(QStringLiteral("SSH agent"),
                 QStringLiteral("Which agent forwarded requests go to. Automatic uses the Windows "
                                "OpenSSH agent when it runs, otherwise Pageant."),
                 agent, QStringLiteral("pageant putty agent openssh"));
    bindChoice(this, agent, update, &SshPreferences::agent);
    AvailabilityNote::otherSystem(agent, Platform::Feature::PageantAgent);
    keys->addRow(QStringLiteral("Extra private key"),
                 QStringLiteral("Tried first. Keep it next to the program (for example in "
                                "settings/) to carry it with you. Keys with a passphrase are not "
                                "supported yet."),
                 pathPicker(current.identityFile, QStringLiteral("None"), false,
                            [update](const QString &path) {
                                update([&](SshPreferences &v) { v.identityFile = path; });
                            }),
                 QStringLiteral("identity file key pem"));

    // Known hosts manager
    auto *knownHosts = page->addCard(QStringLiteral("Trusted host keys"));
    auto *table = editorTable({QStringLiteral("Host"), QStringLiteral("Key type")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto reload = [table] {
        const auto hosts = readKnownHosts();
        table->setRowCount(0);
        for (const auto &host : hosts) {
            const int row = table->rowCount();
            table->insertRow(row);
            table->setItem(row, 0, new QTableWidgetItem(host.hosts));
            table->setItem(row, 1, new QTableWidgetItem(host.keyType));
            table->item(row, 0)->setData(Qt::UserRole, host.line);
            table->item(row, 0)->setToolTip(host.line.left(200));
        }
        table->resizeColumnToContents(0);
    };
    reload();
    auto *buttons = new QWidget;
    auto *buttonLayout = new QHBoxLayout(buttons);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    auto *remove = new QPushButton(QStringLiteral("Forget selected"), buttons);
    auto *refresh = new QPushButton(QStringLiteral("Refresh"), buttons);
    buttonLayout->addWidget(remove);
    buttonLayout->addWidget(refresh);
    knownHosts->addRow(QStringLiteral("Servers you trusted"),
                       QStringLiteral("Forget a server after it was reinstalled, so its new key is "
                                      "offered again instead of the \"key changed\" warning."),
                       buttons, QStringLiteral("known_hosts fingerprint host key"));
    auto *box = new TableBox(table, TableBox::Rows::Settings);
    new PanelMenu(table);
    knownHosts->addWideRow(box, QStringLiteral("known_hosts fingerprint host key trusted"));
    connect(refresh, &QPushButton::clicked, this, reload);
    connect(remove, &QPushButton::clicked, this, [this, table, reload] {
        QSet<QString> lines;
        for (const auto *item : table->selectedItems())
            lines.insert(table->item(item->row(), 0)->data(Qt::UserRole).toString());
        if (lines.isEmpty())
            return;
        if (QMessageBox::question(this, QStringLiteral("Forget Host Keys"),
                                  QStringLiteral("Forget %1 trusted host key(s)? You will be asked "
                                                 "to confirm these servers again.")
                                      .arg(lines.size()))
            != QMessageBox::Yes)
            return;
        auto hosts = readKnownHosts();
        hosts.removeIf([&](const KnownHost &host) { return lines.contains(host.line); });
        if (!writeKnownHosts(hosts))
            QMessageBox::warning(this, QStringLiteral("Forget Host Keys"),
                                 QStringLiteral("Could not write %1.")
                                     .arg(QDir::toNativeSeparators(knownHostsPath())));
        reload();
    });
}

// Login scripts and triggers: on or off, and triggers for every tab.
void PreferencesWindow::buildAutomationPage()
{
    auto *page = addPage(QStringLiteral("automation"), QStringLiteral("Automation"));
    const auto current = loadAutomationPreferences();
    // Saved at once, like the other pages; tabs opened later use it.
    const auto update = [](const std::function<void(AutomationPreferences &)> &change) {
        auto value = loadAutomationPreferences();
        change(value);
        saveAutomationPreferences(value);
    };
    auto *scripts = page->addCard(QStringLiteral("Login scripts"));
    auto *scriptsOn = toggle(current.loginScripts);
    scripts->addRow(QStringLiteral("Run login scripts"),
                    QStringLiteral("After connecting, a session's login script waits for each text "
                                   "(a prompt, a menu) and types the answer. Set them on the "
                                   "Automation tab of a session or folder."),
                    scriptsOn, QStringLiteral("login script expect enable password menu"));
    connect(scriptsOn, &QCheckBox::toggled, this,
            [update](bool on) { update([on](AutomationPreferences &v) { v.loginScripts = on; }); });
    auto *timeout = spinBox(1, 3600, current.stepTimeout, QStringLiteral(" s"));
    scripts->addRow(QStringLiteral("Wait for each text up to"),
                    QStringLiteral("Steps can set their own time."), timeout,
                    QStringLiteral("timeout"));
    connect(timeout, &QSpinBox::valueChanged, this,
            [update](int seconds) { update([seconds](AutomationPreferences &v) { v.stepTimeout = seconds; }); });
    auto *stop = toggle(current.stopOnTimeout);
    scripts->addRow(QStringLiteral("Stop when a text does not appear"),
                    QStringLiteral("Off: the answer is typed anyway and the script goes on."),
                    stop, QStringLiteral("timeout stop continue"));
    connect(stop, &QCheckBox::toggled, this,
            [update](bool on) { update([on](AutomationPreferences &v) { v.stopOnTimeout = on; }); });

    auto *triggers = page->addCard(QStringLiteral("Triggers"));
    auto *triggersOn = toggle(current.triggers);
    triggers->addRow(QStringLiteral("Use triggers"),
                     QStringLiteral("While a tab is open, text in its output can type an answer, "
                                    "notify you (status bar and taskbar), beep, or mark the tab."),
                     triggersOn, QStringLiteral("trigger watch output notify"));
    connect(triggersOn, &QCheckBox::toggled, this,
            [update](bool on) { update([on](AutomationPreferences &v) { v.triggers = on; }); });
    auto *password = toggle(current.triggersMaySendPassword);
    triggers->addRow(QStringLiteral("Triggers may type the password"),
                     QStringLiteral("Lets a trigger's text use {password}. Off: only login scripts "
                                    "can, which wait for the right moment."),
                     password, QStringLiteral("password secret trigger"));
    connect(password, &QCheckBox::toggled, this, [update](bool on) {
        update([on](AutomationPreferences &v) { v.triggersMaySendPassword = on; });
    });
    auto *global = new TriggerTable(current.globalTriggers);
    triggers->addRow(QStringLiteral("Triggers for every tab"),
                     QStringLiteral("Used in all terminal tabs, before a session's own."),
                     new QWidget, QStringLiteral("global triggers"));
    triggers->addWideRow(global, QStringLiteral("global triggers"));
    connect(global, &TriggerTable::changed, this, [update, global] {
        const auto rules = global->value();
        update([rules](AutomationPreferences &v) { v.globalTriggers = rules; });
    });
}

// Saved scripts (Tools → Scripts).
void PreferencesWindow::buildScriptsPage()
{
    auto *page = addPage(QStringLiteral("scripts"), QStringLiteral("Scripts"));
    const auto current = loadScriptPreferences();
    const auto update = [](const std::function<void(ScriptPreferences &)> &change) {
        auto value = loadScriptPreferences();
        change(value);
        saveScriptPreferences(value);
    };
    auto *scripts = page->addCard(QStringLiteral("Saved scripts"));
    auto *enabled = toggle(current.enabled);
    scripts->addRow(QStringLiteral("Use saved scripts"),
                    QStringLiteral("Scripts kept in settings/scripts/, run whole on a server: in a "
                                   "tab (Run Script in the terminal's menu), on many hosts (Run on "
                                   "Hosts), after logging on, or from a command. Edit them in "
                                   "Tools → Scripts."),
                    enabled, QStringLiteral("script scripts bash shell run remote library"));
    connect(enabled, &QCheckBox::toggled, this,
            [update](bool on) { update([on](ScriptPreferences &v) { v.enabled = on; }); });
    auto *interpreter = new QComboBox;
    interpreter->setEditable(true);
    interpreter->addItems({QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("python3"),
                           QStringLiteral("pwsh"), QStringLiteral("perl")});
    interpreter->setEditText(current.interpreter);
    scripts->addRow(QStringLiteral("Interpreter for new scripts"),
                    QStringLiteral("The program on the server that runs a script; each script can "
                                   "choose its own."),
                    interpreter, QStringLiteral("interpreter bash python powershell"));
    connect(interpreter, &QComboBox::currentTextChanged, this, [update](const QString &text) {
        update([text](ScriptPreferences &v) { v.interpreter = text.trimmed(); });
    });
    auto *confirm = spinBox(0, 10000, current.confirmAbove, QStringLiteral(" hosts"), QStringLiteral("Never"));
    scripts->addRow(QStringLiteral("Ask before running on more than"),
                    QStringLiteral("Run on Hosts asks first when a script goes to more hosts than this."),
                    confirm, QStringLiteral("confirm hosts many"));
    connect(confirm, &QSpinBox::valueChanged, this,
            [update](int hosts) { update([hosts](ScriptPreferences &v) { v.confirmAbove = hosts; }); });
    auto *open = new QPushButton(QStringLiteral("Scripts…"));
    connect(open, &QPushButton::clicked, m_mainWindow, [this] { m_mainWindow->showScripts(); });
    scripts->addRow(QStringLiteral("Your scripts"), QStringLiteral("Create, edit, and run them."),
                    open, QStringLiteral("edit scripts"));
}

namespace {
// A container program's path row, with a note when it is missing.
void addProgramRow(SettingsCard *card, const QString &name, const QString &value,
                   std::function<void(const QString &)> save)
{
    auto *picker = pathPicker(value, programPathHint(name), false, std::move(save));
    if (auto *field = picker->findChild<QLineEdit *>()) {
        field->setMinimumWidth(330);
        field->setToolTip(programPathHint(name));
    }
    card->addRow(name, QStringLiteral("Not needed for sessions that run on an SSH server."), picker,
                 QStringLiteral("path program ") + name);
    AvailabilityNote::beside(picker->findChild<QLineEdit *>(), [name] {
        return containerProgram(name).isEmpty()
                   ? QStringLiteral("%1 is not installed here (or not on the PATH).").arg(name)
                   : QString();
    }, {}, AvailabilityNote::Run::Background);
}

void updateContainers(const std::function<void(ContainerPreferences &)> &change)
{
    auto value = loadContainerPreferences();
    change(value);
    saveContainerPreferences(value);
}
}

// Docker (and Podman) sessions.
void PreferencesWindow::buildDockerPage()
{
    auto *page = addPage(QStringLiteral("docker"), QStringLiteral("Docker"));
    const auto current = loadContainerPreferences();
    auto *sessions = page->addCard(QStringLiteral("Docker sessions"));
    auto *enabled = toggle(current.docker.enabled);
    sessions->addRow(QStringLiteral("Docker sessions"),
                     QStringLiteral("A session type that opens a shell in a container (docker exec, "
                                    "or Podman), on this computer or on an SSH server; and Open a "
                                    "Container… on SSH sessions."),
                     enabled, QStringLiteral("docker podman container"));
    connect(enabled, &QCheckBox::toggled, this,
            [](bool on) { updateContainers([on](ContainerPreferences &v) { v.docker.enabled = on; }); });
    auto *shell = new QLineEdit(current.docker.shell);
    shell->setPlaceholderText(QStringLiteral("bash if there is one, else sh"));
    shell->setMinimumWidth(280);
    sessions->addRow(QStringLiteral("Shell in containers"), QStringLiteral("Sessions can choose their own."),
                     shell, QStringLiteral("shell bash sh"));
    connect(shell, &QLineEdit::editingFinished, this, [shell] {
        const auto text = shell->text().trimmed();
        updateContainers([text](ContainerPreferences &v) { v.docker.shell = text; });
    });
    auto *timeout = spinBox(3, 600, current.docker.listTimeout, QStringLiteral(" s"));
    sessions->addRow(QStringLiteral("List timeout"),
                     QStringLiteral("How long listing containers and contexts may take in the session "
                                    "window, before it says it could not."),
                     timeout, QStringLiteral("timeout list containers"));
    connect(timeout, &QSpinBox::valueChanged, this,
            [](int seconds) { updateContainers([seconds](ContainerPreferences &v) { v.docker.listTimeout = seconds; }); });
    auto *programs = page->addCard(QStringLiteral("Programs on this computer"));
    addProgramRow(programs, QStringLiteral("docker"), current.docker.program, [](const QString &path) {
        updateContainers([&](ContainerPreferences &v) { v.docker.program = path; });
    });
    addProgramRow(programs, QStringLiteral("podman"), current.podman, [](const QString &path) {
        updateContainers([&](ContainerPreferences &v) { v.podman = path; });
    });
}

// Kubernetes sessions.
void PreferencesWindow::buildKubernetesPage()
{
    auto *page = addPage(QStringLiteral("kubernetes"), QStringLiteral("Kubernetes"));
    const auto current = loadContainerPreferences();
    auto *sessions = page->addCard(QStringLiteral("Kubernetes sessions"));
    auto *enabled = toggle(current.kubernetes.enabled);
    sessions->addRow(QStringLiteral("Kubernetes sessions"),
                     QStringLiteral("A session type that opens a shell in a pod (kubectl exec): "
                                    "context, namespace, pod and container, on this computer or on an "
                                    "SSH server."),
                     enabled, QStringLiteral("kubernetes kubectl pod k8s"));
    connect(enabled, &QCheckBox::toggled, this,
            [](bool on) { updateContainers([on](ContainerPreferences &v) { v.kubernetes.enabled = on; }); });
    auto *shell = new QLineEdit(current.kubernetes.shell);
    shell->setPlaceholderText(QStringLiteral("bash if there is one, else sh"));
    shell->setMinimumWidth(280);
    sessions->addRow(QStringLiteral("Shell in pods"), QStringLiteral("Sessions can choose their own."),
                     shell, QStringLiteral("shell bash sh"));
    connect(shell, &QLineEdit::editingFinished, this, [shell] {
        const auto text = shell->text().trimmed();
        updateContainers([text](ContainerPreferences &v) { v.kubernetes.shell = text; });
    });
    auto *timeout = spinBox(3, 600, current.kubernetes.listTimeout, QStringLiteral(" s"));
    sessions->addRow(QStringLiteral("List timeout"),
                     QStringLiteral("How long listing contexts, namespaces, pods and containers may take "
                                    "in the session window (an unreachable cluster), before it says it could not."),
                     timeout, QStringLiteral("timeout list pods"));
    connect(timeout, &QSpinBox::valueChanged, this,
            [](int seconds) { updateContainers([seconds](ContainerPreferences &v) { v.kubernetes.listTimeout = seconds; }); });
    auto *programs = page->addCard(QStringLiteral("Programs on this computer"));
    addProgramRow(programs, QStringLiteral("kubectl"), current.kubernetes.program, [](const QString &path) {
        updateContainers([&](ContainerPreferences &v) { v.kubernetes.program = path; });
    });
}

// WSL sessions (Windows; elsewhere shown, not offered).
void PreferencesWindow::buildWslPage()
{
    auto *page = addPage(QStringLiteral("wsl"), QStringLiteral("WSL"));
    const auto current = loadContainerPreferences();
    auto *sessions = page->addCard(QStringLiteral("WSL sessions"));
    auto *enabled = toggle(current.wsl.enabled);
    sessions->addRow(QStringLiteral("WSL sessions"),
                     QStringLiteral("A session type that opens a Linux distribution of the Windows "
                                    "Subsystem for Linux, with its user and start folder."),
                     enabled, QStringLiteral("wsl linux ubuntu distribution"));
    connect(enabled, &QCheckBox::toggled, this,
            [](bool on) { updateContainers([on](ContainerPreferences &v) { v.wsl.enabled = on; }); });
    if (Platform::has(Platform::Feature::WslSessions))
        AvailabilityNote::beside(enabled, [] { return localSessionProblem(QStringLiteral("WSL")); }, {},
                                 AvailabilityNote::Run::Background);
    auto *distribution = new QLineEdit(current.wsl.distribution);
    distribution->setPlaceholderText(QStringLiteral("WSL's default"));
    sessions->addRow(QStringLiteral("Distribution"),
                     QStringLiteral("For sessions that do not choose one (wsl -l lists them)."),
                     distribution, QStringLiteral("distribution ubuntu debian"));
    connect(distribution, &QLineEdit::editingFinished, this, [distribution] {
        const auto text = distribution->text().trimmed();
        updateContainers([text](ContainerPreferences &v) { v.wsl.distribution = text; });
    });
    auto *timeout = spinBox(3, 600, current.wsl.listTimeout, QStringLiteral(" s"));
    sessions->addRow(QStringLiteral("List timeout"),
                     QStringLiteral("How long listing the distributions may take in the session window."),
                     timeout, QStringLiteral("timeout list"));
    connect(timeout, &QSpinBox::valueChanged, this,
            [](int seconds) { updateContainers([seconds](ContainerPreferences &v) { v.wsl.listTimeout = seconds; }); });
    for (QWidget *option : {static_cast<QWidget *>(enabled), static_cast<QWidget *>(distribution), static_cast<QWidget *>(timeout)})
        AvailabilityNote::otherSystem(option, Platform::Feature::WslSessions);
}

// Certificates and FIDO2 security keys for SSH logons.
void PreferencesWindow::buildKeysPage()
{
    auto *page = addPage(QStringLiteral("ssh-keys"), QStringLiteral("Keys & certificates"));
    auto update = PREFERENCE_UPDATER(SshPreferences, sshPreferences, setSshPreferences);
    const auto current = m_mainWindow->sshPreferences();

    auto *certificates = page->addCard(QStringLiteral("Certificates"));
    auto *useCertificates = toggle(current.useCertificates);
    certificates->addRow(QStringLiteral("Use certificates"),
                         QStringLiteral("Sends a key's OpenSSH certificate (key-cert.pub next to "
                                        "it, signed by your organisation) with the key. Sessions "
                                        "can choose another certificate or none."),
                         useCertificates, QStringLiteral("certificate ca cert-pub signed principals"));
    bindToggle(this, useCertificates, update, &SshPreferences::useCertificates);

    auto *securityKeys = page->addCard(QStringLiteral("Security keys (FIDO2)"));
    auto *useSecurityKeys = toggle(current.securityKeys);
    securityKeys->addRow(QStringLiteral("Use security keys"),
                         QStringLiteral("Keys kept on a YubiKey or another FIDO2 key "
                                        "(sk-ed25519, sk-ecdsa), or in Windows Hello. OpenSSH "
                                        "asks you to touch the key, and for its PIN when it "
                                        "needs one. Off: such keys are skipped."),
                         useSecurityKeys, QStringLiteral("fido fido2 u2f yubikey sk webauthn hello"));
    bindToggle(this, useSecurityKeys, update, &SshPreferences::securityKeys);
    AvailabilityNote::beside(useSecurityKeys, &securityKeyProblem, [useSecurityKeys](bool available) {
        useSecurityKeys->setEnabled(available || useSecurityKeys->isChecked());
    }, AvailabilityNote::Run::Background);
    auto *openKeys = new QPushButton(QStringLiteral("SSH Keys…"));
    connect(openKeys, &QPushButton::clicked, m_mainWindow, &MainWindow::showKeyManager);
    securityKeys->addRow(QStringLiteral("Create and import"),
                         QStringLiteral("New security keys, and keys kept on the key itself "
                                        "(resident), are made in Tools → SSH Keys."),
                         openKeys, QStringLiteral("fido resident generate"));
}

// Kerberos (GSSAPI) logons: the default, and the current ticket.
void PreferencesWindow::buildKerberosPage()
{
    auto *page = addPage(QStringLiteral("kerberos"), QStringLiteral("Kerberos"));
    auto update = PREFERENCE_UPDATER(SshPreferences, sshPreferences, setSshPreferences);
    const auto current = m_mainWindow->sshPreferences();

    auto *logon = page->addCard(QStringLiteral("Kerberos logons"));
    auto *kerberos = toggle(current.kerberos);
    logon->addRow(QStringLiteral("Log on with Kerberos"),
                  QStringLiteral("SSH servers in your domain accept your Kerberos ticket instead "
                                 "of a password (GSSAPI). Folders and sessions can turn it on or "
                                 "off."),
                  kerberos, QStringLiteral("kerberos gssapi active directory domain ticket sso"));
    bindToggle(this, kerberos, update, &SshPreferences::kerberos);
    auto *delegate = toggle(current.kerberosDelegate);
    logon->addRow(QStringLiteral("Pass the ticket on"),
                  QStringLiteral("Servers can use your ticket to reach other servers and file "
                                 "shares (ssh -K, delegation). Only for servers you trust."),
                  delegate, QStringLiteral("delegate delegation forward ticket -K"));
    bindToggle(this, delegate, update, &SshPreferences::kerberosDelegate);
    delegate->setEnabled(current.kerberos);
    connect(kerberos, &QAbstractButton::toggled, delegate, &QWidget::setEnabled);
    auto *order = choiceBox({{QStringLiteral("first"), QStringLiteral("First, before keys and passwords")},
     {QStringLiteral("after-keys"), QStringLiteral("After keys")},
     {QStringLiteral("last"), QStringLiteral("Last, after keys and the saved password")}},
                            current.kerberosOrder);
    logon->addRow(QStringLiteral("Sequence of authentication"),
                  QStringLiteral("When Kerberos is tried among the ways to log on: first (the "
                                 "usual choice in a domain), after your keys, or last, after keys "
                                 "and the saved password but still before anything that asks you "
                                 "to type. Sessions can choose their own."),
                  order, QStringLiteral("kerberos order sequence authentication first last keys"));
    connect(order, &QComboBox::activated, this, [update, order] {
        update([&](SshPreferences &p) { p.kerberosOrder = order->currentData().toString(); });
    });
    order->setEnabled(current.kerberos);
    connect(kerberos, &QAbstractButton::toggled, order, &QWidget::setEnabled);
    AvailabilityNote::beside(kerberos, &kerberosProblem, [kerberos, delegate](bool available) {
        kerberos->setEnabled(available || kerberos->isChecked());
        delegate->setEnabled(available && kerberos->isChecked());
    }, AvailabilityNote::Run::Background);

    auto *ticket = page->addCard(QStringLiteral("Your ticket"));
    auto *status = new QLabel(QStringLiteral("Not checked yet."));
    status->setWordWrap(true);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *buttons = new QWidget;
    auto *buttonLayout = new QHBoxLayout(buttons);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    auto *check = new QPushButton(QStringLiteral("Check Again"), buttons);
    auto *getTicket = new QPushButton(QStringLiteral("Get Ticket…"), buttons);
    buttonLayout->addWidget(check);
    buttonLayout->addWidget(getTicket);
    ticket->addRow(QStringLiteral("Ticket"),
                   QStringLiteral("Shown by klist. Get Ticket… runs kinit in a terminal tab, "
                                  "which asks for your domain password."),
                   buttons, QStringLiteral("klist kinit ticket principal realm"));
    ticket->addWideRow(status, QStringLiteral("klist ticket"));
    // klist runs in the background, so a slow KDC never stalls the window.
    const auto refresh = [this, status, getTicket] {
        getTicket->setEnabled(!kinitProgram().isEmpty() && kerberosProblem().isEmpty());
        // OPSREMOTE_TEST_KLIST=1: runs klist also where Kerberos is not built in.
        if (!kerberosProblem().isEmpty() && !qEnvironmentVariableIsSet("OPSREMOTE_TEST_KLIST")) {
            status->setText(kerberosProblem());
            return;
        }
        const auto klist = klistProgram();
        if (klist.isEmpty()) {
            status->setText(QStringLiteral("klist is not installed, so the ticket cannot be shown "
                                           "(Linux: the krb5-user, krb5-workstation, or krb5 "
                                           "package). Logons still use a ticket you have."));
            return;
        }
        status->setText(QStringLiteral("Checking…"));
        auto *process = new QProcess(this);
        process->setProcessChannelMode(QProcess::MergedChannels);
        // Tied to the label, not the window: closing OpsRemote while klist runs
        // destroys the label first, and then the process still reports its end.
        connect(process, &QProcess::finished, status, [process, status](int exitCode) {
            status->setText(kerberosTicketSummary(process->readAll(), exitCode));
            process->deleteLater();
        });
        connect(process, &QProcess::errorOccurred, status, [process, status] {
            status->setText(QStringLiteral("Could not run klist: %1").arg(process->errorString()));
            process->deleteLater();
        });
        if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_KLIST"))
            connect(process, &QProcess::started, status, [] {
                std::printf("test: klist started\n");
                std::fflush(stdout);
            });
        QTimer::singleShot(5000, process, [process] { process->kill(); });
        process->start(klist, {});
    };
    connect(check, &QPushButton::clicked, this, refresh);
    connect(getTicket, &QPushButton::clicked, this, [this] {
        m_mainWindow->openLocalProgram(kinitProgram(), {}, QStringLiteral("kinit"));
    });
    QTimer::singleShot(0, this, refresh);
}

// The proxy for every SSH connection, unless a folder or session sets one.
void PreferencesWindow::buildProxyPage()
{
    auto *page = addPage(QStringLiteral("proxy"), QStringLiteral("Proxy"));
    auto update = PREFERENCE_UPDATER(SshPreferences, sshPreferences, setSshPreferences);
    auto *card = page->addCard(QStringLiteral("Proxy for SSH connections"));
    auto *proxy = new ProxyEditor(m_mainWindow->sshPreferences().proxy, QString(), QString());
    card->addRow(QString(), QString(), proxy, QStringLiteral("proxy http socks corporate firewall"));
    // Saved as you type, but not while the chosen proxy lacks its host or
    // port (the editor says so under the fields).
    connect(proxy, &ProxyEditor::changed, this, [update, proxy] {
        if (proxy->problem().isEmpty())
            update([&](SshPreferences &preferences) { preferences.proxy = proxy->value(); });
    });
    connect(proxy, &ProxyEditor::passwordEntered, this, [this, proxy] {
        m_mainWindow->saveProxyPassword(proxy->value(), proxy->password());
    });
    card->addRow(QStringLiteral("Per folder and session"),
                 QStringLiteral("Folders and sessions can choose their own proxy, or none, on "
                                "their Proxy tab."),
                 nullptr, QStringLiteral("override"));
}

void PreferencesWindow::buildVncPage()
{
    auto *page = addPage(QStringLiteral("vnc"), QStringLiteral("VNC"));
    const auto current = loadVncDefaults();
    auto update = [](auto change) {
        auto options = loadVncDefaults();
        change(options);
        saveVncDefaults(options);
    };
    // The same three sections as the session editor.
    auto *display = page->addCard(QStringLiteral("Display"));
    auto *resources = page->addCard(QStringLiteral("Local resources"));
    auto *connection = page->addCard(QStringLiteral("Connection"));
    auto addChoice = [this, update](auto *card, const QString &title, const QString &description,
                                    const RdpChoices &choices, const QString &value,
                                    const QString &keywords, auto apply) {
        auto *box = choiceBox(choices, value);
        card->addRow(title, description, box, keywords);
        connect(box, &QComboBox::activated, this, [box, update, apply] {
            const auto chosen = box->currentData().toString();
            update([&](VncOptions &options) { apply(options, chosen); });
        });
    };
    auto addSwitch = [this, update](auto *card, const QString &title, const QString &description,
                                    int value, const QString &keywords, auto apply) {
        auto *box = toggle(value == 1);
        card->addRow(title, description, box, keywords);
        connect(box, &QCheckBox::toggled, this, [update, apply](bool on) {
            update([&](VncOptions &options) { apply(options, on ? 1 : 0); });
        });
        return box;
    };

    addChoice(display, QStringLiteral("Resolution"),
              QStringLiteral("Follow the tab size resizes the remote desktop with the window when "
                             "the server allows it (TigerVNC, recent x11vnc); otherwise it is "
                             "scaled to fit."),
              vncResolutionChoices(), current.resolution, QStringLiteral("size resize scale vnc"),
              [](VncOptions &o, const QString &v) { o.resolution = v; });
    addChoice(display, QStringLiteral("Colours"),
              QStringLiteral("Fewer colours need less bandwidth."), vncColorDepthChoices(),
              QString::number(current.colorDepth), QStringLiteral("colors depth bits vnc"),
              [](VncOptions &o, const QString &v) { o.colorDepth = v.toInt(); });
    addChoice(display, QStringLiteral("Quality"),
              QStringLiteral("Best sends the picture without loss; the others use JPEG and more "
                             "compression for slower links."),
              vncQualityChoices(), current.quality, QStringLiteral("performance jpeg compression vnc"),
              [](VncOptions &o, const QString &v) { o.quality = v; });
    addSwitch(display, QStringLiteral("Sharp on high-DPI screens"),
              QStringLiteral("One remote pixel per physical screen pixel, instead of an enlarged, "
                             "blurry desktop."),
              current.highDpi, QStringLiteral("hidpi scaling vnc"),
              [](VncOptions &o, int v) { o.highDpi = v; });
    addSwitch(display, QStringLiteral("Full screen uses all monitors"),
              QStringLiteral("In full screen (Ctrl+Alt+Enter by default), the window spans every "
                             "monitor (not on Wayland)."),
              current.allMonitors, QStringLiteral("multi monitor vnc"),
              [](VncOptions &o, int v) { o.allMonitors = v; });

    addSwitch(resources, QStringLiteral("Show the remote pointer shape"),
              QStringLiteral("Draws the server's pointer locally, so it moves without delay. Turn "
                             "off for servers that also draw it into the picture (two pointers)."),
              current.remoteCursor, QStringLiteral("cursor pointer mouse vnc"),
              [](VncOptions &o, int v) { o.remoteCursor = v; });
    addSwitch(resources, QStringLiteral("Share clipboard text"),
              QStringLiteral("Copy text here and paste it on the remote computer, and the other "
                             "way round."),
              current.clipboard, QStringLiteral("copy paste clipboard vnc"),
              [](VncOptions &o, int v) { o.clipboard = v; });

    addChoice(connection, QStringLiteral("Encryption"),
              QStringLiteral("Plain VNC is not encrypted. Require refuses servers without TLS; an "
                             "jump host encrypts any server."),
              vncEncryptionChoices(), current.encryption, QStringLiteral("tls vencrypt security vnc"),
              [](VncOptions &o, const QString &v) { o.encryption = v; });
    addReconnectPreferenceRows(connection, current.reconnect,
                               QStringLiteral("When the connection drops (not when the server closes the session)."),
                               QStringLiteral("reconnect network drop vnc"), [update](const auto &edit) {
                                   update([&edit](VncOptions &o) { edit(o.reconnect); });
                               });
    connection->addRow(QStringLiteral("Per session"),
                       QStringLiteral("Every VNC session can override these in its own settings "
                                      "(Sessions → Edit…), and can also listen for "
                                      "a reverse connection or use an UltraVNC repeater."),
                       nullptr, QStringLiteral("override listen reverse repeater"));
}

void PreferencesWindow::buildTelnetPage()
{
    auto *page = addPage(QStringLiteral("telnet"), QStringLiteral("Telnet"));
    const auto current = loadTelnetDefaults();
    auto update = [](auto change) {
        auto options = loadTelnetDefaults();
        change(options);
        saveTelnetDefaults(options);
    };
    auto *reconnect = page->addCard(QStringLiteral("Reconnect"));
    addReconnectPreferenceRows(reconnect, current.reconnect,
                               QStringLiteral("After a network error, or a close after 20 s without output: Telnet "
                                              "cannot tell a logout (which prints something first) from a cut "
                                              "connection. A dead network is noticed within about a minute."),
                               QStringLiteral("reconnect network drop telnet"), [update](const auto &edit) {
                                   update([&edit](TelnetOptions &o) { edit(o.reconnect); });
                               });
    reconnect->addRow(QStringLiteral("Per session"),
                      QStringLiteral("Every Telnet session can override these in its own settings "
                                     "(Sessions → Edit…)."),
                      nullptr, QStringLiteral("override"));
    auto *note = page->addCard(QStringLiteral("Security"));
    auto *text = new QLabel(QStringLiteral(
        "Telnet sends everything, passwords included, unencrypted. Use it only on networks you "
        "trust, for equipment that has nothing better (SSH)."));
    text->setWordWrap(true);
    note->addRow(QStringLiteral("Not encrypted"), QString(), text, QStringLiteral("insecure plain"));
}

void PreferencesWindow::buildRshPage()
{
    auto *page = addPage(QStringLiteral("rlogin"), QStringLiteral("Rlogin & RSH"));
    const auto current = loadRshDefaults();
    auto update = [](auto change) {
        auto options = loadRshDefaults();
        change(options);
        saveRshDefaults(options);
    };
    auto *card = page->addCard(QStringLiteral("Connecting"));
    auto *localUser = new QLineEdit(current.localUser);
    localUser->setPlaceholderText(currentUserName());
    card->addRow(QStringLiteral("Local user name"),
                 QStringLiteral("Sent as your name on this computer; the server's .rhosts or hosts.equiv "
                                "decide whether it lets you in without a password. Empty: this account's."),
                 localUser, QStringLiteral("rhosts hosts.equiv trust"));
    connect(localUser, &QLineEdit::editingFinished, this, [update, localUser] {
        update([&](RshOptions &o) { o.localUser = localUser->text().trimmed(); });
    });
    auto *sourcePort = choiceBox(rshSourcePortChoices(), current.sourcePort);
    card->addRow(QStringLiteral("Source port"),
                 QStringLiteral("Most servers accept only a reserved port (below 1024). Windows lets "
                                "anyone use one; Linux and macOS only an administrator."),
                 sourcePort, QStringLiteral("privileged reserved 1023"));
    connect(sourcePort, &QComboBox::activated, this, [update, sourcePort] {
        update([&](RshOptions &o) { o.sourcePort = sourcePort->currentData().toString(); });
    });
    // Rlogin only: RSH runs one command, which reconnecting would run again.
    auto *reconnect = page->addCard(QStringLiteral("Reconnect (Rlogin)"));
    addReconnectPreferenceRows(reconnect, current.reconnect,
                               QStringLiteral("After a network error, or a close after 20 s without output: Rlogin "
                                              "cannot tell a logout (which prints something first) from a cut "
                                              "connection. A dead network is noticed within about a minute. Not "
                                              "for RSH, whose command would run again."),
                               QStringLiteral("reconnect network drop rlogin"), [update](const auto &edit) {
                                   update([&edit](RshOptions &o) { edit(o.reconnect); });
                               });
    auto *note = page->addCard(QStringLiteral("Security"));
    auto *text = new QLabel(QStringLiteral(
        "Rlogin and RSH send everything, passwords included, unencrypted, and trust the source "
        "address. Use them only on networks you trust, for equipment that has nothing better."));
    text->setWordWrap(true);
    note->addRow(QStringLiteral("Not encrypted"), QString(), text, QStringLiteral("insecure plain"));
}

void PreferencesWindow::buildXdmcpPage()
{
    auto *page = addPage(QStringLiteral("xdmcp"), QStringLiteral("XDMCP"));
    const auto current = loadXdmcpDefaults();
    auto update = [](auto change) {
        auto options = loadXdmcpDefaults();
        change(options);
        saveXdmcpDefaults(options);
    };
    auto *card = page->addCard(QStringLiteral("Display"));
    auto *mode = choiceBox(xdmcpModeChoices(), current.mode);
    card->addRow(QStringLiteral("Show"), QStringLiteral("What the X server asks the host for."), mode,
                 QStringLiteral("query indirect broadcast chooser"));
    connect(mode, &QComboBox::activated, this, [update, mode] {
        update([&](XdmcpOptions &o) { o.mode = mode->currentData().toString(); });
    });
    const auto programs = xdmcpProgramChoices(); // one list: each call makes a new one
    const bool customPath = !current.program.isEmpty()
                            && std::none_of(programs.cbegin(), programs.cend(), [&](const auto &choice) { return choice.first == current.program; });
    auto *program = choiceBox(programs, customPath ? QStringLiteral("custom") : current.program);
    auto *path = new QLineEdit(customPath ? current.program : QString());
#ifdef Q_OS_WIN
    path->setPlaceholderText(programPathHint(QStringLiteral("vcxsrv")));
#else
    path->setPlaceholderText(programPathHint(QStringLiteral("Xephyr")));
#endif
    auto *programBox = new QWidget;
    auto *programLayout = new QVBoxLayout(programBox);
    programLayout->setContentsMargins(0, 0, 0, 0);
    programLayout->addWidget(program);
    programLayout->addWidget(path);
    auto *availability = AvailabilityNote::beside(
        programBox, [program, path] {
            QString choice = program->currentData().toString();
            if (choice == QStringLiteral("custom"))
                choice = path->text().trimmed().isEmpty() ? QStringLiteral("custom") : path->text().trimmed();
            return findXServer(choice).problem;
        },
        {});
    card->addRow(QStringLiteral("X server program"),
                 QStringLiteral("XDMCP shows the login screen in an X server of this computer, in a "
                                "window of its own."),
                 programBox, QStringLiteral("xephyr xnest vcxsrv xming"));
    const auto storeProgram = [update, program, path, availability] {
        path->setVisible(program->currentData().toString() == QStringLiteral("custom"));
        QString value = program->currentData().toString();
        if (value == QStringLiteral("custom") && !path->text().trimmed().isEmpty())
            value = path->text().trimmed();
        update([&](XdmcpOptions &o) { o.program = value; });
        availability->check();
    };
    connect(program, &QComboBox::activated, this, storeProgram);
    connect(path, &QLineEdit::editingFinished, this, storeProgram);
    path->setVisible(program->currentData().toString() == QStringLiteral("custom"));
    availability->check();
    auto *size = choiceBox(xdmcpSizeChoices(), current.size);
    card->addRow(QStringLiteral("Size"), QString(), size, QStringLiteral("resolution geometry fullscreen"));
    connect(size, &QComboBox::activated, this, [update, size] {
        update([&](XdmcpOptions &o) { o.size = size->currentData().toString(); });
    });
}

void PreferencesWindow::buildNetworkToolsPage()
{
    auto *page = addPage(QStringLiteral("network-tools"), QStringLiteral("Network Tools"));
    const auto current = ToolPreferences::load();
    const auto update = [](auto change) {
        auto preferences = ToolPreferences::load();
        change(preferences);
        ToolPreferences::save(preferences);
    };
    auto *passwords = page->addCard(QStringLiteral("Passwords and UUIDs"));
    auto *seconds = spinBox(0, 3600, current.clipboardSeconds, QStringLiteral(" s"), QStringLiteral("Never"));
    passwords->addRow(QStringLiteral("Clear the clipboard after"),
                      QStringLiteral("A password copied there leaves the clipboard again, unless something else was copied since."),
                      seconds, QStringLiteral("password generator copy timeout"));
    connect(seconds, &QSpinBox::valueChanged, this,
            [update](int value) { update([&](ToolPreferences &p) { p.clipboardSeconds = value; }); });
    auto *addresses = page->addCard(QStringLiteral("My addresses"));
    auto *service = choiceBox(ToolPreferences::publicAddressServices(), current.publicAddress);
    addresses->addRow(QStringLiteral("Public address"),
                      QStringLiteral("Only an outside service can tell which address the internet sees. It is asked by one DNS question, "
                                     "when My addresses is started, and learns nothing but that address."),
                      service, QStringLiteral("external ip what is my cloudflare google opendns"));
    connect(service, &QComboBox::activated, this, [update, service] {
        update([&](ToolPreferences &p) { p.publicAddress = service->currentData().toString(); });
    });
}

// 0 is "No limit"; so few lines that nothing would be seen are not offered.
static QSpinBox *linesBox(int value)
{
    auto *box = spinBox(0, 10000000, value, QStringLiteral(" lines"), QStringLiteral("No limit"));
    box->setSingleStep(1000);
    box->setGroupSeparatorShown(true);
    box->setLocale(QLocale(QLocale::English));
    return box;
}

void PreferencesWindow::buildLimitsPage()
{
    auto *page = addPage(QStringLiteral("limits"), QStringLiteral("Limits"));
    const auto current = Limits::load();
    const auto update = [](auto change) {
        auto limits = Limits::load();
        change(limits);
        Limits::save(limits);
    };
    auto *card = page->addCard(QStringLiteral("What can grow without end"));
    auto *rows = linesBox(current.tableRows);
    card->addRow(QStringLiteral("Tables of results"),
                 QStringLiteral("Network Tools and the preview of Sync Folders. A table that is full says so. 0 is no limit: "
                                "a very long table takes memory and makes the window slow."),
                 rows, QStringLiteral("maximum rows unlimited limiter memory"));
    connect(rows, &QSpinBox::valueChanged, this, [update](int value) { update([&](Limits &l) { l.tableRows = value; }); });
    auto *lines = linesBox(current.textLines);
    card->addRow(QStringLiteral("Logs and texts"),
                 QStringLiteral("The output of Network Tools, the protocol log of file tabs, and the messages of the local servers "
                                "and of the X server: the last lines are kept. For windows opened from now on; 0 is no limit."),
                 lines, QStringLiteral("maximum lines unlimited limiter memory"));
    connect(lines, &QSpinBox::valueChanged, this, [update](int value) { update([&](Limits &l) { l.textLines = value; }); });
    auto *elsewhere = page->addCard(QStringLiteral("Set elsewhere"));
    elsewhere->addRow(QStringLiteral("Lines above the terminal"), QStringLiteral("Terminals → Behaviour, Scrollback."), new QWidget, QStringLiteral("scrollback history"));
    elsewhere->addRow(QStringLiteral("Session log files"), QStringLiteral("Terminals → Session logging, All logs together."), new QWidget, QStringLiteral("retention size"));
    elsewhere->addRow(QStringLiteral("Answers in curl"), QStringLiteral("Tools → HTTP requests, Largest answer kept."), new QWidget, QStringLiteral("body size"));
}

void PreferencesWindow::buildHttpRequestPage()
{
    auto *page = addPage(QStringLiteral("http-request"), QStringLiteral("HTTP requests"));
    const auto current = loadHttpRequestPreferences();
    auto update = [](auto change) {
        auto preferences = loadHttpRequestPreferences();
        change(preferences);
        saveHttpRequestPreferences(preferences);
    };
    auto *card = page->addCard(QStringLiteral("Network Tools → HTTP request starts with"));
    auto *timeout = spinBox(1, 3600, current.timeoutSeconds, QStringLiteral(" s"));
    card->addRow(QStringLiteral("Time limit"), QStringLiteral("For the whole request, redirects included."), timeout,
                 QStringLiteral("timeout"));
    connect(timeout, &QSpinBox::valueChanged, this,
            [update](int value) { update([&](HttpRequestPreferences &p) { p.timeoutSeconds = value; }); });
    auto *verify = toggle(current.verifyCertificates);
    card->addRow(QStringLiteral("Check certificates"),
                 QStringLiteral("Off: answers come even from untrusted certificates; what is wrong is still shown."),
                 verify, QStringLiteral("tls ssl insecure"));
    connect(verify, &QCheckBox::toggled, this,
            [update](bool on) { update([&](HttpRequestPreferences &p) { p.verifyCertificates = on; }); });
    auto *follow = toggle(current.followRedirects);
    card->addRow(QStringLiteral("Follow redirects"), QString(), follow, QStringLiteral("location 301 302"));
    connect(follow, &QCheckBox::toggled, this,
            [update](bool on) { update([&](HttpRequestPreferences &p) { p.followRedirects = on; }); });
    auto *redirects = spinBox(0, 50, current.maxRedirects, QStringLiteral(" redirects"));
    card->addRow(QStringLiteral("At most"), QString(), redirects, QStringLiteral("redirect limit"));
    connect(redirects, &QSpinBox::valueChanged, this,
            [update](int value) { update([&](HttpRequestPreferences &p) { p.maxRedirects = value; }); });
    auto *agent = new QLineEdit(current.userAgent);
    card->addRow(QStringLiteral("User-Agent"), QStringLiteral("Sent unless the request sets its own."), agent,
                 QStringLiteral("browser identification"));
    connect(agent, &QLineEdit::editingFinished, this, [update, agent] {
        update([&](HttpRequestPreferences &p) { p.userAgent = agent->text().trimmed(); });
    });
    auto *size = spinBox(1, 1024, current.maxBodyMb, QStringLiteral(" MB"));
    card->addRow(QStringLiteral("Largest answer kept"),
                 QStringLiteral("Beyond this the body is cut (the tab says so)."), size, QStringLiteral("limit"));
    connect(size, &QSpinBox::valueChanged, this,
            [update](int value) { update([&](HttpRequestPreferences &p) { p.maxBodyMb = value; }); });
}

void PreferencesWindow::buildRunCommandPage()
{
    auto *page = addPage(QStringLiteral("run-command"), QStringLiteral("Run on hosts"));
    const auto current = loadRunCommandPreferences();
    auto update = [](auto change) {
        auto preferences = loadRunCommandPreferences();
        change(preferences);
        saveRunCommandPreferences(preferences);
    };
    auto *defaults = page->addCard(QStringLiteral("Each Run on Hosts window starts with"));
    auto *parallel = spinBox(1, 50, current.parallel, QStringLiteral(" hosts"));
    defaults->addRow(QStringLiteral("In parallel"),
                     QStringLiteral("How many hosts run the command at the same time. Each window can "
                                    "change it for itself."),
                     parallel, QStringLiteral("parallel concurrent simultaneous"));
    connect(parallel, &QSpinBox::valueChanged, this,
            [update](int value) { update([&](RunCommandPreferences &p) { p.parallel = value; }); });
    auto *timeout = spinBox(1, 24 * 3600, current.timeoutSeconds, QStringLiteral(" s"));
    defaults->addRow(QStringLiteral("Time limit per host"),
                     QStringLiteral("A command still running after this is stopped on that host."),
                     timeout, QStringLiteral("timeout"));
    connect(timeout, &QSpinBox::valueChanged, this,
            [update](int value) { update([&](RunCommandPreferences &p) { p.timeoutSeconds = value; }); });
    auto *terminal = toggle(current.terminal);
    defaults->addRow(QStringLiteral("Use a terminal (pty)"),
                     QStringLiteral("For commands that need one. Output then comes as a terminal shows "
                                    "it, and a command waiting for input waits until the time limit."),
                     terminal, QStringLiteral("pty tty sudo"));
    connect(terminal, &QCheckBox::toggled, this,
            [update](bool on) { update([&](RunCommandPreferences &p) { p.terminal = on; }); });

    auto *kept = page->addCard(QStringLiteral("Results & history"));
    auto *output = spinBox(16, 64 * 1024, current.outputKb, QStringLiteral(" KB"));
    kept->addRow(QStringLiteral("Output kept per host"),
                 QStringLiteral("Of a longer output the start and the end are kept."), output,
                 QStringLiteral("limit size"));
    connect(output, &QSpinBox::valueChanged, this,
            [update](int value) { update([&](RunCommandPreferences &p) { p.outputKb = value; }); });
    auto *recent = spinBox(0, 100, current.keepRecent, QStringLiteral(" commands"), QStringLiteral("None"));
    kept->addRow(QStringLiteral("Remember recent commands"),
                 QStringLiteral("Offered under Recent in the window. Commands are kept in settings.yaml "
                                "as typed, so do not put passwords in them."),
                 recent, QStringLiteral("history"));
    connect(recent, &QSpinBox::valueChanged, this, [update](int value) {
        update([&](RunCommandPreferences &p) {
            p.keepRecent = value;
            p.recent = p.recent.mid(0, value);
        });
    });
    auto *forget = new QPushButton(QStringLiteral("Forget Recent Commands"));
    kept->addRow(QStringLiteral("Recent commands"), QString(), forget, QStringLiteral("clear history"));
    connect(forget, &QPushButton::clicked, this,
            [update] { update([](RunCommandPreferences &p) { p.recent.clear(); }); });
}

void PreferencesWindow::buildFtpPage()
{
    auto *page = addPage(QStringLiteral("ftp"), QStringLiteral("FTP"));
    const auto current = loadFtpDefaults();
    auto update = [](auto change) {
        auto options = loadFtpDefaults();
        change(options);
        saveFtpDefaults(options);
    };
    auto *connection = page->addCard(QStringLiteral("Connection"));
    auto addChoice = [this, update, connection](const QString &title, const QString &description,
                                                const RdpChoices &choices, const QString &value,
                                                const QString &keywords, auto apply) {
        auto *box = choiceBox(choices, value);
        connection->addRow(title, description, box, keywords);
        connect(box, &QComboBox::activated, this, [box, update, apply] {
            const auto chosen = box->currentData().toString();
            update([&](FtpOptions &options) { apply(options, chosen); });
        });
    };
    addChoice(QStringLiteral("Security"),
              QStringLiteral("Plain FTP sends passwords and files unencrypted. Use TLS when "
                             "offered works with every server; Require refuses servers without "
                             "it; implicit FTPS is the older kind, usually on port 990."),
              ftpSecurityChoices(), current.security, QStringLiteral("ftps tls ssl encryption"),
              [](FtpOptions &o, const QString &v) { o.security = v; });
    addChoice(QStringLiteral("Data connections"),
              QStringLiteral("Passive works through most firewalls and NAT. Active needs the "
                             "server to reach this computer; through a proxy, passive is used."),
              ftpModeChoices(), current.mode, QStringLiteral("pasv port active passive firewall"),
              [](FtpOptions &o, const QString &v) { o.mode = v; });
    addChoice(QStringLiteral("Folder listings"),
              QStringLiteral("MLSD gives exact sizes and times; LIST works with every server."),
              ftpListingChoices(), current.listing, QStringLiteral("mlsd list directory"),
              [](FtpOptions &o, const QString &v) { o.listing = v; });
    auto *timeout = spinBox(1, 600, current.connectTimeout, QStringLiteral(" s"));
    connection->addRow(QStringLiteral("Connect timeout"), QString(), timeout,
                       QStringLiteral("timeout wait"));
    connect(timeout, &QSpinBox::valueChanged, this, [update](int value) {
        update([&](FtpOptions &options) { options.connectTimeout = value; });
    });
    auto *keepalive = spinBox(0, 3600, current.keepaliveSeconds, QStringLiteral(" s"),
                              QStringLiteral("Off"));
    connection->addRow(QStringLiteral("Keepalive"),
                       QStringLiteral("Sends NOOP while idle, so servers do not close the connection."),
                       keepalive, QStringLiteral("noop idle timeout"));
    connect(keepalive, &QSpinBox::valueChanged, this, [update](int value) {
        update([&](FtpOptions &options) { options.keepaliveSeconds = value; });
    });
    connection->addRow(QStringLiteral("Per session"),
                       QStringLiteral("Every FTP session can override these in its own settings "
                                      "(Sessions → Edit…). The file browser's own settings are on "
                                      "the Files and transfers page; proxies on the Proxy page."),
                       nullptr, QStringLiteral("override"));
}

void PreferencesWindow::buildRdpPage()
{
    auto *page = addPage(QStringLiteral("rdp"), QStringLiteral("RDP"));
    const auto current = loadRdpDefaults();
    auto update = [](auto change) {
        auto options = loadRdpDefaults();
        change(options);
        saveRdpDefaults(options);
    };

    // The same three sections as the session editor; sessions override any
    // of these in their own settings.
    auto *display = page->addCard(QStringLiteral("Display"));
    auto *resources = page->addCard(QStringLiteral("Local resources"));
    auto *connection = page->addCard(QStringLiteral("Connection"));
    auto addChoice = [this, update](auto *card, const QString &title, const QString &description,
                                    const RdpChoices &choices, const QString &value,
                                    const QString &keywords, auto apply) {
        auto *box = choiceBox(choices, value);
        card->addRow(title, description, box, keywords);
        connect(box, &QComboBox::activated, this, [box, update, apply] {
            const auto chosen = box->currentData().toString();
            update([&](RdpOptions &options) { apply(options, chosen); });
        });
    };
    auto addSwitch = [this, update](auto *card, const QString &title, const QString &description,
                                    int value, const QString &keywords, auto apply) {
        auto *box = toggle(value == 1);
        card->addRow(title, description, box, keywords);
        connect(box, &QCheckBox::toggled, this, [update, apply](bool on) {
            update([&](RdpOptions &options) { apply(options, on ? 1 : 0); });
        });
        return box;
    };
    auto addText = [this, update](auto *card, const QString &title, const QString &description,
                                  const QString &value, const QString &placeholder,
                                  const QString &keywords, auto apply) {
        auto *edit = new QLineEdit(value);
        edit->setPlaceholderText(placeholder);
        edit->setMaxLength(255);
        edit->setMinimumWidth(220);
        card->addRow(title, description, edit, keywords);
        connect(edit, &QLineEdit::editingFinished, this, [edit, update, apply] {
            const auto text = edit->text().trimmed();
            update([&](RdpOptions &options) { apply(options, text); });
        });
    };

    addChoice(display, QStringLiteral("Resolution"),
              QStringLiteral("Follow the tab size resizes the remote desktop with the window "
                             "(Windows 8.1 / Server 2012 R2 or newer). The other sizes are scaled "
                             "down to fit the tab."),
              rdpResolutionChoices(), current.resolution,
              QStringLiteral("size dynamic resize screen display"),
              [](RdpOptions &o, const QString &v) { o.resolution = v; });
    addChoice(display, QStringLiteral("Colour depth"), QString(), rdpColorDepthChoices(),
              QString::number(current.colorDepth), QStringLiteral("colors bits"),
              [](RdpOptions &o, const QString &v) { o.colorDepth = v.toInt(); });
    addChoice(display, QStringLiteral("Connection quality"),
              QStringLiteral("Lower quality turns off wallpaper, themes, animations, and font "
                             "smoothing on the remote side, which helps on slow links."),
              rdpQualityChoices(), current.quality,
              QStringLiteral("performance experience bandwidth wallpaper"),
              [](RdpOptions &o, const QString &v) { o.quality = v; });
    addSwitch(display, QStringLiteral("Modern graphics"),
              QStringLiteral("The RDP 8 graphics pipeline: smoother and lighter on the network, "
                             "with H.264 video coding on Windows. Turn off for old servers that "
                             "draw incorrectly. Needs 32-bit colour."),
              current.graphicsPipeline, QStringLiteral("gfx h264 avc remotefx codec performance"),
              [](RdpOptions &o, int v) { o.graphicsPipeline = v; });
    addSwitch(display, QStringLiteral("Sharp on high-DPI screens"),
              QStringLiteral("Uses the screen's full resolution and asks Windows to scale text and "
                             "icons to match, instead of enlarging a smaller, blurry desktop."),
              current.highDpi, QStringLiteral("hidpi retina scaling 4k zoom"),
              [](RdpOptions &o, int v) { o.highDpi = v; });
    addSwitch(display, QStringLiteral("Full screen uses all monitors"),
              QStringLiteral("In full screen (Ctrl+Alt+Enter by default), the remote desktop gets one monitor "
                             "per local monitor. Needs a server that allows several monitors; "
                             "not available on Wayland."),
              current.allMonitors, QStringLiteral("multi monitor multimon screens span"),
              [](RdpOptions &o, int v) { o.allMonitors = v; });

    addChoice(resources, QStringLiteral("Keyboard layout"),
              QStringLiteral("The remote session's layout. Keys are sent by position, so this "
                             "decides which characters they type there."),
              rdpKeyboardChoices(), current.keyboardLayout,
              QStringLiteral("keyboard language layout locale"),
              [](RdpOptions &o, const QString &v) { o.keyboardLayout = v; });
    addSwitch(resources, QStringLiteral("Share clipboard text"),
              QStringLiteral("Copy text here and paste it on the remote computer, and the other "
                             "way round."),
              current.clipboardText, QStringLiteral("copy paste clipboard text"),
              [](RdpOptions &o, int v) { o.clipboardText = v; });
    addSwitch(resources, QStringLiteral("Share files through the clipboard"),
              QStringLiteral("Copy files here (or drop them onto the remote screen) and paste "
                             "them on the remote computer with Ctrl+V. Files copied there can be "
                             "saved here from a bar in the tab."),
              current.clipboardFiles, QStringLiteral("copy paste files drag drop transfer"),
              [](RdpOptions &o, int v) { o.clipboardFiles = v; });

    addChoice(connection, QStringLiteral("Security"),
              QStringLiteral("Automatic picks the strongest the server offers. Legacy RDP "
                             "encryption is only for very old servers."),
              rdpSecurityChoices(), current.security,
              QStringLiteral("nla tls encryption credssp"),
              [](RdpOptions &o, const QString &v) { o.security = v; });
    addSwitch(connection, QStringLiteral("Ask for the password before connecting"),
              QStringLiteral("Off: when no password is saved, connect first and log on at the "
                             "remote computer's own screen (for Linux xrdp and older servers; "
                             "Windows usually requires NLA, which needs it up front)."),
              current.askCredentials, QStringLiteral("credentials login logon prompt password"),
              [](RdpOptions &o, int v) { o.askCredentials = v; });
    addReconnectPreferenceRows(connection, current.reconnect,
                               QStringLiteral("When the network drops, it resumes the same remote session."),
                               QStringLiteral("reconnect network drop resume"), [update](const auto &edit) {
                                   update([&edit](RdpOptions &o) { edit(o.reconnect); });
                               });
    addSwitch(connection, QStringLiteral("Administrator session"),
              QStringLiteral("Connects to the server's console session (mstsc /admin)."),
              current.adminSession, QStringLiteral("console admin"),
              [](RdpOptions &o, int v) { o.adminSession = v; });
    addText(connection, QStringLiteral("RD Gateway"),
            QStringLiteral("For company networks that reach computers through a Remote Desktop "
                           "Gateway: host or host:port (443 if not given)."),
            current.gateway, QStringLiteral("None (connect directly)"),
            QStringLiteral("gateway rdg tsgateway proxy"),
            [](RdpOptions &o, const QString &v) { o.gateway = v; });
    addText(connection, QStringLiteral("Gateway user"),
            QStringLiteral("DOMAIN\\user or user@domain. Empty logs on to the gateway with each "
                           "session's own credentials."),
            current.gatewayUser, QStringLiteral("Same as the session"),
            QStringLiteral("gateway user credentials"),
            [](RdpOptions &o, const QString &v) { o.gatewayUser = v; });
    connection->addRow(QStringLiteral("Per session"),
                       QStringLiteral("Every RDP session can override these in its own settings "
                                      "(Sessions → Edit…), and can also start a "
                                      "program instead of the desktop."),
                       nullptr, QStringLiteral("override start program"));

    // Trusted certificates: FreeRDP keeps one PEM file per host:port.
    auto *certificates = page->addCard(QStringLiteral("Trusted certificates"));
    auto *list = new QListWidget;
    showRows(list); // five rows, more scroll
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    const QString folder = portableFilePath(QStringLiteral("settings/rdp/server"));
    auto reload = [list, folder] {
        list->clear();
        for (const auto &file : QDir(folder).entryList({QStringLiteral("*.pem")}, QDir::Files, QDir::Name)) {
            auto name = file.chopped(4);
            const int underscore = name.lastIndexOf(QLatin1Char('_'));
            auto *item = new QListWidgetItem(
                underscore > 0 ? QStringLiteral("%1 (port %2)").arg(name.left(underscore), name.mid(underscore + 1))
                               : name);
            item->setData(Qt::UserRole, file);
            list->addItem(item);
        }
    };
    reload();
    auto *forget = new QPushButton(QStringLiteral("Forget selected"));
    certificates->addRow(QStringLiteral("Computers you trusted"),
                         QStringLiteral("Forget one after its certificate was renewed or the "
                                        "computer was reinstalled; you will be asked again."),
                         forget, QStringLiteral("certificate fingerprint trust pem"));
    certificates->addWideRow(list, QStringLiteral("rdp certificates trusted"));
    connect(forget, &QPushButton::clicked, this, [this, list, folder, reload] {
        const auto selected = list->selectedItems();
        if (selected.isEmpty())
            return;
        if (QMessageBox::question(this, QStringLiteral("Forget Certificates"),
                                  QStringLiteral("Forget %1 trusted certificate(s)?").arg(selected.size()))
            != QMessageBox::Yes)
            return;
        for (const auto *item : selected)
            QFile::remove(QDir(folder).filePath(item->data(Qt::UserRole).toString()));
        reload();
    });
}

void PreferencesWindow::buildSftpPage()
{
    auto *page = addPage(QStringLiteral("sftp"), QStringLiteral("Files & transfers"));
    auto update = PREFERENCE_UPDATER(SftpPreferences, sftpPreferences, setSftpPreferences);
    const auto current = m_mainWindow->sftpPreferences();

    auto *browsing = page->addCard(QStringLiteral("Browsing"));
    auto *hidden = toggle(current.showHidden);
    browsing->addRow(QStringLiteral("Show hidden files"),
                     QStringLiteral("Files and folders whose names start with a dot. Applies when "
                                    "a folder is next listed."),
                     hidden, QStringLiteral("dotfiles"));
    bindToggle(this, hidden, update, &SftpPreferences::showHidden);
    auto *places = toggle(current.showPlaces);
    browsing->addRow(QStringLiteral("Show . and .. entries"),
                     QStringLiteral("At the top of the list, as in classic file-transfer programs: "
                                    "\"..\" opens the folder above, \".\" lists this one again. Drop "
                                    "files on them to upload or move there. Applies when a folder is "
                                    "next listed."),
                     places, QStringLiteral("parent up dot"));
    bindToggle(this, places, update, &SftpPreferences::showPlaces);
    auto *confirmDelete = toggle(current.confirmDelete);
    browsing->addRow(QStringLiteral("Ask before deleting"), QString(), confirmDelete,
                     QStringLiteral("confirm remove"));
    bindToggle(this, confirmDelete, update, &SftpPreferences::confirmDelete);

    auto *downloads = page->addCard(QStringLiteral("Downloads"));
    downloads->addRow(QStringLiteral("Download folder"),
                      QStringLiteral("Empty uses your Downloads folder."),
                      pathPicker(current.downloadFolder, QStringLiteral("Downloads"), true,
                                 [update](const QString &path) {
                                     update([&](SftpPreferences &v) { v.downloadFolder = path; });
                                 }),
                      QStringLiteral("save location"));
    auto *ask = toggle(current.askDownloadFolder);
    downloads->addRow(QStringLiteral("Ask where to save each download"), QString(), ask,
                      QStringLiteral("save location dialog"));
    bindToggle(this, ask, update, &SftpPreferences::askDownloadFolder);
    auto *open = toggle(current.openFolderAfterDownload);
    downloads->addRow(QStringLiteral("Open the folder when a download finishes"), QString(), open,
                      QStringLiteral("explorer file manager"));
    bindToggle(this, open, update, &SftpPreferences::openFolderAfterDownload);

    auto *uploads = page->addCard(QStringLiteral("Uploads"));
    auto *temporary = choiceBox({{QStringLiteral("above"), QStringLiteral("Files above a size")},
                                 {QStringLiteral("all"), QStringLiteral("All files")},
                                 {QStringLiteral("off"), QStringLiteral("Off (write in place)")}},
                                current.temporaryUpload);
    uploads->addRow(QStringLiteral("Upload to a temporary name first"),
                    QStringLiteral("The file is written as name.xxxxxx.filepart and replaces the old one "
                                   "only when complete, so a dropped connection never leaves a "
                                   "half-written file. For SFTP, SCP, and FTP."),
                    temporary, QStringLiteral("filepart partial atomic replace winscp safe upload"));
    auto *threshold = spinBox(0, 1024 * 1024, current.temporaryUploadKb, QStringLiteral(" KB"));
    uploads->addRow(QStringLiteral("Size from which to use it"), QString(), threshold,
                    QStringLiteral("filepart threshold"));
    const auto updateThreshold = [temporary, threshold] {
        threshold->setEnabled(temporary->currentData().toString() == QStringLiteral("above"));
    };
    connect(temporary, &QComboBox::activated, this, [update, temporary, updateThreshold] {
        update([&](SftpPreferences &v) { v.temporaryUpload = temporary->currentData().toString(); });
        updateThreshold();
    });
    bindSpin(this, threshold, update, &SftpPreferences::temporaryUploadKb);
    updateThreshold();

    auto *conflicts = page->addCard(QStringLiteral("When a file already exists"));
    auto *conflict = choiceBox({{QStringLiteral("ask"), QStringLiteral("Ask me")},
                                {QStringLiteral("rename"), QStringLiteral("Keep both")},
                                {QStringLiteral("overwrite"), QStringLiteral("Overwrite")},
                                {QStringLiteral("skip"), QStringLiteral("Skip")}},
                               current.conflict);
    conflicts->addRow(QStringLiteral("Action"),
                      QStringLiteral("For uploads and downloads alike."), conflict,
                      QStringLiteral("conflict overwrite replace skip rename"));
    bindChoice(this, conflict, update, &SftpPreferences::conflict);

    auto *editing = page->addCard(QStringLiteral("Editing remote files"));
    auto *editor = new ProgramPicker(ProgramPicker::Kind::TextEditor, current.editor,
                                     QStringLiteral("The system's program for each file type"));
    editing->addRow(QStringLiteral("Editor"),
                    QStringLiteral("Edit (or double-click a file) opens it here; each save uploads "
                                   "it again. Choose a program found on this computer, browse for "
                                   "one, or type a command with its arguments."),
                    editor, QStringLiteral("edit editor open text notepad code program"));
    connect(editor, &ProgramPicker::changed, this, [update, editor] {
        update([&](SftpPreferences &v) { v.editor = editor->value(); });
    });
}

void PreferencesWindow::buildSecurityPage()
{
    auto *mainWindow = m_mainWindow;
    auto *page = addPage(QStringLiteral("vault"), QStringLiteral("Vault"));
    auto update = PREFERENCE_UPDATER(SecurityPreferences, securityPreferences, setSecurityPreferences);
    const auto current = mainWindow->securityPreferences();

    auto *vault = page->addCard(QStringLiteral("Credential vault"));
    auto *state = new QLabel;
    auto *lockButton = new QPushButton;
    auto refreshState = [mainWindow, state, lockButton] {
        auto &v = mainWindow->vault();
        state->setText(!v.exists()       ? QStringLiteral("Not created")
                       : v.isUnlocked() ? QStringLiteral("Unlocked")
                                        : QStringLiteral("Locked"));
        lockButton->setText(!v.exists() ? QStringLiteral("Create…")
                            : v.isUnlocked() ? QStringLiteral("Lock now")
                                             : QStringLiteral("Unlock…"));
    };
    refreshState();
    auto *stateWidget = new QWidget;
    auto *stateLayout = new QHBoxLayout(stateWidget);
    stateLayout->setContentsMargins(0, 0, 0, 0);
    stateLayout->addWidget(state);
    stateLayout->addWidget(lockButton);
    vault->addRow(QStringLiteral("Vault"),
                  QStringLiteral("Session passwords are encrypted with your master password "
                                 "(Argon2id and XChaCha20-Poly1305)."),
                  stateWidget, QStringLiteral("lock unlock master password"));
    connect(lockButton, &QPushButton::clicked, this, [mainWindow, refreshState] {
        if (mainWindow->vault().isUnlocked())
            mainWindow->vault().lock();
        else
            mainWindow->unlockVault();
        refreshState();
    });
    // The vault can also be locked from the menu or by auto-lock.
    auto *stateTimer = new QTimer(state);
    connect(stateTimer, &QTimer::timeout, state, refreshState);
    stateTimer->start(2000);

    auto *change = new QPushButton(QStringLiteral("Change…"));
    vault->addRow(QStringLiteral("Master password"),
                  QStringLiteral("Re-encrypts the vault with a new password. The old one stops "
                                 "working at once, also in copies of this folder you make later."),
                  change, QStringLiteral("change master password rekey"));
    connect(change, &QPushButton::clicked, this, [this, mainWindow, refreshState] {
        if (!mainWindow->vault().exists()) {
            QMessageBox::information(this, QStringLiteral("Change Master Password"),
                                     QStringLiteral("Create the vault first."));
            return;
        }
        MasterPasswordDialog dialog(MasterPasswordDialog::Mode::Change, this);
        if (dialog.exec() != QDialog::Accepted)
            return;
        auto oldPassword = dialog.currentPassword();
        auto newPassword = dialog.newPassword();
        QString error;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        mainWindow->vault().changeMasterPassword(oldPassword, newPassword, &error);
        QApplication::restoreOverrideCursor();
        oldPassword.fill(QChar(0));
        newPassword.fill(QChar(0));
        if (error.isEmpty())
            QMessageBox::information(this, QStringLiteral("Change Master Password"),
                                     QStringLiteral("The master password was changed."));
        else
            QMessageBox::warning(this, QStringLiteral("Change Master Password"), error);
        refreshState();
    });

    auto *strength = choiceBox({{QStringLiteral("strong"), QStringLiteral("Strong (256 MB)")},
                                {QStringLiteral("standard"), QStringLiteral("Standard (64 MB)")}},
                               current.vaultKeyStrength);
    vault->addRow(QStringLiteral("Vault key strength"),
                  QStringLiteral("How hard the master password is to guess from a copy of the "
                                 "vault. Strong takes about a second and 256 MB of memory to "
                                 "unlock; choose Standard on computers with little memory. Applies "
                                 "the next time the vault is unlocked. Earlier versions (up to "
                                 "0.7.0-rc.2) cannot open a vault saved by this one (the old file "
                                 "is kept as credentials.v1.vault)."),
                  strength, QStringLiteral("argon2 kdf key derivation memory cost"));
    bindChoice(this, strength, update, &SecurityPreferences::vaultKeyStrength);

    page = addPage(QStringLiteral("locking"), QStringLiteral("Locking"));
    auto *locking = page->addCard(QStringLiteral("Locking"));
    auto *autoLock = spinBox(0, 24 * 60, current.autoLockMinutes, QStringLiteral(" min"),
                             QStringLiteral("Never"));
    locking->addRow(QStringLiteral("Lock after inactivity"),
                    QStringLiteral("Locks the vault when you have not used the keyboard or mouse in "
                                   "OpsRemote for this long. Open tabs stay connected."),
                    autoLock, QStringLiteral("auto lock idle timeout"));
    bindSpin(this, autoLock, update, &SecurityPreferences::autoLockMinutes);
    auto *minimize = toggle(current.lockOnMinimize);
    locking->addRow(QStringLiteral("Lock when the window is minimized"), QString(), minimize,
                    QStringLiteral("auto lock"));
    bindToggle(this, minimize, update, &SecurityPreferences::lockOnMinimize);
    auto *startup = toggle(current.unlockAtStartup);
    locking->addRow(QStringLiteral("Ask for the master password at startup"),
                    QStringLiteral("Otherwise it is asked when a session first needs it."),
                    startup, QStringLiteral("unlock start"));
    bindToggle(this, startup, update, &SecurityPreferences::unlockAtStartup);

    page = addPage(QStringLiteral("passwords"), QStringLiteral("Passwords"));
    auto *storage = page->addCard(QStringLiteral("Where new passwords are kept"));
    auto *store = choiceBox({{QStringLiteral("vault"), QStringLiteral("Vault")},
                             {QStringLiteral("system"), QStringLiteral("System")},
                             {QStringLiteral("both"), QStringLiteral("Both")}},
                            current.passwordStore);
    store->setAccessibleName(QStringLiteral("Where new passwords are kept"));
    storage->addRow(QString(),
                    QStringLiteral("The vault has a master password and travels with the folder. "
                                   "The system store stays on this computer."),
                    store, QStringLiteral("password storage keyring credential manager secret service keychain"));
    bindChoice(this, store, update, &SecurityPreferences::passwordStore);
    auto *storeNote = AvailabilityNote::beside(
        store, [] {
            QString reason;
            return SystemCredentials::isAvailable(&reason) ? QString() : reason;
        },
        [store](bool available) {
            // The system store's choices wait for it (the current one stays).
            if (auto *model = qobject_cast<QStandardItemModel *>(store->model())) {
                for (const auto *key : {"system", "both"}) {
                    const int row = store->findData(QLatin1String(key));
                    if (auto *item = model->item(row))
                        item->setEnabled(available || row == store->currentIndex());
                }
            }
        });
    storeNote->check();
    auto *offer = toggle(current.offerToSave);
    storage->addRow(QStringLiteral("Offer to save passwords typed at log-on"), QString(),
                    offer, QStringLiteral("remember save typed password prompt"));
    bindToggle(this, offer, update, &SecurityPreferences::offerToSave);
    auto *saved = page->addCard(QStringLiteral("Saved passwords"));
    saved->addWideRow(new PasswordsPanel(mainWindow->passwordSources(), saved),
                      QStringLiteral("saved passwords manage show copy change delete merge sync export migrate vault system store"));
    page->fillWith(saved);
}

void PreferencesWindow::buildConnectionInfoPage()
{
    auto *page = addPage(QStringLiteral("connection-info"), QStringLiteral("Connection info"));
    auto update = PREFERENCE_UPDATER(ConnectionInfoPreferences, connectionInfoPreferences,
                                     setConnectionInfoPreferences);
    const auto current = m_mainWindow->connectionInfoPreferences();
    auto *card = page->addCard(QStringLiteral("Where to show how a connection is protected"));
    // Faded, like the explanations under every setting.
    auto *intro = secondaryLabel(QStringLiteral(
        "For every tab: SSH, SFTP and SCP (key exchange, post-quantum or not, cipher, host key), "
        "RDP and VNC (TLS, security type, certificate), FTP, Telnet, Rlogin, Mosh and local tabs. "
        "SSH uses post-quantum key exchange (ML-KEM, sntrup761) whenever the server offers it."),
        nullptr);
    card->addWideRow(intro, QStringLiteral("post quantum mlkem kex cipher encryption tls"));
    auto *tooltip = toggle(current.tabToolTip);
    card->addRow(QStringLiteral("Tab tooltip"),
                 QStringLiteral("One line under the host when you hold the pointer over a tab, "
                                "e.g. \"Post-quantum key exchange (ML-KEM)\"."),
                 tooltip, QStringLiteral("hover"));
    bindToggle(this, tooltip, update, &ConnectionInfoPreferences::tabToolTip);
    auto *indicator = toggle(current.statusIndicator);
    card->addRow(QStringLiteral("Status bar indicator"),
                 QStringLiteral("A lock in the status bar for the current tab or pane: "
                                "post-quantum, encrypted, weak encryption, not encrypted or local. Also on the bar at "
                                "the top of a full-screen remote desktop (RDP, VNC). Click it for "
                                "the details."),
                 indicator, QStringLiteral("lock icon"));
    bindToggle(this, indicator, update, &ConnectionInfoPreferences::statusIndicator);
    auto *menu = toggle(current.menuItem);
    card->addRow(QStringLiteral("Connection Info… menu item"),
                 QStringLiteral("In the tab's and the terminal's right-click menus and in the Tabs "
                                "menu: a window with all the details."),
                 menu, QStringLiteral("details window"));
    bindToggle(this, menu, update, &ConnectionInfoPreferences::menuItem);
}

void PreferencesWindow::buildLoggingPage()
{
    auto *page = addPage(QStringLiteral("logging"), QStringLiteral("Session logging"));
    auto update = PREFERENCE_UPDATER(LoggingPreferences, loggingPreferences, setLoggingPreferences);
    const auto current = m_mainWindow->loggingPreferences();

    auto *card = page->addCard();
    auto *enabled = toggle(current.enabled);
    card->addRow(QStringLiteral("Log terminal output"),
                 QStringLiteral("Every tab writes what it shows to a file, one file per tab and "
                                "connection. Starts and stops in open tabs at once."),
                 enabled, QStringLiteral("record history audit"));
    bindToggle(this, enabled, update, &LoggingPreferences::enabled);
    card->addRow(QStringLiteral("Log folder"),
                 QStringLiteral("Empty uses settings/logs. A relative folder is inside the "
                                "portable folder, so logs travel with it."),
                 pathPicker(current.folder, QStringLiteral("settings/logs"), true,
                            [update](const QString &path) {
                                const auto relative = QDir(portableHome()).relativeFilePath(path);
                                update([&](LoggingPreferences &v) {
                                    v.folder = path.isEmpty() || relative.startsWith(QStringLiteral(".."))
                                                   ? path : relative;
                                });
                            }),
                 QStringLiteral("directory location"));
    auto *timestamps = toggle(current.timestamps);
    card->addRow(QStringLiteral("Add a timestamp to each line"), QString(), timestamps,
                 QStringLiteral("time"));
    bindToggle(this, timestamps, update, &LoggingPreferences::timestamps);
    auto *plain = toggle(current.plainText);
    card->addRow(QStringLiteral("Plain text"),
                 QStringLiteral("Removes colours and other terminal control codes, so logs read "
                                "well in any text editor."),
                 plain, QStringLiteral("ansi escape strip"));
    bindToggle(this, plain, update, &LoggingPreferences::plainText);
    auto *total = spinBox(0, 1024 * 1024, current.maxTotalMb, QStringLiteral(" MB"), QStringLiteral("No limit"));
    total->setSingleStep(50);
    total->setKeyboardTracking(false); // not at "2" on the way to "200"
    card->addRow(QStringLiteral("All logs together"),
                 QStringLiteral("Over this size the oldest log files are deleted; long logs go on in a new file, so that their old "
                                "parts can go too. Recordings are not counted and never deleted. 0 is no limit."),
                 total, QStringLiteral("retention maximum size limit delete old rotate"));
    connect(total, &QSpinBox::valueChanged, this, [update](int value) {
        update([&](LoggingPreferences &v) {
            v.maxTotalMb = value;
            v.limitKnown = true;
        });
    });
    auto *open = new QPushButton(QStringLiteral("Open log folder"));
    card->addRow(QStringLiteral("Logs"), QString(), open, QStringLiteral("browse"));
    connect(open, &QPushButton::clicked, this, [mainWindow = m_mainWindow] {
        const auto folder = sessionLogFolder(mainWindow->loggingPreferences());
        QDir().mkpath(folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    });

    auto *recordings = page->addCard(QStringLiteral("Recordings"));
    auto *record = toggle(current.record);
    recordings->addRow(QStringLiteral("Record every session"),
                       QStringLiteral("Saves each terminal tab as an asciinema recording (.cast) "
                                      "in the log folder, to replay later with its timing (Tools "
                                      "→ Play Recording…, or asciinema). A single tab can also be "
                                      "recorded from its right-click menu."),
                       record, QStringLiteral("record replay asciinema cast audit training video"));
    bindToggle(this, record, update, &LoggingPreferences::record);
}

void PreferencesWindow::buildSnippetsPage()
{
    auto *mainWindow = m_mainWindow;
    auto *page = addPage(QStringLiteral("snippets"), QStringLiteral("Commands"));

    auto *commands = page->addCard(QStringLiteral("Commands"));
    commands->addRow(QStringLiteral("Saved commands"),
                     QStringLiteral("Kept in the main window's Commands tab (View → Commands Tab), in "
                                    "groups: double-click one to send it to the current tab, or use "
                                    "Sessions → Send Snippet and the terminal's right-click menu. A "
                                    "command can also run a saved script."),
                     nullptr, QStringLiteral("snippets commands macro text"));
    addLinkRow(commands, QStringLiteral("Ask before sending several lines"),
               QStringLiteral("The same setting as asking before a paste of several lines."),
               QStringLiteral("Workspace → Mouse & clipboard"), QStringLiteral("mouse"),
               QStringLiteral("confirm multiline commands snippets edit"),
               {QStringLiteral("Confirm multi-line paste")});
    Q_UNUSED(mainWindow);

    auto *broadcast = page->addCard(QStringLiteral("Broadcast"));
    broadcast->addRow(QStringLiteral("Type into every SSH tab at once"),
                      QStringLiteral("Turn it on and off with View → Broadcast Typing to All SSH "
                                     "Tabs (Ctrl+Shift+B by default). A red BROADCAST sign shows "
                                     "in the status bar while it is on."),
                      nullptr, QStringLiteral("multi exec cluster all tabs send"));
}

void PreferencesWindow::buildHighlightsPage()
{
    auto *mainWindow = m_mainWindow;
    auto *page = addPage(QStringLiteral("highlights"), QStringLiteral("Highlight rules"));
    auto *card = page->addCard();
    auto *table = editorTable({QStringLiteral("On"), QStringLiteral("Colour"), QStringLiteral("Bold"),
                               QStringLiteral("Match case"), QStringLiteral("Pattern")});
    auto *buttons = new QWidget;
    auto *buttonLayout = new QHBoxLayout(buttons);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    auto *add = new QPushButton(QStringLiteral("Add"), buttons);
    auto *remove = new QPushButton(QStringLiteral("Remove"), buttons);
    buttonLayout->addWidget(add);
    buttonLayout->addWidget(remove);
    card->addRow(QStringLiteral("Colour matching text"),
                 QStringLiteral("Words or regular expressions coloured in SSH output, for example "
                                "error, warning, or your production host names. Full-screen "
                                "programs such as vim are left alone. Double-click the colour to "
                                "change it."),
                 buttons, QStringLiteral("regex keyword color highlight"));
    auto *box = new TableBox(table, TableBox::Rows::Settings);
    new PanelMenu(table);
    card->addWideRow(box, QStringLiteral("highlight rules regex pattern"));
    auto checkItem = [](bool checked) {
        auto *item = new QTableWidgetItem;
        item->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        return item;
    };
    auto addRow = [table, checkItem](const HighlightRule &rule) {
        const QSignalBlocker blocker(table);
        const int row = table->rowCount();
        table->insertRow(row);
        table->setItem(row, 0, checkItem(rule.enabled));
        auto *colour = new QTableWidgetItem(rule.color.name());
        colour->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        colour->setBackground(rule.color);
        colour->setForeground(Readable::on(rule.color));
        table->setItem(row, 1, colour);
        table->setItem(row, 2, checkItem(rule.bold));
        table->setItem(row, 3, checkItem(rule.caseSensitive));
        table->setItem(row, 4, new QTableWidgetItem(rule.pattern));
    };
    for (const auto &rule : mainWindow->highlightRules())
        addRow(rule);
    box->showWhole({0, 1, 2, 3});
    auto save = [this, mainWindow, table] {
        QList<HighlightRule> rules;
        QStringList invalid;
        for (int row = 0; row < table->rowCount(); ++row) {
            const auto pattern = table->item(row, 4) ? table->item(row, 4)->text() : QString();
            if (pattern.isEmpty())
                continue;
            if (!QRegularExpression(pattern).isValid())
                invalid.append(pattern);
            rules.append({pattern, QColor(table->item(row, 1)->text()),
                          table->item(row, 2)->checkState() == Qt::Checked,
                          table->item(row, 3)->checkState() == Qt::Checked,
                          table->item(row, 0)->checkState() == Qt::Checked});
        }
        mainWindow->setHighlightRules(rules);
        if (!invalid.isEmpty())
            QMessageBox::warning(this, QStringLiteral("Highlight Rules"),
                                 QStringLiteral("These patterns are not valid regular expressions "
                                                "and are ignored:\n%1").arg(invalid.join(QLatin1Char('\n'))));
    };
    connect(table, &QTableWidget::itemChanged, this, save);
    connect(table, &QTableWidget::cellDoubleClicked, this, [this, table, save](int row, int column) {
        if (column != 1)
            return;
        const auto colour = QColorDialog::getColor(QColor(table->item(row, 1)->text()), this);
        if (!colour.isValid())
            return;
        {
            const QSignalBlocker blocker(table);
            auto *item = table->item(row, 1);
            item->setText(colour.name());
            item->setBackground(colour);
            item->setForeground(Readable::on(colour));
        }
        save();
    });
    connect(add, &QPushButton::clicked, this, [table, addRow] {
        addRow({QStringLiteral("\\bpattern\\b"), QColor(0x3d, 0x8b, 0xfd), false, false, true});
        table->setCurrentCell(table->rowCount() - 1, 4);
        table->editItem(table->item(table->rowCount() - 1, 4));
    });
    connect(remove, &QPushButton::clicked, this, [table, save] {
        QList<int> rows;
        for (const auto *item : table->selectedItems())
            rows.append(item->row());
        std::sort(rows.begin(), rows.end(), std::greater<>());
        rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
        for (int row : rows)
            table->removeRow(row);
        save();
    });
}

// How administrator terminals start, for sessions that do not choose. (Which
// shell a terminal runs is the Local session's choice.)
void PreferencesWindow::buildLocalShellPage()
{
    auto *page = addPage(QStringLiteral("local-shell"), QStringLiteral("Administrator"));
    auto update = PREFERENCE_UPDATER(LocalShellPreferences, localShellPreferences,
                                     setLocalShellPreferences);
    const auto current = m_mainWindow->localShellPreferences();
    auto *admin = page->addCard(QStringLiteral("Run as administrator"));
#ifdef Q_OS_WIN
    admin->addRow(QStringLiteral("Administrator terminals"),
                  QStringLiteral("Local sessions with Run as administrator, File → New Local Terminal "
                                 "(Administrator), or Administrator in the split pane chooser. "
                                 "Windows asks first (UAC); a standard user types an "
                                 "administrator's name and password. Sessions can choose their "
                                 "own way."),
                  nullptr, QStringLiteral("admin elevated uac runas root"));
    auto *sudo = toggle(current.useSudo);
    admin->addRow(QStringLiteral("Use Windows sudo when it is turned on"),
                  QStringLiteral("Windows 11's sudo, if an administrator turned it on in inline "
                                 "mode (Settings → System → For developers). Otherwise OpsRemote "
                                 "starts the shell through its own elevated helper."),
                  sudo, QStringLiteral("sudo inline"));
    bindToggle(this, sudo, update, &LocalShellPreferences::useSudo);
#else
    auto *method = choiceBox(elevationChoices(), current.linuxElevation);
    admin->addRow(QStringLiteral("Run as root with"),
                  QStringLiteral("For Local sessions with Run as administrator, File → New Local Terminal "
                                 "(Administrator), and Administrator in the split pane chooser. "
                                 "Sessions can choose their own way."),
                  method, QStringLiteral("admin root sudo pkexec polkit"));
    bindChoice(this, method, update, &LocalShellPreferences::linuxElevation);
#endif
}

// What is drawn beyond colours; more cards can follow.
void PreferencesWindow::buildEffectsPage()
{
    using namespace SeeThrough;
    auto *page = addPage(QStringLiteral("appearance-effects"), QStringLiteral("Effects"));
    auto *card = page->addCard(QStringLiteral("Transparency"));
    const QString words = QStringLiteral("see-through transparent translucent opacity glass effect");
    const QString problem = Platform::problem(Platform::Feature::SeeThroughWindows);
    auto *enabled = new ToggleSwitch;
    enabled->setEnabled(problem.isEmpty());
    card->addRow(QStringLiteral("See-through windows"),
                 problem.isEmpty() ? QStringLiteral("How much of what is behind shows through each part: 0 is solid, 100 lets half of it through. Text, icons "
                                                    "and remote desktops always stay solid. Belongs to the look.")
                                   : problem,
                 enabled, words);

    struct Row
    {
        Part part;
        const char *title, *description, *group; // group: a heading above it
    };
    static constexpr Row rows[] = {
        {Part::Background, "Background", "Around the cards, with menu bar, toolbar, side panels and status bar.", "Windows"},
        {Part::Cards, "Cards", "The areas that hold fields, tables and settings.", nullptr},
        {Part::Messages, "Message boxes", "Questions, warnings and errors.", nullptr},
        {Part::Buttons, "Buttons and tabs", "Also drop-downs. The main button (Start, Send…) stays solid.", "In the windows"},
        {Part::Headings, "Table headings", "The title row of every table and list.", nullptr},
        {Part::Tables, "Tables and lists", "The rows, also the session list.", nullptr},
        {Part::Fields, "Text fields", "Where you type, and longer texts.", nullptr},
        {Part::Terminals, "Terminals", "The background of the text.", "Others"},
        {Part::Lists, "Messages and Transfers lists", "They show the window under them.", nullptr},
        {Part::Menus, "Menus and tooltips", "Menus, and the hints at the mouse pointer.", nullptr},
    };
    static_assert(std::size(rows) == Parts);

    struct Controls
    {
        Part part;
        QSlider *slider;
        QSpinBox *number;
    };
    QList<Controls> all;
    // Shown at once; saved when the hand rests.
    auto *save = new QTimer(page);
    save->setSingleShot(true);
    save->setInterval(300);
    connect(save, &QTimer::timeout, this, [this] { m_mainWindow->setTransparency(current()); });
    for (const auto &row : rows) {
        if (row.group)
            card->addGroup(QString::fromUtf8(row.group), words);
        auto *controls = new QWidget;
        auto *line = new QHBoxLayout(controls);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(12);
        auto *slider = new QSlider(Qt::Horizontal, controls);
        slider->setRange(0, Most);
        slider->setPageStep(10);
        LookChange::follow(slider, "width", [slider] { slider->setFixedWidth(slider->fontMetrics().averageCharWidth() * 30); });
        slider->setAccessibleName(QString::fromUtf8(row.title));
        auto *number = new QSpinBox(controls);
        number->setRange(0, Most);
        number->setObjectName(QStringLiteral("transparencyLevel"));
        number->setAccessibleName(QString::fromUtf8(row.title));
        line->addWidget(slider);
        line->addWidget(number);
        card->addRow(QString::fromUtf8(row.title), QString::fromUtf8(row.description), controls, words);
        connect(slider, &QSlider::valueChanged, number, &QSpinBox::setValue);
        connect(number, &QSpinBox::valueChanged, slider, &QSlider::setValue);
        connect(number, &QSpinBox::valueChanged, this, [save, part = row.part](int level) {
            auto transparency = current();
            transparency.level[size_t(part)] = level;
            set(transparency);
            save->start();
        });
        all.append({row.part, slider, number});
    }
    // As it is now: at the start, and after another look.
    const auto show = [enabled, all] {
        const auto now = current();
        const bool usable = now.enabled && enabled->isEnabled();
        const QSignalBlocker quiet(enabled);
        enabled->setChecked(now.enabled);
        for (const auto &one : all) {
            const QSignalBlocker noNumber(one.number), noSlider(one.slider);
            one.number->setValue(now.of(one.part));
            one.slider->setValue(now.of(one.part));
            one.number->setEnabled(usable);
            one.slider->setEnabled(usable);
        }
    };
    show();
    connect(m_mainWindow, &MainWindow::appearanceChanged, page, show);
    connect(enabled, &QCheckBox::toggled, this, [this](bool on) {
        auto transparency = current();
        transparency.enabled = on;
        m_mainWindow->setTransparency(transparency);
    });
}

void PreferencesWindow::buildSessionListPage()
{
    auto *page = addPage(QStringLiteral("appearance-sessions"), QStringLiteral("Session list"));
    auto update = PREFERENCE_UPDATER(SessionListPreferences, sessionListPreferences,
                                     setSessionListPreferences);
    const auto current = m_mainWindow->sessionListPreferences();

    auto *general = page->addCard(QStringLiteral("General"));
    auto *showSearch = toggle(current.showSearch);
    general->addRow(QStringLiteral("Show the search box"),
                   QStringLiteral("Above the list. Type parts of a name, host, user, protocol, or "
                                  "folder; every word must match. Down goes to the results, Enter "
                                  "opens the first one, Esc clears. Sessions → Search Sessions "
                                  "(Ctrl+Shift+S) jumps to it even when it is hidden."),
                   showSearch, QStringLiteral("filter find search box"));
    bindToggle(this, showSearch, update, &SessionListPreferences::showSearch);
    auto *foldersAtStart = choiceBox({{QStringLiteral("remember"), QStringLiteral("As they were when closed")},
                                      {QStringLiteral("expanded"), QStringLiteral("All expanded")},
                                      {QStringLiteral("collapsed"), QStringLiteral("All collapsed")}},
                                     current.foldersAtStart);
    general->addRow(QStringLiteral("Folders at startup"),
                    QStringLiteral("Which folders are open when OpsRemote starts. As they were: "
                                   "folders it has no record of start collapsed. Pinned and Recent "
                                   "keep their own state."),
                    foldersAtStart, QStringLiteral("expand collapse open closed remember tree"));
    bindChoice(this, foldersAtStart, update, &SessionListPreferences::foldersAtStart);
    auto *pinned = toggle(current.showPinned);
    general->addRow(QStringLiteral("Show Pinned"),
                    QStringLiteral("Sessions pinned with right-click → Pin, at the top of the list."),
                    pinned, QStringLiteral("favourites favorites star"));
    bindToggle(this, pinned, update, &SessionListPreferences::showPinned);
    auto *recent = toggle(current.showRecent);
    general->addRow(QStringLiteral("Show Recent"),
                    QStringLiteral("The sessions opened last, below Pinned."), recent,
                    QStringLiteral("history last used"));
    bindToggle(this, recent, update, &SessionListPreferences::showRecent);
    auto *recentCount = spinBox(1, 20, current.recentCount, QString());
    general->addRow(QStringLiteral("Recent sessions"), QString(), recentCount,
                    QStringLiteral("history count"));
    bindSpin(this, recentCount, update, &SessionListPreferences::recentCount);
    auto *check = toggle(current.checkStatus);
    general->addRow(QStringLiteral("Run background host checks"),
                   QStringLiteral("Off pauses all optional host and serial-port availability "
                                  "checks immediately. On: a filled dot means the host answers "
                                  "on its port; an empty one means it does not. Only knocks on "
                                  "the port; never logs on. Sessions not checked (through a jump host "
                                  "or proxy) show an empty grey circle; with checks off, no dots show."),
                   check, QStringLiteral("reachable online ping up down status"));
    bindToggle(this, check, update, &SessionListPreferences::checkStatus);
    auto *every = spinBox(10, 3600, current.checkSeconds, QStringLiteral(" s"));
    general->addRow(QStringLiteral("Check every"), QString(), every, QStringLiteral("interval"));
    bindSpin(this, every, update, &SessionListPreferences::checkSeconds);
    every->setEnabled(check->isChecked());
    connect(check, &QCheckBox::toggled, every, &QWidget::setEnabled);

    // How the rows of the list look, folders and sessions alike.
    auto *tree = page->addCard(QStringLiteral("Sessions and folders"));
    auto *indentation = spinBox(4, 40, current.indentation, QStringLiteral(" px"));
    tree->addRow(QStringLiteral("Indent per level"),
                    QStringLiteral("How far everything inside a folder, sessions and folders, moves right."),
                    indentation, QStringLiteral("indentation indent nesting width"));
    bindSpin(this, indentation, update, &SessionListPreferences::indentation);
    auto *folderGap = spinBox(0, 30, current.folderGap, QStringLiteral(" px"));
    tree->addRow(QStringLiteral("Space before the icons"),
                    QStringLiteral("Between a folder's arrow or a session's status dot and its icon."),
                    folderGap, QStringLiteral("gap spacing arrow icon align"));
    bindSpin(this, folderGap, update, &SessionListPreferences::folderGap);
    auto *panelWidth = choiceBox({{QStringLiteral("manual"), QStringLiteral("Set by hand")},
                                  {QStringLiteral("open"), QStringLiteral("Fit open folders")},
                                  {QStringLiteral("all"), QStringLiteral("Fit all folders")}},
                                 current.panelWidth);
    tree->addRow(QStringLiteral("Panel width"),
                    QStringLiteral("Set by hand: drag the panel's edge. Fit open folders: as wide as "
                                   "the rows you see; it changes when you open or close a folder. Fit "
                                   "all folders: wide enough for closed folders too; it stays the "
                                   "same when you open or close one."),
                    panelWidth, QStringLiteral("always fit the panel to the list width resize auto size"));
    bindChoice(this, panelWidth, update, &SessionListPreferences::panelWidth);
    auto *columns = page->addCard(QStringLiteral("Columns"));
    auto *host = toggle(current.showHost);
    columns->addRow(QStringLiteral("Host"),
                    QStringLiteral("The status dot and the name always show."), host,
                    QStringLiteral("ip address column"));
    bindToggle(this, host, update, &SessionListPreferences::showHost);
    auto *protocol = toggle(current.showProtocol);
    columns->addRow(QStringLiteral("Protocol"), QString(), protocol,
                    QStringLiteral("ssh rdp vnc column"));
    bindToggle(this, protocol, update, &SessionListPreferences::showProtocol);
    auto *summary = choiceBox({{QStringLiteral("name"), QStringLiteral("After the folder name")},
                               {QStringLiteral("column"), QStringLiteral("In the next column")},
                               {QStringLiteral("off"), QStringLiteral("Disabled")}},
                              current.folderSummary);
    columns->addRow(QStringLiteral("Folder summary"),
                    QStringLiteral("How many hosts of a folder answer, like 3 ● 1 ○. In the next "
                                   "column it lines up with the column after the name."),
                    summary, QStringLiteral("count reachable folder"));
    bindChoice(this, summary, update, &SessionListPreferences::folderSummary);

    auto *windows = page->addCard(QStringLiteral("Session settings windows"));
    auto *revert = toggle(current.showRevertButtons);
    windows->addRow(QStringLiteral("Show a button to go back to the inherited value"),
                    QStringLiteral("In a session's or folder's settings, a setting you changed gets "
                                   "a small ↺ button that returns it to the value from the "
                                   "Preferences or the folder. For windows opened from now on."),
                    revert, QStringLiteral("revert reset inherited default button session"));
    bindToggle(this, revert, update, &SessionListPreferences::showRevertButtons);
}

void PreferencesWindow::buildPresentationPage()
{
    auto *mainWindow = m_mainWindow;
    auto *page = addPage(QStringLiteral("presentation"), QStringLiteral("Presentation mode"));
    auto update = PREFERENCE_UPDATER(PresentationPreferences, presentationPreferences,
                                     setPresentationPreferences);
    const auto current = mainWindow->presentationPreferences();
    auto *card = page->addCard();
    auto *start = new QPushButton(QStringLiteral("Start"));
    card->addRow(QStringLiteral("Presentation mode"),
                 QStringLiteral("For screen sharing, demos, and projectors: bigger terminal text "
                                "and nothing else on screen. Toggle it with View → Presentation "
                                "Mode (Ctrl+Shift+P by default)."),
                 start, QStringLiteral("demo screen share projector big"));
    connect(start, &QPushButton::clicked, this, [this, mainWindow] {
        hide();
        mainWindow->setPresentationMode(true);
    });
    auto *zoom = spinBox(0, 20, current.zoomSteps, QStringLiteral(" steps"));
    card->addRow(QStringLiteral("Enlarge terminal text"), QStringLiteral("Zoom steps, like Ctrl++."),
                 zoom, QStringLiteral("font size zoom"));
    bindSpin(this, zoom, update, &PresentationPreferences::zoomSteps);
    auto *fullScreen = toggle(current.fullScreen);
    card->addRow(QStringLiteral("Full screen"), QString(), fullScreen);
    bindToggle(this, fullScreen, update, &PresentationPreferences::fullScreen);
    auto *panels = toggle(current.hidePanels);
    card->addRow(QStringLiteral("Hide the side panel, toolbar, and status bar"),
                 QStringLiteral("Also keeps session names and hosts in the side panel off "
                                "screen."),
                 panels, QStringLiteral("privacy clean"));
    bindToggle(this, panels, update, &PresentationPreferences::hidePanels);
}

void PreferencesWindow::buildDataPage()
{
    auto *page = addPage(QStringLiteral("locations"), QStringLiteral("Locations"));
    auto current = loadBackupPreferences();

    auto *locations = page->addCard(QStringLiteral("Where your data lives"));
    auto addFolderRow = [this, locations](const QString &title, const QString &description,
                                          const QString &folder, const QString &keywords) {
        auto *open = new QPushButton(QStringLiteral("Open"));
        locations->addRow(title, description + QStringLiteral("\n") + QDir::toNativeSeparators(folder),
                          open, keywords);
        connect(open, &QPushButton::clicked, this, [folder] {
            QDir().mkpath(folder);
            QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
        });
    };
    addFolderRow(QStringLiteral("Settings"),
                 QStringLiteral("Sessions, preferences, the encrypted vault, and trusted host keys. "
                                "Shared by the Linux, Windows and macOS (Intel) programs."),
                 portableFilePath(QStringLiteral("settings")), QStringLiteral("portable usb folder"));
    addFolderRow(QStringLiteral("Backups"), QStringLiteral("Copies of the settings folder."),
                 backupsFolder(), QStringLiteral("restore"));
    addFolderRow(QStringLiteral("Program"),
                 QStringLiteral("The running program. In the package it is unpacked from the "
                                "compressed folder into runtime when OpsRemote starts; older "
                                "copies are removed automatically."),
                 QCoreApplication::applicationDirPath(),
                 QStringLiteral("runtime cache unpacked compressed zstd"));

    page = addPage(QStringLiteral("backups"), QStringLiteral("Backups"));
    auto *backups = page->addCard(QStringLiteral("Backups"));
    auto *onStart = toggle(current.backupOnStart);
    backups->addRow(QStringLiteral("Back up at every start"),
                    QStringLiteral("Logs are not included. The vault stays encrypted in backups."),
                    onStart, QStringLiteral("automatic"));
    connect(onStart, &QCheckBox::toggled, this, [](bool on) {
        auto value = loadBackupPreferences();
        value.backupOnStart = on;
        saveBackupPreferences(value);
    });
    auto *removeRuntime = toggle(current.removeRuntimeOnExit);
    locations->addRow(QStringLiteral("Remove the unpacked program when closing"),
                      QStringLiteral("Deletes runtime after OpsRemote closes, also after a crash or "
                                     "when it was ended by force, unless another window still uses "
                                     "it. Every start then unpacks it again, which takes a few seconds "
                                     "(longer on slow USB sticks); a copy left behind is checked and "
                                     "repaired. Settings are never affected."),
                      removeRuntime, QStringLiteral("runtime cache clean delete traces exit"));
    connect(removeRuntime, &QCheckBox::toggled, this, [](bool on) {
        auto value = loadBackupPreferences();
        value.removeRuntimeOnExit = on;
        saveBackupPreferences(value);
        markRuntimeForRemoval(on);
    });

    auto *keep = spinBox(1, 100, current.keep, QStringLiteral(" backups"));
    backups->addRow(QStringLiteral("Keep the newest"), QString(), keep, QStringLiteral("prune"));
    connect(keep, &QSpinBox::valueChanged, this, [](int value) {
        auto preferences = loadBackupPreferences();
        preferences.keep = value;
        saveBackupPreferences(preferences);
        pruneBackups(value);
    });

    auto *list = new QListWidget;
    showRows(list); // five rows, more scroll
    auto reload = [list] {
        list->clear();
        for (const auto &name : listBackups())
            list->addItem(name);
    };
    reload();
    auto *buttons = new QWidget;
    auto *buttonLayout = new QHBoxLayout(buttons);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    auto *now = new QPushButton(QStringLiteral("Back up now"), buttons);
    auto *restore = new QPushButton(QStringLiteral("Restore selected…"), buttons);
    buttonLayout->addWidget(now);
    buttonLayout->addWidget(restore);
    backups->addRow(QStringLiteral("Saved backups"),
                    QStringLiteral("Restoring first backs up the current settings, then needs a "
                                   "restart of OpsRemote."),
                    buttons, QStringLiteral("restore undo"));
    backups->addWideRow(list, QStringLiteral("backups restore list"));
    connect(now, &QPushButton::clicked, this, [this, reload] {
        QString error;
        if (createBackup(&error).isEmpty())
            QMessageBox::warning(this, QStringLiteral("Back Up"), error);
        pruneBackups(loadBackupPreferences().keep);
        reload();
    });
    connect(restore, &QPushButton::clicked, this, [this, list, reload] {
        auto *item = list->currentItem();
        if (!item)
            return;
        if (QMessageBox::question(this, QStringLiteral("Restore Backup"),
                                  QStringLiteral("Replace the current settings with the backup from "
                                                 "%1? The current settings are backed up first.")
                                      .arg(item->text()))
            != QMessageBox::Yes)
            return;
        QString error;
        if (restoreBackup(item->text(), &error))
            QMessageBox::information(this, QStringLiteral("Restore Backup"),
                                     QStringLiteral("Restored. Restart OpsRemote to use the "
                                                    "restored settings; until then, changes you "
                                                    "make may overwrite them."));
        else
            QMessageBox::warning(this, QStringLiteral("Restore Backup"), error);
        reload();
    });
}

void PreferencesWindow::buildAboutPage()
{
    auto *page = addPage(QStringLiteral("about-program"), QStringLiteral("OpsRemote"));

    auto *product = page->addCard();
    // The program's icon beside its name, so the page shows what OpsRemote is.
    auto *identity = new QWidget;
    auto *identityLayout = new QHBoxLayout(identity);
    identityLayout->setContentsMargins(0, 8, 0, 12);
    identityLayout->setSpacing(16);
    auto *logo = new QLabel(identity);
    logo->setPixmap(programIcon().pixmap(QSize(64, 64), devicePixelRatioF()));
    logo->setFixedSize(64, 64);
    identityLayout->addWidget(logo, 0, Qt::AlignVCenter);
    auto *identityTexts = new QVBoxLayout;
    identityTexts->setSpacing(2);
    auto *name = new QLabel(QStringLiteral("OpsRemote"), identity);
    setHeadingFont(name, 1.0);
    identityTexts->addWidget(name);
    identityTexts->addWidget(new QLabel(
        QStringLiteral("Version %1").arg(QStringLiteral(OPSREMOTE_VERSION)), identity));
    identityTexts->addWidget(
        secondaryLabel(QStringLiteral("A portable terminal and remote-access workspace for Linux, "
                                      "Windows and macOS (Intel). © 2026 Thanos Athanasopoulos."),
                       identity));
    identityLayout->addLayout(identityTexts, 1);
    product->addWideRow(identity, QStringLiteral("opsremote version author creator copyright"));
    // GPLv3's "Appropriate Legal Notices": the licence, how to read it, and
    // that there is no warranty.
    auto *licenceButton = new QPushButton(QStringLiteral("Read Licence"));
    product->addRow(QStringLiteral("Licence"),
                    QStringLiteral("OpsRemote is free software: you can redistribute it and/or "
                                   "modify it under the terms of the GNU General Public License, "
                                   "version 3 or (at your option) any later version. It comes "
                                   "with ABSOLUTELY NO WARRANTY, to the extent permitted by law."),
                    licenceButton, QStringLiteral("licence license gpl warranty free software"));
    connect(licenceButton, &QPushButton::clicked, this, [] {
        // The package's LICENSE file, or the text on gnu.org.
        const QString file = portableFilePath(QStringLiteral("LICENSE"));
        if (!QFile::exists(file)
            || !QDesktopServices::openUrl(QUrl::fromLocalFile(file)))
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.gnu.org/licenses/gpl-3.0.html")));
    });
    auto *sourceButton = new QPushButton(QStringLiteral("Source code"));
    product->addRow(QStringLiteral("Source and licences"),
                    QStringLiteral("github.com/sektorhybrid/OpsRemote. The release packages "
                                   "include LICENSE, THIRD_PARTY.md, and every component's licence "
                                   "texts in licenses/."),
                    sourceButton, QStringLiteral("github source licence license"));
    connect(sourceButton, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/sektorhybrid/OpsRemote")));
    });

    // This copy: where it keeps its data and what it runs on.
    auto *system = page->addCard(QStringLiteral("This copy"));
    auto *openSettings = new QPushButton(QStringLiteral("Open folder"));
    system->addRow(QStringLiteral("Settings folder"),
                   QDir::toNativeSeparators(portableFilePath(QStringLiteral("settings"))),
                   openSettings, QStringLiteral("data portable location path"));
    connect(openSettings, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(portableFilePath(QStringLiteral("settings"))));
    });

    const auto colourScheme = [] {
        switch (QGuiApplication::styleHints()->colorScheme()) {
        case Qt::ColorScheme::Dark: return QStringLiteral("dark");
        case Qt::ColorScheme::Light: return QStringLiteral("light");
        default: return QStringLiteral("not reported");
        }
    };
    const auto diagnostics = [colourScheme] {
        return QStringList{
            QStringLiteral("OpsRemote %1").arg(QStringLiteral(OPSREMOTE_VERSION)),
            QStringLiteral("System: %1 (%2), kernel %3")
                .arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture(),
                     QSysInfo::kernelVersion()),
            QStringLiteral("Qt: %1, platform %2").arg(QString::fromLatin1(qVersion()),
                                                      QGuiApplication::platformName()),
            QStringLiteral("libssh: %1").arg(QString::fromLatin1(ssh_version(0))),
            QStringLiteral("libsodium: %1").arg(QString::fromLatin1(sodium_version_string())),
            QStringLiteral("Colour scheme: %1").arg(colourScheme()),
            QStringLiteral("Data folder: %1").arg(QDir::toNativeSeparators(portableHome())),
        }.join(QLatin1Char('\n'));
    };
    system->addRow(QStringLiteral("System"),
                   QStringLiteral("%1 (%2) · Qt %3 on %4")
                       .arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture(),
                            QString::fromLatin1(qVersion()), QGuiApplication::platformName()),
                   nullptr, QStringLiteral("platform operating system qt diagnostics"));
    auto *copyDiagnostics = new QPushButton(QStringLiteral("Copy"));
    system->addRow(QStringLiteral("Diagnostics"),
                   QStringLiteral("Versions and paths, for reporting a problem."),
                   copyDiagnostics, QStringLiteral("support debug report versions"));
    connect(copyDiagnostics, &QPushButton::clicked, this, [diagnostics, copyDiagnostics] {
        QApplication::clipboard()->setText(diagnostics());
        copyDiagnostics->setText(QStringLiteral("Copied"));
    });

    // Bundled open-source components and their licences.
    page = addPage(QStringLiteral("components"), QStringLiteral("Components"));
    auto *components = page->addCard(QStringLiteral("Open-source components"));
    const QList<QPair<QString, QString>> list{
        {QStringLiteral("Qt %1").arg(QString::fromLatin1(qVersion())), QStringLiteral("LGPL-3.0 · qt.io")},
        {QStringLiteral("QTermWidget (with OpsRemote changes)"), QStringLiteral("GPL-2.0-or-later, parts LGPL-2.0-or-later · github.com/lxqt/qtermwidget")},
        {QStringLiteral("FreeRDP"), QStringLiteral("Apache-2.0 · freerdp.com")},
        {QStringLiteral("LibVNCServer (libvncclient)"), QStringLiteral("GPL-2.0-or-later · libvnc.github.io")},
        {QStringLiteral("libssh %1").arg(QString::fromLatin1(ssh_version(0))), QStringLiteral("LGPL-2.1-or-later · libssh.org")},
        {QStringLiteral("OpenSSL"), QStringLiteral("Apache-2.0 · openssl.org")},
        {QStringLiteral("libsodium %1").arg(QString::fromLatin1(sodium_version_string())), QStringLiteral("ISC · libsodium.org")},
        {QStringLiteral("yaml-cpp"), QStringLiteral("MIT · github.com/jbeder/yaml-cpp")},
        {QStringLiteral("zstd"), QStringLiteral("BSD-3-Clause · facebook.github.io/zstd")},
        {QStringLiteral("zlib, libjpeg-turbo"), QStringLiteral("Zlib, IJG/BSD-3-Clause")},
        {QStringLiteral("ICU (Linux), utf8proc (Windows)"), QStringLiteral("Unicode-3.0, MIT")},
        {QStringLiteral("Kvantum 1.1.8 (with OpsRemote changes)"), QStringLiteral("GPL-3.0-or-later · github.com/tsujan/Kvantum")},
        {QStringLiteral("iTerm2-Color-Schemes"), QStringLiteral("MIT · github.com/mbadolato/iTerm2-Color-Schemes")},
        {QStringLiteral("Icon themes"), QStringLiteral("GPL-3.0, LGPL-3.0, CC-BY-SA-4.0 · licence files in data/icons/<theme>/")},
    };
    for (const auto &component : list)
        components->addRow(component.first, component.second, nullptr,
                           QStringLiteral("licence license credits third-party"));
}

// Cards stand out from the page like in Windows 11. Shades are mixed from the
// palette's text and window colours rather than taken from roles such as
// Midlight, which colour themes do not set and platforms fill in
// inconsistently (dark grey on a light Windows palette).
void PreferencesWindow::applyStyleSheet()
{
    const auto mix = [](const QColor &a, const QColor &b, qreal amount) {
        return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * amount,
                                a.greenF() + (b.greenF() - a.greenF()) * amount,
                                a.blueF() + (b.blueF() - a.blueF()) * amount)
            .name();
    };
    const auto window = palette().color(QPalette::Window);
    const auto text = palette().color(QPalette::Text);
    const auto line = mix(window, text, 0.18);
    const auto hover = mix(window, text, 0.07);
    const auto selected = mix(window, text, 0.11);
    setStyleSheet(QStringLiteral(
        "#settingsDivider { background: %1; border: none; }"
        "QListWidget#settingsNavigation { border: none; background: transparent; }"
        "QListWidget#settingsNavigation::item { padding: 3px 6px; margin: 1px 0; border-radius: 4px;"
        " border-left: 2px solid transparent;"
        " color: palette(text); }"
        "QListWidget#settingsNavigation::item:hover { background: %2; }"
        "QListWidget#settingsNavigation::item:selected { background: %3;"
        " border-left-color: palette(highlight); color: palette(text); }")
                      .arg(line, hover, selected));
}

void PreferencesWindow::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::PaletteChange && !m_applyingStyle) {
        m_applyingStyle = true;
        applyStyleSheet();
        m_navigation->drawIcons();
        m_navigation->setRowHeight(themeValues(m_mainWindow->uiStyle()).pageRow);
        m_applyingStyle = false;
    }
    // Headings have their own font, so follow interface font changes by hand.
    if (event->type() == QEvent::FontChange || event->type() == QEvent::ApplicationFontChange) {
        // Item views keep the font that existed when their delegate was made.
        // Make the Preferences navigation follow the current interface font
        // just like the page text and headings.
        m_navigation->setFont(QApplication::font());
        for (auto *label : findChildren<QLabel *>()) {
            const auto scale = label->property("headingScale");
            if (scale.isValid())
                setHeadingFont(label, scale.toReal());
        }
    }
    QWidget::changeEvent(event);
}
