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
    const QColor selected = palette.color(QPalette::Highlight);
    if (selected.hslSaturation() >= 60)
        return selected;
    // Its links have the accent, unless nobody chose their colour: then it is
    // Qt's pure blue (macOS), and the system's own accent is right (no. 142).
    const QColor link = palette.color(QPalette::Link), accent = palette.color(QPalette::Accent);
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

// The colour the look writes on its buttons, as it is drawn.
QColor writtenColour(const QStyleOptionButton &button, const QWidget *widget)
{
    constexpr int Ground = 128;
    QImage image(widget->size(), QImage::Format_RGB32);
    image.fill(QColor(Ground, Ground, Ground));
    QPainter painter(&image);
    QStyleOptionButton plain(button);
    plain.text = QStringLiteral("MMM");
    widget->style()->drawControl(QStyle::CE_PushButtonLabel, &plain, &painter, widget);
    painter.end();
    double lighter = 0; // more than the text's shadow is darker
    QColor lightest(Qt::black), darkest(Qt::white);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            const int grey = qGray(pixel.rgb());
            lighter += grey - Ground;
            if (grey > qGray(lightest.rgb()))
                lightest = pixel;
            if (grey < qGray(darkest.rgb()))
                darkest = pixel;
        }
    }
    return lighter > 0 ? lightest : darkest;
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

void AccentButton::paintEvent(QPaintEvent *event)
{
    if (!isEnabled()) {
        QPushButton::paintEvent(event);
        return;
    }
    QStyleOptionButton option;
    initStyleOption(&option);
    QColor fill = ownFill.isValid() ? ownFill : accentColour(palette());
    fill.setAlpha(255);
    if (isDown())
        fill = fill.darker(118);
    else if (underMouse())
        fill = fill.lighter(110);
    QPainter painter(this);
    painter.drawImage(0, 0, tinted(option, this, fill));
    // The look's own text, with its shadow, unless it cannot be read here.
    const QColor own = writtenColour(option, this), text = ownFill.isValid() ? QColor(Qt::white) : Readable::onAccent(own, fill);
    if (text == own) {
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
