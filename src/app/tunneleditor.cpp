// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "tunneleditor.h"

#include "plaintexts.h"

#include "elidedcombobox.h"
#include "filedialogs.h"
#include "icons.h"
#include "jumphost.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFontDatabase>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkInterface>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QToolButton>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {

bool darkPalette(const QWidget *widget)
{
    return widget->palette().color(QPalette::Window).lightness() < 128;
}

QColor levelColor(const QWidget *widget, TunnelCard::Level level)
{
    const bool dark = darkPalette(widget);
    switch (level) {
    case TunnelCard::Level::Ok:
        return dark ? QColor(0x81, 0xc7, 0x84) : QColor(0x1e, 0x6b, 0x24);
    case TunnelCard::Level::Working:
        return dark ? QColor(0xff, 0xb7, 0x4d) : QColor(0x8a, 0x53, 0x00);
    case TunnelCard::Level::Problem:
        return dark ? QColor(0xef, 0x9a, 0x9a) : QColor(0xa0, 0x1c, 0x1c);
    case TunnelCard::Level::None:
        break;
    }
    return widget->palette().color(QPalette::PlaceholderText);
}

// Shown before the status text, so the state does not depend on colour.
QString levelMark(TunnelCard::Level level)
{
    switch (level) {
    case TunnelCard::Level::Ok:
        return QStringLiteral("✓ ");
    case TunnelCard::Level::Working:
        return QStringLiteral("… ");
    case TunnelCard::Level::Problem:
        return QStringLiteral("✕ ");
    case TunnelCard::Level::None:
        break;
    }
    return {};
}

bool listensHere(PortForward::Type type)
{
    return type != PortForward::Type::Remote && type != PortForward::Type::ReverseDynamic;
}

QString listenAddress(const PortForward &forward)
{
    return QStringLiteral("%1:%2")
        .arg(forward.allowLan ? QStringLiteral("this computer") : QStringLiteral("localhost"))
        .arg(forward.listenPort);
}

// This computer's network addresses, for "other computers use …".
QStringList ownAddresses()
{
    QStringList addresses;
    for (const auto &address : QNetworkInterface::allAddresses()) {
        if (address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback())
            addresses << address.toString();
    }
    return addresses;
}

// A forward in the list: "Local 8080 → localhost:80".
QString forwardLabel(const PortForward &forward)
{
    const QString listens = QStringLiteral("%1 %2%3").arg(PortForward::typeName(forward.type))
                                .arg(forward.listensOnServer() ? QStringLiteral("server:") : QString())
                                .arg(forward.listenPort);
    if (forward.type == PortForward::Type::Socket)
        return QStringLiteral("%1 → %2").arg(listens, forward.targetHost);
    if (forward.hasTarget())
        return QStringLiteral("%1 → %2:%3").arg(listens, forward.targetHost).arg(forward.targetPort);
    return listens;
}

QIcon downArrow(const QColor &color)
{
    QPixmap pixmap(60, 40); // with a gap before it
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    const QPointF points[] = {{24, 12}, {56, 12}, {40, 30}};
    painter.drawPolygon(points, 3);
    return QIcon(pixmap);
}

// The kinds, with what each one does.
const QList<QPair<PortForward::Type, QString>> &kinds()
{
    static const QList<QPair<PortForward::Type, QString>> all{
        {PortForward::Type::Local, QStringLiteral("A port on this computer reaches a host behind the server")},
        {PortForward::Type::Remote, QStringLiteral("A port on the server reaches a host here")},
        {PortForward::Type::Dynamic, QStringLiteral("A SOCKS proxy here; connections leave from the server")},
        {PortForward::Type::ReverseDynamic, QStringLiteral("A SOCKS proxy on the server; connections leave from here")},
        {PortForward::Type::Socket, QStringLiteral("A port here reaches a Unix socket on the server, such as Docker's")},
        {PortForward::Type::HttpProxy, QStringLiteral("An HTTP proxy here, for programs without SOCKS")}};
    return all;
}

// The open list of kinds: the name, and beside it what it does.
class KindDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        return {nameWidth(option) + option.fontMetrics.horizontalAdvance(index.data(Qt::UserRole + 1).toString()) + 24,
                option.fontMetrics.height() + 10};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const bool chosen = option.state & (QStyle::State_Selected | QStyle::State_MouseOver);
        painter->save();
        painter->fillRect(option.rect, option.palette.color(chosen ? QPalette::Highlight : QPalette::Base));
        painter->setFont(option.font);
        painter->setPen(option.palette.color(chosen ? QPalette::HighlightedText : QPalette::Text));
        const QRect row = option.rect.adjusted(8, 0, -8, 0);
        painter->drawText(row, Qt::AlignLeft | Qt::AlignVCenter, index.data().toString());
        if (!chosen)
            painter->setPen(option.palette.color(QPalette::PlaceholderText));
        painter->drawText(row.adjusted(nameWidth(option), 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                          index.data(Qt::UserRole + 1).toString());
        painter->restore();
    }

private:
    static int nameWidth(const QStyleOptionViewItem &option)
    {
        int widest = 0;
        for (const auto &[type, what] : kinds())
            widest = qMax(widest, option.fontMetrics.horizontalAdvance(PortForward::typeName(type)));
        return widest + 20;
    }
};

QLabel *caption(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

// "Example (admin@host)" → "Example": the address has a field of its own.
// Sessions sharing a name keep it.
QString sessionName(const QString &label, const QList<QPair<QString, QString>> &all)
{
    const auto name = [](const QString &text) {
        const auto at = text.lastIndexOf(QStringLiteral(" ("));
        return at > 0 ? text.left(at) : text;
    };
    const auto same = std::count_if(all.cbegin(), all.cend(),
                                    [&](const auto &each) { return name(each.second) == name(label); });
    return same > 1 ? label : name(label);
}

// Two captioned fields beside each other: a wide one and a port.
QGridLayout *fieldAndPort(QLabel *label, QWidget *field, QLabel *portLabel, QWidget *port)
{
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(3);
    grid->setColumnStretch(0, 1);
    grid->addWidget(label, 0, 0);
    grid->addWidget(portLabel, 0, 1);
    grid->addWidget(field, 1, 0);
    grid->addWidget(port, 1, 1);
    return grid;
}

}

// ---- The boxes and the lines between them ----

PortField::PortField(const QString &name, QWidget *parent) : QLineEdit(parent)
{
    setAccessibleName(name);
    setValidator(new QIntValidator(0, 65535, this));
    setMaxLength(5);
    connect(this, &QLineEdit::textEdited, this, [this](const QString &text) {
        const int typed = text.toInt();
        if (typed < 1 || typed > 65535 || typed == m_value)
            return;
        m_value = typed;
        emit valueChanged(typed);
    });
    // Left empty: back to the last port.
    connect(this, &QLineEdit::editingFinished, this, [this] {
        if (isEnabled() && text().toInt() != m_value)
            setText(QString::number(m_value));
    });
}

void PortField::setValue(int value)
{
    setEnabled(true);
    m_value = value > 0 ? value : 8080;
    if (text().toInt() != m_value)
        setText(QString::number(m_value));
}

void PortField::setUnused(const QString &instead)
{
    setText(instead);
    setEnabled(false);
}

InfoIcon::InfoIcon(QWidget *parent) : QAbstractButton(parent)
{
    setFocusPolicy(Qt::TabFocus);
    setCursor(Qt::WhatsThisCursor);
    setAccessibleName(QStringLiteral("Information"));
    PlainTexts::allowFormattedTips(this); // setInfo()
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    // For touch screens and the keyboard, where nothing hovers.
    connect(this, &QAbstractButton::clicked, this, [this] {
        PlainTexts::showFormattedTip(mapToGlobal(QPoint(width() / 2, height())), toolTip(), this, 20000);
    });
}

void InfoIcon::setInfo(const QString &html)
{
    // Rich text wraps by itself, at a width that reads well.
    setToolTip(QStringLiteral("<div style='white-space: normal; width: 300px'>%1</div>").arg(html));
    setAccessibleDescription(QTextDocumentFragment::fromHtml(html).toPlainText());
}

QSize InfoIcon::sizeHint() const
{
    const int side = fontMetrics().height() + 2;
    return {side, side};
}

void InfoIcon::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    update();
}

void InfoIcon::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    update();
}

void InfoIcon::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const bool lit = underMouse() || hasFocus();
    const QColor color = palette().color(lit ? QPalette::Highlight : QPalette::PlaceholderText);
    const qreal side = qMin(width(), height()) - 2.5;
    const QRectF circle((width() - side) / 2, (height() - side) / 2, side, side);
    painter.setPen(QPen(color, 1.3));
    painter.setBrush(lit ? QBrush(color) : QBrush(Qt::NoBrush));
    painter.drawEllipse(circle);
    // The letter as shapes: sharp and centred with every font.
    const QColor letter = lit ? palette().color(QPalette::HighlightedText) : color;
    const QPointF centre = circle.center();
    painter.setPen(Qt::NoPen);
    painter.setBrush(letter);
    painter.drawEllipse(centre - QPointF(0, side * 0.23), side * 0.075, side * 0.075);
    painter.drawRoundedRect(QRectF(centre.x() - side * 0.06, centre.y() - side * 0.08, side * 0.12, side * 0.36), 0.6, 0.6);
}

TunnelCard::TunnelCard(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("tunnelCard"));
    setStyleSheet(QStringLiteral("#tunnelCard { border: 1px solid palette(mid); border-radius: 8px; "
                                 "background: palette(base); }"
                                 "#tunnelStatus { border: 0; border-top: 1px solid rgba(128, 128, 128, 90); "
                                 "border-bottom-left-radius: 7px; border-bottom-right-radius: 7px; "
                                 "background: palette(alternate-base); }"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    auto *upper = new QVBoxLayout;
    upper->setContentsMargins(12, 7, 12, 8);
    upper->setSpacing(4);
    auto *header = new QHBoxLayout;
    m_icon = new QLabel(this);
    m_title = new QLabel(this);
    m_info = new InfoIcon(this);
    header->addWidget(m_icon);
    header->addWidget(m_title, 1);
    header->addWidget(m_info);
    upper->addLayout(header);
    m_body = new QVBoxLayout;
    m_body->setSpacing(3);
    upper->addLayout(m_body, 1);
    layout->addLayout(upper, 1);
    m_strip = new QFrame(this);
    m_strip->setObjectName(QStringLiteral("tunnelStatus"));
    auto *lines = new QVBoxLayout(m_strip);
    lines->setContentsMargins(12, 5, 12, 5);
    lines->setSpacing(0);
    m_status = new QLabel(m_strip);
    m_more = new QLabel(m_strip);
    for (auto *line : {m_status, m_more}) {
        line->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        lines->addWidget(line);
    }
    m_more->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(m_strip);
    applyFonts();
}

void TunnelCard::setHead(const QString &icon, const QString &title)
{
    m_icon->setPixmap(themedIcon(icon, QStyle::SP_ComputerIcon).pixmap(18, 18));
    m_title->setText(title);
}

void TunnelCard::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::FontChange || event->type() == QEvent::ApplicationFontChange)
        applyFonts();
    QFrame::changeEvent(event);
}

void TunnelCard::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    showStatus();
}

void TunnelCard::applyFonts()
{
    QFont bold = font();
    bold.setBold(true);
    m_title->setFont(bold);
    for (auto *line : {m_status, m_more})
        line->setFixedHeight(line->fontMetrics().lineSpacing() + 1);
    // Under the text of the status, not under its mark.
    m_more->setIndent(m_status->fontMetrics().horizontalAdvance(levelMark(Level::Ok)));
}

void TunnelCard::setStatus(Level level, const QString &text, const QString &more)
{
    m_level = level;
    m_statusText = text;
    m_moreText = more;
    showStatus();
}

void TunnelCard::showStatus()
{
    const int room = width() - 26;
    const auto show = [room](QLabel *line, const QString &whole, int indent) {
        const QString shown = line->fontMetrics().elidedText(whole, Qt::ElideRight, qMax(0, room - indent));
        line->setText(shown);
        line->setToolTip(shown == whole ? QString() : whole);
    };
    const QString mark = m_level == Level::None ? QStringLiteral("○ ") : levelMark(m_level);
    show(m_status, m_statusText.isEmpty() ? QString() : mark + m_statusText, 0);
    show(m_more, m_moreText, m_more->indent());
    QPalette palette = m_status->palette();
    palette.setColor(QPalette::WindowText, levelColor(this, m_level));
    m_status->setPalette(palette);
}

TunnelEndCard::TunnelEndCard(QWidget *parent) : TunnelCard(parent)
{
    topLabel = caption(QString(), this);
    openTo = new QComboBox(this);
    openTo->setAccessibleName(QStringLiteral("Who may connect"));
    reaches = new QLineEdit(this);
    reaches->setEnabled(false);
    reaches->setAccessibleName(QStringLiteral("Reaches"));
    addressLabel = caption(QString(), this);
    address = new QLineEdit(this);
    port = new PortField(QStringLiteral("Port"), this);
    m_warning = new QLabel(this);
    m_warning->setWordWrap(true);
    m_warning->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    // It uses the room the box has and never asks for more.
    m_warning->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
    body()->addWidget(topLabel);
    body()->addWidget(openTo);
    body()->addWidget(reaches);
    body()->addLayout(fieldAndPort(addressLabel, address, caption(QStringLiteral("Port"), this), port));
    body()->addSpacing(3);
    body()->addWidget(m_warning, 1);
}

void TunnelEndCard::setFields(bool listening, const QString &label, const QString &text, bool editable)
{
    topLabel->setText(listening ? QStringLiteral("Open to") : QStringLiteral("Reaches"));
    openTo->setVisible(listening);
    reaches->setVisible(!listening);
    addressLabel->setText(label);
    if (address->text() != text) // keeps the cursor while typing
        address->setText(text);
    address->setCursorPosition(address->hasFocus() ? address->cursorPosition() : 0);
    address->setEnabled(editable);
}

void TunnelEndCard::showListening(const PortForward &forward, bool onServer)
{
    openTo->clear();
    openTo->addItem(onServer ? QStringLiteral("the server only") : QStringLiteral("this computer only"), false);
    openTo->addItem(onServer ? QStringLiteral("its whole network") : QStringLiteral("all interfaces (LAN)"), true);
    openTo->setCurrentIndex(forward.allowLan ? 1 : 0);
    openTo->setToolTip(onServer ? QStringLiteral("Its whole network needs GatewayPorts on the server.")
                                : QStringLiteral("All interfaces lets other computers on your network use it."));
    setFields(true, QStringLiteral("Address"),
              !forward.allowLan ? QStringLiteral("localhost")
              : onServer        ? QStringLiteral("the server's")
                                : ownAddresses().value(0, QStringLiteral("this computer's")),
              false);
    port->setValue(forward.listenPort);
}

void TunnelEndCard::showTarget(const PortForward &forward)
{
    const bool socket = forward.type == PortForward::Type::Socket;
    reaches->setText(socket ? QStringLiteral("A Unix socket") : QStringLiteral("One host and port"));
    address->setPlaceholderText(socket ? QStringLiteral("/var/run/docker.sock") : QStringLiteral("localhost"));
    address->setAccessibleName(socket ? QStringLiteral("Socket path") : QStringLiteral("Destination host"));
    setFields(false, socket ? QStringLiteral("Path") : QStringLiteral("Host"), forward.targetHost, true);
    if (socket)
        port->setUnused(QStringLiteral("–"));
    else
        port->setValue(forward.targetPort);
}

void TunnelEndCard::showAnything()
{
    reaches->setText(QStringLiteral("Any host and port"));
    setFields(false, QStringLiteral("Host"), QStringLiteral("any"), false);
    port->setUnused(QStringLiteral("any"));
}

void TunnelEndCard::setWarning(const QString &text)
{
    m_warning->setText(text);
    QPalette palette = m_warning->palette();
    palette.setColor(QPalette::WindowText, levelColor(this, Level::Working));
    m_warning->setPalette(palette);
}

TunnelLink::TunnelLink(bool encrypted, QWidget *parent) : QWidget(parent), m_encrypted(encrypted)
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
}

void TunnelLink::setTexts(const QString &above, const QString &below, bool leftward)
{
    m_above = above;
    m_below = below;
    m_leftward = leftward;
    setAccessibleName(QStringLiteral("%1 %2").arg(above, below));
    updateGeometry();
    update();
}

void TunnelLink::setLevel(TunnelCard::Level level)
{
    m_level = level;
    update();
}

QFont TunnelLink::smallFont() const
{
    QFont small = font();
    small.setPointSizeF(small.pointSizeF() * 0.85);
    return small;
}

QSize TunnelLink::minimumSizeHint() const
{
    // The same width for every kind: the boxes must not move.
    const QFontMetrics metrics(smallFont());
    int text = metrics.horizontalAdvance(QStringLiteral("its network"));
    for (const auto &line : {m_above, m_below})
        text = qMax(text, metrics.horizontalAdvance(line));
    return {text + 4, metrics.height() * 3};
}

void TunnelLink::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const int middle = height() / 2;
    const QColor color = levelColor(this, m_level);
    QPen pen(color, 3);
    pen.setCapStyle(Qt::FlatCap);
    // A problem is dotted, plain TCP dashed: told apart without colour.
    if (m_level == TunnelCard::Level::Problem)
        pen.setStyle(Qt::DotLine);
    else if (!m_encrypted)
        pen.setStyle(Qt::DashLine);
    painter.setPen(pen);
    const int start = 3;
    const int end = width() - 3;
    painter.drawLine(m_leftward ? start + 8 : start, middle, m_leftward ? end : end - 8, middle);
    // The arrow points the way connections are opened.
    QPainterPath arrow;
    const int tip = m_leftward ? start : end;
    const int back = m_leftward ? tip + 10 : tip - 10;
    arrow.moveTo(tip, middle);
    arrow.lineTo(back, middle - 5);
    arrow.lineTo(back, middle + 5);
    arrow.closeSubpath();
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawPath(arrow);
    painter.setPen(palette().color(QPalette::PlaceholderText));
    painter.setFont(smallFont());
    painter.drawText(QRect(0, 0, width(), middle - 6), Qt::AlignHCenter | Qt::AlignBottom, m_above);
    painter.drawText(QRect(0, middle + 6, width(), height() - middle - 6), Qt::AlignHCenter | Qt::AlignTop, m_below);
}

// ---- The editor ----

// One grid holds everything, so that every edge is shared: captions, first
// box, line, server box, line, last box.
TunnelEditor::TunnelEditor(TunnelsWindow::SessionChoices sessions, NewEntry::SessionMaker makeSession,
                           TunnelsWindow::ServerDescriber describer, QWidget *parent)
    : QWidget(parent), m_sessions(std::move(sessions)), m_makeSession(std::move(makeSession)),
      m_describer(std::move(describer))
{
    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 5);
    grid->setColumnStretch(3, 6);
    grid->setColumnStretch(5, 5);
    const auto rowCaption = [this, grid](const QString &text, int row) {
        auto *label = caption(text, this);
        label->setContentsMargins(0, 5, 12, 0);
        grid->addWidget(label, row, 0, Qt::AlignLeft | Qt::AlignTop);
    };
    rowCaption(QStringLiteral("Name"), 0);
    rowCaption(QStringLiteral("Kind"), 1);
    rowCaption(QStringLiteral("Route"), 2);
    rowCaption(QStringLiteral("Result"), 3);
    buildTop(grid);

    m_here = new TunnelEndCard(this);
    m_toServer = new TunnelLink(true, this);
    m_serverCard = new TunnelCard(this);
    m_beyond = new TunnelLink(false, this);
    m_there = new TunnelEndCard(this);
    buildServerCard();
    grid->addWidget(m_here, 2, 1);
    grid->addWidget(m_toServer, 2, 2);
    grid->addWidget(m_serverCard, 2, 3);
    grid->addWidget(m_beyond, 2, 4);
    grid->addWidget(m_there, 2, 5);

    auto *result = new QFrame(this);
    result->setObjectName(QStringLiteral("tunnelSummary"));
    result->setStyleSheet(QStringLiteral("#tunnelSummary { border: 1px solid palette(midlight); "
                                         "border-radius: 8px; background: palette(alternate-base); }"));
    auto *resultLayout = new QVBoxLayout(result);
    resultLayout->setContentsMargins(12, 8, 12, 8);
    m_summary = new QLabel(result);
    m_summary->setTextFormat(Qt::RichText); // updateSummary()
    PlainTexts::allowFormattedTips(m_summary);
    m_summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_summary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed); // see updateSummary()
    auto *commandRow = new QHBoxLayout;
    m_command = new QLineEdit(result);
    m_command->setReadOnly(true);
    m_command->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_command->setAccessibleName(QStringLiteral("Equivalent ssh command"));
    auto *copy = new QPushButton(QStringLiteral("Copy"), result);
    copy->setToolTip(QStringLiteral("Copy the ssh command that makes the same tunnel"));
    m_open = new QPushButton(QStringLiteral("Open in Browser"), result);
    auto *checks = new QPushButton(QStringLiteral("Run Checks"), result);
    checks->setObjectName(QStringLiteral("tunnelChecks"));
    checks->setToolTip(QStringLiteral("Is the port here free? Does the server answer? Does it reach "
                                      "the destination?"));
    auto *more = new QPushButton(QStringLiteral("More Options"), result);
    m_moreButton = more;
    // The arrow behind the text, drawn: a font's is too small in some.
    more->setLayoutDirection(Qt::RightToLeft);
    more->setIconSize(QSize(15, 10));
    more->setIcon(downArrow(more->palette().color(QPalette::ButtonText)));
    more->setToolTip(QStringLiteral("Jump hosts, an open tab's connection, waking the server"));
    more->setCheckable(true);
    commandRow->addWidget(m_command, 1);
    for (QWidget *button : std::initializer_list<QWidget *>{copy, m_open, checks, more})
        commandRow->addWidget(button);
    resultLayout->addWidget(m_summary);
    resultLayout->addLayout(commandRow);
    buildMore();
    grid->addWidget(result, 3, 1, 1, 5);
    grid->setRowStretch(4, 1);

    connect(more, &QPushButton::toggled, this, &TunnelEditor::showMore);
    connect(checks, &QPushButton::clicked, this, [this] { emit checksRequested(m_forward); });
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(m_command->text()); });
    connect(m_open, &QPushButton::clicked, this,
            [this] { QDesktopServices::openUrl(QUrl(m_open->property("url").toString())); });
    connectFields();
    evenHeights();
}

// Name and its two choices, the forwards, and the kind of the one shown.
void TunnelEditor::buildTop(QGridLayout *grid)
{
    auto *left = new QVBoxLayout;
    left->setSpacing(4);
    m_name = new QLineEdit(this);
    m_name->setPlaceholderText(QStringLiteral("Name, e.g. Grafana at work"));
    m_name->setAccessibleName(QStringLiteral("Tunnel name"));
    m_autoStart = new QCheckBox(QStringLiteral("Start with OpsRemote"), this);
    m_reconnect = new QCheckBox(QStringLiteral("Reconnect if it drops"), this);
    left->addWidget(m_name);
    left->addWidget(m_autoStart);
    left->addWidget(m_reconnect);
    left->addStretch();
    grid->addLayout(left, 0, 1);

    auto *title = caption(QStringLiteral("Forwards"), this);
    title->setContentsMargins(0, 5, 4, 0);
    grid->addWidget(title, 0, 2, Qt::AlignRight | Qt::AlignTop);
    // One box: the list, and + and − in a strip at its right.
    m_forwardBox = new QFrame(this);
    m_forwardBox->setObjectName(QStringLiteral("forwardBox"));
    m_forwardBox->setStyleSheet(QStringLiteral(
        "#forwardBox { border: 1px solid palette(mid); border-radius: 6px; background: palette(base); }"
        "#forwardButtons { border: 0; border-left: 1px solid rgba(128, 128, 128, 90); border-top-right-radius: 5px; "
        "border-bottom-right-radius: 5px; background: palette(alternate-base); }"
        "#forwardButtons QToolButton { border: 0; background: transparent; font-size: 17px; }"
        "#forwardButtons QToolButton:hover:enabled { background: palette(midlight); }"
        "#forwardButtons QToolButton:disabled { color: rgba(128, 128, 128, 150); }"
        "#forwardButtons #addForward { border-bottom: 1px solid rgba(128, 128, 128, 90); }"));
    auto *box = new QHBoxLayout(m_forwardBox);
    box->setContentsMargins(1, 1, 1, 1);
    box->setSpacing(0);
    m_forwardList = new QListWidget(m_forwardBox);
    m_forwardList->setFrameShape(QFrame::NoFrame);
    m_forwardList->setAccessibleName(QStringLiteral("Forwards"));
    m_forwardList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_forwardList->setTextElideMode(Qt::ElideMiddle);
    m_forwardList->setContextMenuPolicy(Qt::ActionsContextMenu);
    // As tall as what is beside it, never more.
    m_forwardList->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    m_forwardList->setMinimumHeight(0);
    auto *strip = new QFrame(m_forwardBox);
    strip->setObjectName(QStringLiteral("forwardButtons"));
    auto *buttons = new QVBoxLayout(strip);
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(0);
    m_addForward = new QToolButton(strip);
    m_addForward->setObjectName(QStringLiteral("addForward"));
    m_addForward->setText(QStringLiteral("+"));
    m_addForward->setAccessibleName(QStringLiteral("Add forward"));
    m_addForward->setToolTip(QStringLiteral("Another forward over the same SSH connection"));
    m_removeForward = new QToolButton(strip);
    m_removeForward->setText(QStringLiteral("−"));
    m_removeForward->setAccessibleName(QStringLiteral("Remove forward"));
    m_removeForward->setToolTip(QStringLiteral("Remove the selected forward (Delete)"));
    for (auto *button : {m_addForward, m_removeForward}) {
        button->setFixedWidth(34);
        button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Ignored);
        buttons->addWidget(button, 1);
    }
    box->addWidget(m_forwardList, 1);
    box->addWidget(strip);
    auto *removeAction = new QAction(QStringLiteral("Remove"), m_forwardList);
    removeAction->setShortcut(QKeySequence::Delete);
    removeAction->setShortcutContext(Qt::WidgetShortcut);
    m_forwardList->addAction(removeAction);
    connect(removeAction, &QAction::triggered, this, [this] { removeForward(m_forward); });
    // Down to the lower edge of Kind.
    grid->addWidget(m_forwardBox, 0, 3, 2, 3);

    m_kind = new QComboBox(this);
    m_kind->setAccessibleName(QStringLiteral("Kind"));
    for (const auto &[type, what] : kinds()) {
        m_kind->addItem(PortForward::typeName(type), int(type));
        m_kind->setItemData(m_kind->count() - 1, what, Qt::UserRole + 1);
        m_kind->setItemData(m_kind->count() - 1, what, Qt::AccessibleDescriptionRole);
    }
    auto *delegate = new KindDelegate(m_kind);
    m_kind->setItemDelegate(delegate);
    m_kind->setMaxVisibleItems(int(kinds().size()));
    fitKinds();
    connect(m_kind, &QComboBox::activated, this,
            [this](int index) { kindChosen(PortForward::Type(m_kind->itemData(index).toInt())); });
    m_kindInfo = new InfoIcon(this);
    grid->addWidget(m_kind, 1, 1);
    grid->addWidget(m_kindInfo, 1, 2, Qt::AlignLeft | Qt::AlignVCenter);
}

// The open list is as wide as its explanations, wider than the box.
void TunnelEditor::fitKinds()
{
    QStyleOptionViewItem option;
    option.initFrom(m_kind->view());
    option.font = m_kind->view()->font();
    option.fontMetrics = QFontMetrics(option.font);
    int widest = 0;
    for (int row = 0; row < m_kind->count(); ++row)
        widest = qMax(widest, m_kind->itemDelegate()->sizeHint(option, m_kind->model()->index(row, 0)).width());
    m_kind->view()->setMinimumWidth(widest + 8);
}

// Another kind: ports that are still the usual ones of the old kind become
// the usual ones of the new; a port of the user's own stays.
void TunnelEditor::kindChosen(PortForward::Type type)
{
    if (m_tunnel.forwards.isEmpty() || forward().type == type)
        return;
    const PortForward before = defaultForward(forward().type);
    const PortForward usual = defaultForward(type);
    auto &now = forward();
    now.type = type;
    if (now.listenPort == before.listenPort)
        now.listenPort = usual.listenPort;
    if (now.hasTarget()) {
        const bool path = now.targetHost.startsWith(QLatin1Char('/'));
        const bool socket = type == PortForward::Type::Socket;
        if (now.targetHost.isEmpty() || path != socket)
            now.targetHost = usual.targetHost;
        if (!socket && (now.targetPort == 0 || now.targetPort == before.targetPort))
            now.targetPort = usual.targetPort;
    }
    changed(true);
}

void TunnelEditor::buildServerCard()
{
    m_serverCard->setHead(QStringLiteral("network-server"), QStringLiteral("SSH server"));
    auto *body = m_serverCard->body();
    body->addWidget(caption(QStringLiteral("Server"), m_serverCard));
    m_serverRow = new QVBoxLayout; // the list goes in with showServers()
    body->addLayout(m_serverRow);
    m_address = new QLineEdit(m_serverCard);
    m_address->setPlaceholderText(QStringLiteral("user@host"));
    m_address->setAccessibleName(QStringLiteral("User and address"));
    m_sshPort = new PortField(QStringLiteral("SSH port"), m_serverCard);
    body->addLayout(fieldAndPort(caption(QStringLiteral("User and address"), m_serverCard), m_address,
                                 caption(QStringLiteral("SSH port"), m_serverCard), m_sshPort));
    body->addWidget(caption(QStringLiteral("Log-on"), m_serverCard));
    // In the order of SavedTunnel::LogOn, as the fields below it.
    m_logOn = new QComboBox(m_serverCard);
    m_logOn->setAccessibleName(QStringLiteral("Log-on"));
    m_logOn->addItems({QStringLiteral("Automatic"), QStringLiteral("SSH key"), QStringLiteral("Password")});
    body->addWidget(m_logOn);
    m_logOnFields = new QStackedWidget(m_serverCard);
    m_logOnFields->addWidget(new QWidget(m_logOnFields)); // Automatic needs nothing
    auto *keyPage = new QWidget(m_logOnFields);
    auto *keyRow = new QHBoxLayout(keyPage);
    keyRow->setContentsMargins(0, 2, 0, 0);
    m_key = new QLineEdit(keyPage);
    m_key->setPlaceholderText(QStringLiteral("private key file"));
    m_key->setAccessibleName(QStringLiteral("Private key file"));
    m_browse = new QPushButton(QStringLiteral("Browse…"), keyPage);
    keyRow->addWidget(m_key, 1);
    keyRow->addWidget(m_browse);
    m_logOnFields->addWidget(keyPage);
    auto *passwordPage = new QWidget(m_logOnFields);
    auto *passwordRow = new QHBoxLayout(passwordPage);
    passwordRow->setContentsMargins(0, 2, 0, 0);
    m_password = new QLineEdit(passwordPage);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setAccessibleName(QStringLiteral("Password"));
    m_forget = m_password->addAction(themedIcon(QStringLiteral("edit-clear"), QStyle::SP_LineEditClearButton),
                                     QLineEdit::TrailingPosition);
    m_forget->setToolTip(QStringLiteral("Forget the password"));
    passwordRow->addWidget(m_password);
    m_logOnFields->addWidget(passwordPage);
    body->addWidget(m_logOnFields);
    body->addStretch();
    setPasswordState(PasswordState::None);
}

// More Options, a panel over the window: inside the window it would need
// height that a small screen does not have.
void TunnelEditor::buildMore()
{
    m_more = new QFrame(this);
    m_more->setObjectName(QStringLiteral("tunnelMore"));
    m_more->setStyleSheet(QStringLiteral("#tunnelMore { border: 1px solid palette(mid); border-radius: 8px; "
                                         "background: palette(base); }"));
    auto *shadow = new QGraphicsDropShadowEffect(m_more);
    shadow->setBlurRadius(18);
    shadow->setOffset(0, 3);
    shadow->setColor(QColor(0, 0, 0, 90));
    m_more->setGraphicsEffect(shadow);
    auto *form = new QGridLayout(m_more);
    form->setContentsMargins(14, 12, 14, 12);
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(8);
    form->setColumnStretch(1, 1);
    const auto row = [this, form](const QString &name, QWidget *field, bool wide = false) {
        const int at = form->rowCount();
        form->addWidget(new QLabel(name, m_more), at, 0);
        if (wide)
            form->addWidget(field, at, 1);
        else
            form->addWidget(field, at, 1, Qt::AlignLeft);
    };
    m_jumps = new QLineEdit(m_more);
    m_jumps->setPlaceholderText(QStringLiteral("none; or user@host[:port], nearest first, with commas between"));
    m_jumps->setAccessibleName(QStringLiteral("Jump hosts"));
    m_wakeMac = new QLineEdit(m_more);
    m_wakeMac->setPlaceholderText(QStringLiteral("none"));
    m_wakeMac->setToolTip(QStringLiteral("Wake the server with Wake-on-LAN before connecting "
                                         "(its MAC address, aa:bb:cc:dd:ee:ff)."));
    m_wakeMac->setFixedWidth(180);
    m_wait = new QSpinBox(m_more);
    m_wait->setRange(0, 600);
    m_wait->setSuffix(QStringLiteral(" s"));
    m_wait->setSpecialValueText(QStringLiteral("do not wait"));
    m_wait->setToolTip(QStringLiteral("Before connecting, wait until the server answers on its SSH "
                                      "port, up to this long."));
    m_wait->setFixedWidth(180);
    m_reuseTab = new QCheckBox(QStringLiteral("Use its connection (saved sessions only)"), m_more);
    m_reuseTab->setToolTip(QStringLiteral("When a tab of the chosen SSH session is open, the tunnel rides "
                                          "on its connection: no second log-on. It ends with the tab."));
    auto *scan = new QPushButton(QStringLiteral("Scan Its Ports…"), m_more);
    row(QStringLiteral("Jump hosts"), m_jumps, true);
    row(QStringLiteral("Wake-on-LAN MAC"), m_wakeMac);
    row(QStringLiteral("Wait for the server"), m_wait);
    row(QStringLiteral("Open tab"), m_reuseTab);
    row(QStringLiteral("Server"), scan);
    m_more->hide();
    connect(scan, &QPushButton::clicked, this, [this] {
        const auto info = m_describer(m_tunnel.server, m_tunnel.via);
        m_moreButton->setChecked(false);
        if (info.valid)
            emit scanRequested(info.host);
    });
}

void TunnelEditor::showMore(bool on)
{
    if (!on) {
        qApp->removeEventFilter(this);
        m_more->hide();
        return;
    }
    // Over the whole window, its lower right corner at the button.
    m_more->setParent(window());
    const QSize size = m_more->sizeHint().expandedTo(QSize(570, 0)).boundedTo(window()->size() - QSize(8, 8));
    m_more->resize(size);
    const QPoint corner = m_moreButton->mapTo(window(), QPoint(m_moreButton->width(), -5));
    m_more->move(qMax(4, corner.x() - size.width()), qMax(4, corner.y() - size.height()));
    m_more->show();
    m_more->raise();
    if (m_jumps->isEnabled())
        m_jumps->setFocus();
    qApp->installEventFilter(this);
}

bool TunnelEditor::eventFilter(QObject *watched, QEvent *event)
{
    if (m_more->isVisible()) {
        if (event->type() == QEvent::MouseButtonPress) {
            const auto *pressed = qobject_cast<QWidget *>(watched);
            if (pressed && pressed != m_more && !m_more->isAncestorOf(pressed) && pressed != m_moreButton)
                m_moreButton->setChecked(false);
        } else if (event->type() == QEvent::KeyPress
                   && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            m_moreButton->setChecked(false);
            m_moreButton->setFocus();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void TunnelEditor::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    m_moreButton->setChecked(false);
}

int TunnelEditor::lastBoxLeft(const QWidget *in) const
{
    return m_there->mapTo(in, QPoint(0, 0)).x();
}

void TunnelEditor::editName()
{
    m_name->setFocus();
    m_name->selectAll();
}

void TunnelEditor::connectFields()
{
    connect(m_name, &QLineEdit::textEdited, this, [this](const QString &text) {
        m_tunnel.name = text.trimmed();
        changed(false, false);
    });
    const auto option = [this](QCheckBox *box, bool SavedTunnel::*value) {
        connect(box, &QCheckBox::toggled, this, [this, value](bool on) {
            if (m_updating)
                return;
            m_tunnel.*value = on;
            changed(false, false);
        });
    };
    option(m_autoStart, &SavedTunnel::autoStart);
    option(m_reconnect, &SavedTunnel::reconnect);
    option(m_reuseTab, &SavedTunnel::reuseTab);
    connect(m_wakeMac, &QLineEdit::textEdited, this, [this](const QString &text) {
        m_tunnel.wake.mac = text.trimmed();
        changed(false, false);
    });
    connect(m_wait, &QSpinBox::valueChanged, this, [this](int value) {
        if (m_updating)
            return;
        m_tunnel.waitSeconds = value;
        changed(false, false);
    });
    connect(m_forwardList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (m_updating || row < 0 || row == m_forward)
            return;
        m_forward = row;
        // These were about the other forward; the server is the same.
        m_checks[Here] = {};
        m_checks[Target] = {};
        rebuild();
    });
    connect(m_addForward, &QToolButton::clicked, this, &TunnelEditor::addForward);
    connect(m_removeForward, &QToolButton::clicked, this, [this] { removeForward(m_forward); });

    // Either end listens or is reached, by the kind (showRoute()).
    for (auto *card : {m_here, m_there}) {
        connect(card->openTo, &QComboBox::activated, this, [this, card] {
            forward().allowLan = card->openTo->currentData().toBool();
            changed(true);
        });
        connect(card->address, &QLineEdit::textEdited, this, [this](const QString &text) {
            forward().targetHost = text.trimmed();
            changed(false);
        });
        connect(card->port, &PortField::valueChanged, this, [this, card](int value) {
            if (m_updating)
                return;
            const bool listens = (card == m_there) == forward().listensOnServer();
            (listens ? forward().listenPort : forward().targetPort) = quint16(value);
            changed(false);
        });
    }

    connect(m_address, &QLineEdit::textEdited, this, &TunnelEditor::addressEdited);
    connect(m_sshPort, &PortField::valueChanged, this, [this] {
        if (!m_updating)
            addressEdited();
    });
    connect(m_logOn, &QComboBox::activated, this, [this](int index) {
        m_tunnel.logOn = SavedTunnel::LogOn(index);
        changed(true);
    });
    connect(m_key, &QLineEdit::textEdited, this, [this](const QString &text) {
        m_tunnel.identityFile = text.trimmed();
        changed(false);
    });
    connect(m_browse, &QPushButton::clicked, this, [this] {
        const QString start = m_tunnel.identityFile.isEmpty() ? QDir::home().filePath(QStringLiteral(".ssh"))
                                                              : m_tunnel.identityFile;
        const QString file = FileDialogs::openFileName(this, QStringLiteral("Private Key"), start);
        if (file.isEmpty())
            return;
        m_tunnel.identityFile = QDir::toNativeSeparators(file);
        changed(true);
    });
    connect(m_password, &QLineEdit::textEdited, this, &TunnelEditor::passwordTyped);
    connect(m_forget, &QAction::triggered, this, &TunnelEditor::forgetPasswordRequested);
    connect(m_jumps, &QLineEdit::textEdited, this, [this](const QString &text) {
        m_tunnel.via.clear();
        for (const auto &hop : text.split(QLatin1Char(','), Qt::SkipEmptyParts))
            if (!hop.trimmed().isEmpty())
                m_tunnel.via << hop.trimmed();
        changed(false);
    });
}

// Every style gives drop-downs, fields and buttons its own heights: one
// height for all keeps the rows of the three boxes level.
void TunnelEditor::evenHeights()
{
    QList<QWidget *> fields{m_name, m_kind, m_command, m_jumps, m_wakeMac, m_wait, m_address, m_sshPort, m_logOn, m_key, m_browse, m_password};
    if (m_server)
        fields << m_server;
    for (auto *card : {m_here, m_there})
        fields << card->openTo << card->reaches << card->address << card->port;
    int height = 0;
    for (auto *field : std::as_const(fields))
        height = qMax(height, field->sizeHint().height());
    for (auto *field : std::as_const(fields))
        field->setFixedHeight(height);
    // Room for five digits, whatever is shown.
    const int port = fontMetrics().horizontalAdvance(QStringLiteral("65535")) + 28;
    for (auto *box : {m_here->port, m_there->port})
        box->setFixedWidth(port);
    m_sshPort->setFixedWidth(qMax(port, fontMetrics().horizontalAdvance(QStringLiteral("SSH port")) + 8));
}

void TunnelEditor::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if ((event->type() == QEvent::StyleChange || event->type() == QEvent::FontChange) && m_command) {
        evenHeights();
        fitKinds();
        if (!m_tunnel.forwards.isEmpty())
            rebuild();
    }
    if (event->type() == QEvent::PaletteChange && m_moreButton)
        m_moreButton->setIcon(downArrow(palette().color(QPalette::ButtonText)));
}

void TunnelEditor::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (!m_tunnel.forwards.isEmpty())
        updateTexts();
}

bool TunnelEditor::ownServer() const
{
    return !m_tunnel.server.startsWith(JumpHost::SessionPrefix);
}

void TunnelEditor::addForward()
{
    PortForward next;
    next.type = PortForward::Type::Local;
    next.listenPort = 8080;
    for (const auto &existing : std::as_const(m_tunnel.forwards))
        next.listenPort = qMax<quint16>(next.listenPort, quint16(qMin(65535, existing.listenPort + 1)));
    next.targetHost = QStringLiteral("localhost");
    next.targetPort = 80;
    m_tunnel.forwards.append(next);
    m_forward = int(m_tunnel.forwards.size()) - 1;
    changed(true);
}

void TunnelEditor::removeForward(int index)
{
    // A tunnel keeps at least one forward.
    if (m_tunnel.forwards.size() <= 1 || index < 0 || index >= m_tunnel.forwards.size())
        return;
    m_tunnel.forwards.removeAt(index);
    m_forward = qMin(m_forward, int(m_tunnel.forwards.size()) - 1);
    changed(true);
}

void TunnelEditor::serverChosen(int index)
{
    if (NewEntry::isNew(m_server, index))
        return;
    const QString value = m_server->itemData(index).toString();
    if (value.isEmpty() == ownServer() && (value.isEmpty() || value == m_tunnel.server))
        return;
    if (ownServer())
        m_ownAddress = m_tunnel.server;
    m_tunnel.server = value.isEmpty() ? m_ownAddress : value;
    if (!value.isEmpty())
        m_tunnel.via.clear(); // a session has its own
    changed(true);
}

// The address and the port are kept as one "user@host:port". One pasted with
// its port fills both fields.
void TunnelEditor::addressEdited()
{
    const QString text = m_address->text().trimmed();
    QString user, host;
    quint16 port = 0;
    const bool readable = JumpHost::parseAddress(text, &user, &host, &port);
    const int before = QString(m_address->property("before").toString()).size();
    if (readable && port > 0 && text.size() > before + 1) {
        const QSignalBlocker blocker(m_sshPort);
        m_sshPort->setValue(port);
        m_address->setText(text.left(text.lastIndexOf(QLatin1Char(':'))));
        port = 0;
    }
    m_address->setProperty("before", m_address->text());
    const QString address = m_address->text().trimmed();
    const bool bareIpv6 = address.count(QLatin1Char(':')) > 1 && !address.contains(QLatin1Char(']'));
    if (address.isEmpty() || port > 0 || m_sshPort->value() == 22)
        m_tunnel.server = address;
    else if (bareIpv6)
        m_tunnel.server = QStringLiteral("%1[%2]:%3")
                              .arg(address.left(address.lastIndexOf(QLatin1Char('@')) + 1),
                                   address.mid(address.lastIndexOf(QLatin1Char('@')) + 1))
                              .arg(m_sshPort->value());
    else
        m_tunnel.server = QStringLiteral("%1:%2").arg(address).arg(m_sshPort->value());
    m_ownAddress = m_tunnel.server;
    changed(false);
}

void TunnelEditor::setTunnel(const SavedTunnel &tunnel)
{
    const bool same = tunnel.id == m_tunnel.id;
    m_tunnel = tunnel;
    if (m_tunnel.forwards.isEmpty())
        m_tunnel.forwards.append(PortForward());
    if (!same) {
        m_forward = 0;
        m_ownAddress = ownServer() ? m_tunnel.server : QString();
        m_password->clear();
        for (auto &check : m_checks)
            check = {};
        emit restartNeeded(false);
    }
    m_forward = qBound(0, m_forward, int(m_tunnel.forwards.size()) - 1);
    rebuild();
}

void TunnelEditor::changed(bool structure, bool stale)
{
    if (m_updating)
        return;
    if (stale)
        for (auto &check : m_checks)
            check = {};
    if (m_runner && m_runner->state() != TunnelRunner::State::Stopped
        && m_runner->state() != TunnelRunner::State::Failed)
        emit restartNeeded(true);
    emit edited(m_tunnel);
    if (structure) {
        rebuild();
    } else {
        updateTexts();
        setRunner(m_runner);
    }
}

void TunnelEditor::rebuild()
{
    m_updating = true;
    if (m_name->text().trimmed() != m_tunnel.name)
        m_name->setText(m_tunnel.name);
    m_autoStart->setChecked(m_tunnel.autoStart);
    m_reconnect->setChecked(m_tunnel.reconnect);
    m_wakeMac->setText(m_tunnel.wake.mac);
    m_wait->setValue(m_tunnel.waitSeconds);
    // Rows are updated in place: this may run while the list is still
    // handling a click on one of them.
    while (m_forwardList->count() > m_tunnel.forwards.size())
        delete m_forwardList->takeItem(m_forwardList->count() - 1);
    while (m_forwardList->count() < m_tunnel.forwards.size())
        m_forwardList->addItem(QString());
    for (int i = 0; i < m_tunnel.forwards.size(); ++i) {
        auto *item = m_forwardList->item(i);
        item->setText(forwardLabel(m_tunnel.forwards[i]));
    }
    m_forwardList->setCurrentRow(m_forward);
    m_removeForward->setEnabled(m_tunnel.forwards.size() > 1);
    m_kind->setCurrentIndex(m_kind->findData(int(forward().type)));
    showServers();
    showServer();
    showRoute();
    m_updating = false;
    updateTexts();
    setRunner(m_runner);
}

// The list of servers, made anew only when the saved sessions changed (this
// may run inside one of its own signals).
void TunnelEditor::showServers()
{
    const auto sessions = m_sessions();
    if (!m_server || sessions != m_listed) {
        if (m_server) {
            m_serverRow->removeWidget(m_server);
            m_server->hide();
            m_server->setAccessibleName(QString());
            m_server->deleteLater();
        }
        m_listed = sessions;
        m_server = new ElidedComboBox(m_serverCard);
        m_server->setAccessibleName(QStringLiteral("SSH server"));
        m_server->setMinimumWidth(fontMetrics().averageCharWidth() * 20); // it shortens its text
        m_server->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_server->addItem(QStringLiteral("Another server"), QString());
        for (const auto &[id, label] : sessions)
            m_server->addItem(sessionName(label, sessions), JumpHost::SessionPrefix + id);
        if (m_makeSession)
            NewEntry::add(
                m_server, m_makeSession, m_sessions, [this](const QString &label) { return sessionName(label, m_sessions()); },
                [](const QString &id) { return QVariant(JumpHost::SessionPrefix + id); });
        m_serverRow->addWidget(m_server);
        connect(m_server, &QComboBox::activated, this, &TunnelEditor::serverChosen);
        evenHeights();
    }
    const int known = ownServer() ? 0 : m_server->findData(m_tunnel.server);
    m_server->setCurrentIndex(known);
    // A session deleted meanwhile: nothing chosen, and said so.
    m_server->setPlaceholderText(QStringLiteral("(deleted session)"));
}

// The server's fields: the tunnel's own, or the session's, greyed.
void TunnelEditor::showServer()
{
    const bool own = ownServer();
    const TunnelServerInfo info = m_describer(m_tunnel.server, m_tunnel.via);
    QString user, host;
    quint16 port = 0;
    QString address = m_tunnel.server;
    if (!own) {
        address = !info.valid ? QString()
                  : info.user.isEmpty() ? info.host
                                        : QStringLiteral("%1@%2").arg(info.user, info.host);
        port = info.port;
    } else if (JumpHost::parseAddress(address, &user, &host, &port) && port > 0) {
        address = (user.isEmpty() ? QString() : user + QLatin1Char('@')) + host;
    }
    if (m_address->text().trimmed() != address)
        m_address->setText(address);
    if (!m_address->hasFocus())
        m_address->setCursorPosition(0);
    m_address->setProperty("before", address);
    m_sshPort->setValue(port > 0 ? port : 22);
    const auto logOn = own ? m_tunnel.logOn
                       : info.identityFile.isEmpty() ? SavedTunnel::LogOn::Automatic
                                                     : SavedTunnel::LogOn::Key;
    m_logOn->setCurrentIndex(int(logOn));
    m_logOnFields->setCurrentIndex(int(logOn));
    const QString key = own ? m_tunnel.identityFile : info.identityFile;
    if (m_key->text().trimmed() != key)
        m_key->setText(key);
    for (QWidget *field : std::initializer_list<QWidget *>{m_address, m_sshPort, m_logOn, m_key, m_browse, m_password})
        field->setEnabled(own);
    const QString jumps = (own ? m_tunnel.via : info.jumps).join(QStringLiteral(", "));
    if (!m_jumps->hasFocus())
        m_jumps->setText(jumps);
    m_jumps->setEnabled(own);
    m_jumps->setToolTip(own ? QStringLiteral("SSH servers to pass through first") : QStringLiteral("The session's own"));
    m_reuseTab->setEnabled(!own);
    m_reuseTab->setChecked(!own && m_tunnel.reuseTab);
}

void TunnelEditor::setPasswordState(PasswordState state)
{
    m_password->setPlaceholderText(state == PasswordState::Saved  ? QStringLiteral("Saved")
                                   : state == PasswordState::Kept ? QStringLiteral("Kept until OpsRemote closes")
                                                                  : QStringLiteral("Asked at the first start"));
    m_forget->setVisible(state != PasswordState::None);
    if (state == PasswordState::Saved && !m_password->hasFocus())
        m_password->clear();
}

// The two outer boxes and the lines, by the kind of the forward shown.
void TunnelEditor::showRoute()
{
    const auto &shown = forward();
    const bool here = listensHere(shown.type);
    TunnelEndCard *listening = here ? m_here : m_there;
    TunnelEndCard *reached = here ? m_there : m_here;
    listening->showListening(shown, !here);
    if (shown.hasTarget())
        reached->showTarget(shown);
    else
        reached->showAnything();
    switch (shown.type) {
    case PortForward::Type::Local:
        m_there->setHead(QStringLiteral("network-server"), QStringLiteral("Destination"));
        break;
    case PortForward::Type::Socket:
        m_there->setHead(QStringLiteral("network-server"), QStringLiteral("Socket on the server"));
        break;
    case PortForward::Type::Dynamic:
    case PortForward::Type::HttpProxy:
        m_there->setHead(QStringLiteral("network-workgroup"), QStringLiteral("The server's networks"));
        break;
    case PortForward::Type::Remote:
        m_here->setHead(QStringLiteral("computer"), QStringLiteral("Service here"));
        break;
    case PortForward::Type::ReverseDynamic:
        m_here->setHead(QStringLiteral("network-workgroup"), QStringLiteral("This computer's networks"));
        break;
    }
    m_there->setWarning(QString());
    m_here->setWarning(shown.type == PortForward::Type::ReverseDynamic
                           ? QStringLiteral("Needs OpenSSH 7.6 or later on the server")
                           : QString());
    if (here) {
        m_here->setHead(QStringLiteral("computer"), QStringLiteral("This computer"));
        m_beyond->setTexts(shown.type == PortForward::Type::Socket ? QStringLiteral("Unix")
                           : shown.hasTarget()                     ? QStringLiteral("plain TCP")
                                                                   : QStringLiteral("any"),
                           shown.type == PortForward::Type::Socket ? QStringLiteral("socket")
                           : shown.hasTarget()                     ? QStringLiteral("its network")
                                                                   : QStringLiteral("address"),
                           false);
    } else {
        m_there->setHead(QStringLiteral("system-users"), QStringLiteral("Programs on the server"));
        m_beyond->setTexts(QStringLiteral("programs"), QStringLiteral("there"), true);
    }
}

void TunnelEditor::updateTexts()
{
    if (m_tunnel.forwards.isEmpty())
        return;
    const auto &shown = forward();
    if (auto *item = m_forwardList->item(m_forward)) {
        item->setText(forwardLabel(shown));
    }
    const TunnelServerInfo server = m_describer(m_tunnel.server, m_tunnel.via);
    const auto hops = server.jumps.size();
    m_toServer->setTexts(hops ? QStringLiteral("SSH, over") : QStringLiteral("SSH,"),
                         !hops       ? QStringLiteral("encrypted")
                         : hops == 1 ? QStringLiteral("1 jump")
                                     : QStringLiteral("%1 jumps").arg(hops),
                         !listensHere(shown.type));
    m_toServer->setToolTip(server.jumps.join(QStringLiteral(" → ")));
    showInfo();
    updateSummary(server);
    m_command->setText(tunnelCommand(m_tunnel, server));
    m_command->setCursorPosition(0);
    // Open: a web page through a local forward.
    const bool secure = shown.targetPort == 443 || shown.targetPort == 8443;
    const QString url = QStringLiteral("%1://localhost:%2").arg(secure ? QStringLiteral("https") : QStringLiteral("http"))
                            .arg(shown.listenPort);
    m_open->setVisible(shown.type == PortForward::Type::Local);
    m_open->setToolTip(QStringLiteral("Open %1 (while the tunnel runs)").arg(url));
    m_open->setProperty("url", url);
    showWholeOnHover();
}

// The texts behind the info icons, for what is chosen now.
void TunnelEditor::showInfo()
{
    const auto &shown = forward();
    const auto about = [](const QString &title, const QString &text) {
        return QStringLiteral("<b>%1</b><br>%2").arg(title.toHtmlEscaped(), text);
    };
    for (const auto &[type, what] : kinds())
        if (type == shown.type)
            m_kindInfo->setInfo(about(PortForward::typeName(type),
                                      what.toHtmlEscaped() + QStringLiteral(".<br><br>The kind of the selected forward; one "
                                                                            "tunnel can have forwards of different kinds.")));
    // Where programs connect.
    QString listening;
    switch (shown.type) {
    case PortForward::Type::Dynamic:
        listening = QStringLiteral("Your programs use this address as their SOCKS proxy.");
        break;
    case PortForward::Type::HttpProxy:
        listening = QStringLiteral("Your programs use this address as their HTTP proxy, also for HTTPS.");
        break;
    case PortForward::Type::Remote:
        listening = QStringLiteral("Programs on the server connect here.");
        break;
    case PortForward::Type::ReverseDynamic:
        listening = QStringLiteral("Programs on the server use this address as their SOCKS proxy.");
        break;
    default:
        listening = QStringLiteral("Your programs connect here.");
    }
    if (shown.listensOnServer()) {
        listening += shown.allowLan
            ? QStringLiteral("<br><br>Open to the server's whole network: the server must allow it (GatewayPorts).")
            : QStringLiteral("<br><br>Only programs on the server itself reach it.");
    } else if (shown.allowLan) {
        QStringList all;
        for (const auto &address : ownAddresses())
            all << QStringLiteral("%1:%2").arg(address).arg(shown.listenPort);
        listening += QStringLiteral("<br><br>Other computers on your network use: %1").arg(all.join(QStringLiteral(", ")));
    } else {
        listening += QStringLiteral("<br><br>Only programs on this computer reach it.");
    }
    QString reached;
    switch (shown.type) {
    case PortForward::Type::Local:
        reached = QStringLiteral("The host as the server sees it: <b>localhost</b> is the server itself.");
        break;
    case PortForward::Type::Socket:
        reached = QStringLiteral("A file on the server that programs connect to, such as Docker's.");
        break;
    case PortForward::Type::Remote:
        reached = QStringLiteral("Connections are handed to this service, as this computer sees it.");
        break;
    case PortForward::Type::ReverseDynamic:
        reached = QStringLiteral("Whatever address the programs ask for, as this computer sees it.");
        break;
    default:
        reached = QStringLiteral("Whatever address the programs ask for, as the server sees it.");
    }
    const bool here = listensHere(shown.type);
    (here ? m_here : m_there)
        ->setInfo(about(here ? QStringLiteral("This computer") : QStringLiteral("Programs on the server"), listening));
    (here ? m_there : m_here)->setInfo(about(QStringLiteral("What it reaches"), reached));

    QString server = ownServer()
        ? QStringLiteral("The server the tunnel goes through: another server, or one of your saved sessions.")
        : QStringLiteral("A saved session: its address, jump hosts and log-on are used, and changed there.");
    if (ownServer()) {
        server += QStringLiteral("<br><br>");
        switch (m_tunnel.logOn) {
        case SavedTunnel::LogOn::Automatic:
            server += QStringLiteral("<b>Automatic:</b> your usual SSH keys, then asks for the password.");
            break;
        case SavedTunnel::LogOn::Key:
            server += QStringLiteral("<b>SSH key:</b> this private key first. Its passphrase, if it has one, is asked "
                                     "at the first start and can then be saved.");
            break;
        case SavedTunnel::LogOn::Password:
            server += QStringLiteral("<b>Password:</b> only a password, no keys. Left empty, it is asked at the first "
                                     "start. Once it worked, it can be saved.");
            break;
        }
    }
    m_serverCard->setInfo(about(QStringLiteral("SSH server"), server));
}

// What the forward does, in one line. A long one first leaves out the jump
// hosts, then shortens the names; whole on hover.
void TunnelEditor::updateSummary(const TunnelServerInfo &server)
{
    const auto &shown = forward();
    const auto sentence = [&](bool withHops, int longest) {
        const auto name = [longest](const QString &text) {
            const QString shortened = text.size() <= longest
                ? text
                : text.left(longest / 2) + QStringLiteral("…") + text.right(longest - longest / 2 - 1);
            return QStringLiteral("<b>%1</b>").arg(shortened.toHtmlEscaped());
        };
        const QString there = server.valid ? name(server.host) : QStringLiteral("the SSH server");
        QString through;
        if (withHops && !server.jumps.isEmpty()) {
            QStringList names;
            for (const auto &hop : server.jumps)
                names << hop.section(QLatin1Char('@'), -1).section(QLatin1Char(':'), 0, 0).toHtmlEscaped();
            through = QStringLiteral(", through %1").arg(names.join(QStringLiteral(" and ")));
        }
        const QString port = QString::number(shown.listenPort);
        const QString opened = name((shown.listensOnServer()
                                         ? (shown.allowLan ? QStringLiteral("its address:") : QStringLiteral("localhost:"))
                                         : listenAddress(shown).section(QLatin1Char(':'), 0, 0) + QLatin1Char(':'))
                                    + port);
        const QString target = name(shown.targetHost + QLatin1Char(':') + QString::number(shown.targetPort));
        switch (shown.type) {
        case PortForward::Type::Local:
            return QStringLiteral("Programs on this computer open %1 and reach %2 as %3 sees it%4.")
                .arg(opened, target, there, through);
        case PortForward::Type::Socket:
            return QStringLiteral("Programs on this computer open %1 and reach the socket %2 on %3%4.")
                .arg(opened, name(shown.targetHost), there, through);
        case PortForward::Type::Dynamic:
            return QStringLiteral("Set your programs' SOCKS5 proxy to %1: their connections leave from %2%3.")
                .arg(opened, there, through);
        case PortForward::Type::HttpProxy:
            return QStringLiteral("Set your programs' HTTP proxy to %1 (also for HTTPS): their connections leave from %2%3.")
                .arg(opened, there, through);
        case PortForward::Type::Remote:
            return QStringLiteral("Programs on %1 open %2 there and reach %3 on this computer%4.")
                .arg(there, opened, target, through);
        case PortForward::Type::ReverseDynamic:
            break;
        }
        return QStringLiteral("Programs on %1 set their SOCKS5 proxy to %2 there: they leave from this computer%3.")
            .arg(there, opened, through);
    };
    const auto fits = [this](const QString &text) {
        QTextDocument document;
        document.setDefaultFont(m_summary->font());
        document.setDocumentMargin(0);
        document.setHtml(text);
        return document.idealWidth() + 4 <= m_summary->width();
    };
    const QString whole = sentence(true, 100000);
    QString text = whole;
    if (!fits(text))
        text = sentence(false, 100000);
    for (int longest = 40; !fits(text) && longest >= 12; longest -= 4)
        text = sentence(false, longest);
    m_summary->setText(text);
    m_summary->setToolTip(text == whole ? QString() : whole);
}

// A text longer than its field is shown whole on hover.
void TunnelEditor::showWholeOnHover()
{
    for (auto *field : {m_name, m_address, m_key, m_here->address, m_there->address, m_command}) {
        const bool cut = field->fontMetrics().horizontalAdvance(field->text()) > field->width() - 14;
        field->setToolTip(cut ? field->text() : QString());
    }
    const int room = m_forwardList->viewport()->width() - 8;
    for (int row = 0; row < m_forwardList->count(); ++row) {
        auto *item = m_forwardList->item(row);
        item->setToolTip(m_forwardList->fontMetrics().horizontalAdvance(item->text()) > room ? item->text() : QString());
    }
}

void TunnelEditor::setRunner(const TunnelRunner *runner)
{
    m_runner = runner;
    const auto state = runner ? runner->state() : TunnelRunner::State::Stopped;
    m_open->setEnabled(state == TunnelRunner::State::Running);
    if (state == TunnelRunner::State::Stopped || state == TunnelRunner::State::Failed)
        emit restartNeeded(false);
    if (m_tunnel.forwards.isEmpty())
        return;
    TunnelCard::Level level = TunnelCard::Level::None;
    QString text, more;
    switch (state) {
    case TunnelRunner::State::Stopped: {
        QString user, host;
        quint16 port = 0;
        if (ownServer() && !m_tunnel.server.isEmpty()
            && !JumpHost::parseAddress(m_tunnel.server, &user, &host, &port)) {
            level = TunnelCard::Level::Problem;
            text = QStringLiteral("Not an address");
            more = QStringLiteral("Write it as user@host");
        } else {
            level = m_checks[Server].level;
            text = m_checks[Server].text;
            more = m_checks[Server].more;
        }
        break;
    }
    case TunnelRunner::State::Waking:
        level = TunnelCard::Level::Working;
        text = QStringLiteral("Waiting");
        more = runner->message();
        break;
    case TunnelRunner::State::Connecting:
        level = TunnelCard::Level::Working;
        text = QStringLiteral("Connecting");
        more = runner->message();
        break;
    case TunnelRunner::State::Retrying:
        level = TunnelCard::Level::Problem;
        text = QStringLiteral("Trying again in %1 s").arg(runner->secondsToRetry());
        more = runner->message();
        break;
    case TunnelRunner::State::Failed:
        level = TunnelCard::Level::Problem;
        text = QStringLiteral("Failed");
        more = runner->message();
        break;
    case TunnelRunner::State::Running:
        level = TunnelCard::Level::Ok;
        text = QStringLiteral("Connected");
        more = runner->usesTab() ? QStringLiteral("over an open tab's connection") : runner->message();
        break;
    }
    m_serverCard->setStatus(level, text, more);
    m_toServer->setLevel(level);

    // The two ends: the last check, or while running the port that listens.
    TunnelCard *const ends[] = {m_here, nullptr, m_there};
    const int listener = listensHere(forward().type) ? Here : Target;
    const auto states = runner ? runner->forwards() : QList<TunnelRunner::ForwardState>();
    for (const int end : {int(Here), int(Target)}) {
        if (end == listener && state == TunnelRunner::State::Running) {
            const auto mine = states.value(m_forward);
            if (mine.listening)
                ends[end]->setStatus(TunnelCard::Level::Ok, QStringLiteral("Listening"),
                                     QStringLiteral("%1 connection%2 · %3 ↓ %4 ↑")
                                         .arg(mine.connections)
                                         .arg(mine.connections == 1 ? QString() : QStringLiteral("s"))
                                         .arg(tunnelAmount(mine.received), tunnelAmount(mine.sent)));
            else
                ends[end]->setStatus(TunnelCard::Level::Problem, QStringLiteral("Not listening"), mine.message);
        } else {
            ends[end]->setStatus(m_checks[end].level, m_checks[end].text, m_checks[end].more);
        }
    }
    // Beyond the server: known only from a check.
    m_beyond->setLevel(m_checks[Target].level);
}

void TunnelEditor::setCheck(int card, TunnelCard::Level level, const QString &text, const QString &more)
{
    if (card < Here || card > Target)
        return;
    m_checks[card] = {level, text, more};
    setRunner(m_runner);
}
