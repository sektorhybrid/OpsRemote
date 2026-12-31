// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "accentbutton.h"

#include "picturecolours.h"
#include "readable.h"

#include <QDialog>
#include <QImage>
#include <QPainter>
#include <QStyleOptionButton>

QColor accentColour(const QPalette &palette)
{
    const QColor selected = frontColour(palette, QPalette::Highlight);
    if (selected.hslSaturation() >= 60)
        return selected;
    // Its links have the accent, unless nobody chose their colour: then it is
    // Qt's pure blue (macOS), and the system's own accent is right (no. 142).
    const QColor link = frontColour(palette, QPalette::Link), accent = frontColour(palette, QPalette::Accent);
    return link == QColor(Qt::blue) && accent.hslSaturation() >= 60 ? accent : link;
}

QColor rolloverColour(const QPalette &palette)
{
    return mixed(palette.color(QPalette::AlternateBase), palette.color(QPalette::Text), 0.2);
}

namespace {

double brightness(int red, int green, int blue)
{
    return 0.299 * red + 0.587 * green + 0.114 * blue;
}

// The button as the look draws it, tinted: its corners, edge, shading and
// shadow stay, as on the buttons beside it, in every theme.
QImage tinted(const QStyleOptionButton &button, const QWidget *widget, const QColor &fill)
{
    QStyleOptionButton plain(button);
    plain.state &= ~(QStyle::State_MouseOver | QStyle::State_HasFocus | QStyle::State_KeyboardFocusChange | QStyle::State_Sunken);
    plain.state |= QStyle::State_Raised;
    plain.features = QStyleOptionButton::None;
    const double scale = widget->devicePixelRatioF();
    QImage image((QSizeF(widget->size()) * scale).toSize(), QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(scale);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    widget->style()->drawControl(QStyle::CE_PushButtonBevel, &plain, &painter, widget);
    painter.end();
    const QColor centre = image.pixelColor(image.width() / 2, image.height() / 2);
    if (centre.alpha() < 20) { // a style with nothing around its buttons
        image.fill(fill);
        return image;
    }
    const double middle = brightness(centre.red(), centre.green(), centre.blue());
    for (int y = 0; y < image.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb was = qUnpremultiply(line[x]);
            // The button itself, not the shadow around it.
            const double inside = qBound(0.0, (double(qAlpha(was)) / centre.alpha() - 0.4) / 0.5, 1.0);
            // Lighter or darker than its middle: so is the tint.
            const double shade = qBound(-60.0, brightness(qRed(was), qGreen(was), qBlue(was)) - middle, 60.0);
            const auto part = [&](int from, int to) { return qBound(0, qRound(from + (to + shade - from) * inside), 255); };
            const int alpha = qRound(qAlpha(was) + (qMin(255.0, 255.0 * qAlpha(was) / centre.alpha()) - qAlpha(was)) * inside);
            line[x] = qPremultiply(qRgba(part(qRed(was), fill.red()), part(qGreen(was), fill.green()), part(qBlue(was), fill.blue()), alpha));
        }
    }
    return image;
}

// The colour the look writes on its buttons, as it is drawn: of all that the
// label changes on the button, what differs most from it (a shadow does not).
QColor writtenColour(const QStyleOptionButton &button, const QWidget *widget)
{
    QImage before(widget->size(), QImage::Format_RGB32);
    before.fill(widget->palette().color(QPalette::Window));
    QStyleOptionButton plain(button);
    plain.text = QStringLiteral("MMM");
    plain.icon = QIcon();
    QPainter painter(&before);
    widget->style()->drawControl(QStyle::CE_PushButtonBevel, &plain, &painter, widget);
    painter.end();
    QImage after = before;
    painter.begin(&after);
    widget->style()->drawControl(QStyle::CE_PushButtonLabel, &plain, &painter, widget);
    painter.end();
    const QColor ground = before.pixelColor(before.rect().center());
    QColor written = ground;
    for (int y = 0; y < after.height(); ++y)
        for (int x = 0; x < after.width(); ++x)
            if (after.pixel(x, y) != before.pixel(x, y) && contrastOf(after.pixelColor(x, y), ground) > contrastOf(written, ground))
                written = after.pixelColor(x, y);
    return written;
}

}

static QColor ownFill;

void AccentButton::setFill(const QColor &colour)
{
    ownFill = colour;
}

void noButtonOnEnter(QDialog *window)
{
    for (auto *button : window->findChildren<QPushButton *>())
        button->setAutoDefault(false);
}

AccentButton::AccentButton(QWidget *parent) : QPushButton(parent)
{
    setAttribute(Qt::WA_Hover);
}

namespace {

constexpr int IconGap = 6, Beside = 8;

int labelWidth(const QPushButton *button)
{
    return button->iconSize().width() + IconGap + button->fontMetrics().horizontalAdvance(button->text());
}

// Icon and text in one colour, both in the middle; the icon alone where there
// is no room for both.
void writeLabel(QPainter *painter, const QPushButton *button, const QColor &colour)
{
    const QSize side = button->iconSize();
    const bool whole = button->width() >= labelWidth(button) + Beside;
    const QRect line = QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, {whole ? labelWidth(button) : side.width(), button->height()}, button->rect());
    const double scale = button->devicePixelRatioF();
    QPixmap drawn((QSizeF(side) * scale).toSize());
    drawn.setDevicePixelRatio(scale);
    drawn.fill(Qt::transparent);
    QPainter colouring(&drawn);
    button->icon().paint(&colouring, QRect(QPoint(), side));
    colouring.setCompositionMode(QPainter::CompositionMode_SourceIn);
    colouring.fillRect(QRect(QPoint(), side), colour);
    colouring.end();
    painter->drawPixmap(line.left(), (button->height() - side.height()) / 2, drawn);
    if (!whole)
        return;
    painter->setPen(colour);
    painter->drawText(line.adjusted(side.width() + IconGap, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, button->text());
}

// As the look draws a button, with our icon: some themes show none beside text.
void paintWithIcon(const QStyleOptionButton &option, QPushButton *button)
{
    QPainter painter(button);
    button->style()->drawControl(QStyle::CE_PushButtonBevel, &option, &painter, button);
    writeLabel(&painter, button, writtenColour(option, button));
}

}

QSize PictureButton::sizeHint() const
{
    return {labelWidth(this) + 2 * Beside, QPushButton::sizeHint().height()};
}

QSize PictureButton::minimumSizeHint() const
{
    return {iconSize().width() + 2 * Beside, sizeHint().height()};
}

void PictureButton::paintEvent(QPaintEvent *)
{
    QStyleOptionButton option;
    initStyleOption(&option);
    paintWithIcon(option, this);
}

// With an icon it may get as narrow as both need; without: as any button.
QSize AccentButton::minimumSizeHint() const
{
    const QSize usual = QPushButton::minimumSizeHint();
    return icon().isNull() ? usual : QSize(qMin(usual.width(), labelWidth(this) + 2 * Beside), usual.height());
}

void AccentButton::paintEvent(QPaintEvent *event)
{
    if (!isEnabled()) {
        if (icon().isNull())
            return QPushButton::paintEvent(event);
        QStyleOptionButton greyed;
        initStyleOption(&greyed);
        return paintWithIcon(greyed, this);
    }
    QStyleOptionButton option;
    initStyleOption(&option);
    QColor fill = ownFill.isValid() ? ownFill : accentColour(palette());
    fill.setAlpha(255);
    // The look's own text, with its shadow, unless it cannot be read here. The
    // same in every state.
    const QColor own = writtenColour(option, this), text = ownFill.isValid() ? QColor(Qt::white) : Readable::onAccent(own, fill);
    QImage ground;
    // The usual shade, or the other way where it would lose its colour or its
    // text, as the look paints it.
    const auto shaded = [&](const QColor &usual, const QColor &other) {
        ground = tinted(option, this, usual);
        bool good = usual.hsvSaturation() >= 90;
        for (const double height : {0.25, 0.5, 0.75}) // many are shaded from top to bottom
            good = good && contrastOf(text, ground.pixelColor(ground.width() / 2, int(ground.height() * height))) >= Readable::OnAccent * 1.02;
        if (!good)
            ground = tinted(option, this, other);
    };
    if (isDown())
        shaded(fill.darker(118), fill.lighter(120));
    else if (underMouse())
        shaded(fill.lighter(110), fill.darker(108));
    else
        ground = tinted(option, this, fill);
    QPainter painter(this);
    painter.drawImage(0, 0, ground);
    if (!icon().isNull()) {
        writeLabel(&painter, this, text);
    } else if (text == own) {
        style()->drawControl(QStyle::CE_PushButtonLabel, &option, &painter, this);
    } else {
        painter.setPen(text);
        painter.drawText(rect(), Qt::AlignCenter, this->text());
    }
    if (hasFocus() && option.state.testFlag(QStyle::State_KeyboardFocusChange)) {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(text, 1));
        painter.drawRoundedRect(QRectF(rect()).adjusted(3.5, 3.5, -3.5, -3.5), 2, 2);
    }
}
