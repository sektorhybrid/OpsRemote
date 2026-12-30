// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "readable.h"

#include "picturecolours.h"

#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QGroupBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPalette>
#include <QStyleOptionComboBox>
#include <QPixmap>
#include <QTabWidget>

namespace {

QColor warningColour(0xb9, 0x77, 0x0e);
QColor notAvailableColour(0xc6, 0x2f, 0x3b);
QList<QColor> currentGrounds;

// A field, as it is drawn: macOS's own is lighter than its palette says.
QColor fieldGround(const QPalette &palette)
{
    QWidget drawn;
    drawn.setPalette(palette);
    drawn.resize(220, 60);
    QLineEdit field(&drawn);
    field.setGeometry(10, 10, 200, 30);
    const QImage picture = drawn.grab().toImage();
    return picture.pixelColor((QPointF(110, 25) * picture.devicePixelRatio()).toPoint());
}

// Descriptions stand on windows, tab pages and groups, which some looks paint
// in other colours than their palette says: as they are drawn.
QList<QColor> groundsOf(const QPalette &palette)
{
    const QColor window = palette.color(QPalette::Window), base = palette.color(QPalette::Base);
    const QColor other = palette.color(QPalette::AlternateBase);
    QWidget drawn;
    drawn.setPalette(palette);
    drawn.resize(300, 200);
    auto *tabs = new QTabWidget(&drawn);
    tabs->setGeometry(20, 20, 260, 160);
    auto *page = new QWidget;
    tabs->addTab(page, QStringLiteral("page"));
    auto *group = new QGroupBox(page);
    group->setGeometry(40, 20, 160, 90);
    const QImage picture = drawn.grab().toImage();
    const auto at = [&](const QWidget *part, const QPoint &where) {
        return picture.pixelColor((QPointF(part->mapTo(&drawn, where)) * picture.devicePixelRatio()).toPoint());
    };
    return {window, base, mixed(base, other, other.alphaF()), at(&drawn, {8, 100}), at(page, {15, 60}), at(group, {80, 50})};
}

void colourWarning(QLabel *label)
{
    const QString sheet = QStringLiteral("color: %1;").arg(warningColour.name());
    if (label->styleSheet() != sheet)
        label->setStyleSheet(sheet);
}

// As the look draws this drop-down, in the middle of its text.
QColor groundOf(const QComboBox *box)
{
    QStyleOptionComboBox option;
    option.initFrom(box);
    option.editable = true;
    option.rect = QRect(QPoint(), box->size());
    QImage image(box->size(), QImage::Format_RGB32);
    image.fill(box->palette().color(QPalette::Window));
    QPainter painter(&image);
    box->style()->drawComplexControl(QStyle::CC_ComboBox, &option, &painter, box);
    painter.end();
    return image.pixelColor(image.rect().center());
}

class HintWatcher final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() != QEvent::PaletteChange && event->type() != QEvent::Show)
            return false;
        auto *field = static_cast<QLineEdit *>(object);
        const auto *box = qobject_cast<QComboBox *>(field->parentWidget());
        if (!box || box->size().isEmpty())
            return false;
        QPalette palette = field->palette();
        const QColor hint = palette.color(QPalette::Active, QPalette::PlaceholderText), ground = groundOf(box);
        if (contrastOf(mixed(ground, hint, hint.alphaF()), ground) >= Readable::Hints)
            return false;
        // A little more than asked: rounded, it must not come back here.
        const QColor readable = readableShade(hint, {ground}, Readable::Hints * 1.02);
        for (const auto group : {QPalette::Active, QPalette::Inactive})
            palette.setColor(group, QPalette::PlaceholderText, readable);
        if (readable != hint)
            field->setPalette(palette);
        return false;
    }
};

// Another look: another shade.
class WarningWatcher final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::PaletteChange)
            colourWarning(static_cast<QLabel *>(object));
        return false;
    }
};

}

void Readable::apply(QPalette palette)
{
    const QColor grey = palette.color(QPalette::Active, QPalette::PlaceholderText);
    const QList<QColor> grounds = groundsOf(palette);
    currentGrounds = grounds;
    warningColour = readableShade(QColor(0xb9, 0x77, 0x0e), grounds, Texts);
    notAvailableColour = readableShade(QColor(0xc6, 0x2f, 0x3b), grounds, Texts);
    const QList<QColor> inFields{palette.color(QPalette::Base), fieldGround(palette)};
    QPalette fields = palette;
    for (const auto group : {QPalette::Active, QPalette::Inactive}) {
        palette.setColor(group, QPalette::PlaceholderText, readableShade(grey, grounds, Texts));
        fields.setColor(group, QPalette::PlaceholderText, readableShade(grey, inFields, Hints));
    }
    // Text chosen in a field: WhiteSur, dark, writes white on pale blue. Lists
    // are written by the look itself.
    for (const auto group : {QPalette::Active, QPalette::Inactive}) {
        const QColor chosen = palette.color(group, QPalette::Highlight);
        fields.setColor(group, QPalette::HighlightedText,
                        onAccent(palette.color(group, QPalette::HighlightedText), mixed(palette.color(group, QPalette::Base), chosen, chosen.alphaF())));
    }
    QApplication::setPalette(palette);
    for (const char *kind : {"QLineEdit", "QPlainTextEdit", "QTextEdit"})
        QApplication::setPalette(fields, kind);
}

QList<QColor> Readable::grounds()
{
    return currentGrounds.isEmpty() ? QList<QColor>{QApplication::palette().color(QPalette::Window)} : currentGrounds;
}

QColor Readable::onAccent(const QColor &text, const QColor &ground)
{
    if (contrastOf(mixed(ground, text, text.alphaF()), ground) >= OnAccent)
        return text;
    return contrastOf(Qt::white, ground) >= OnAccent ? QColor(Qt::white) : QColor(20, 20, 20);
}

QColor Readable::quieter(const QColor &text, const QColor &ground, double part, double least)
{
    const QColor quiet = mixed(ground, text, part * text.alphaF());
    if (contrastOf(text, ground) >= Texts && contrastOf(quiet, ground) >= least)
        return quiet;
    return contrastOf(text, ground) >= Texts ? readableShade(quiet, {ground}, least) : onAccent(text, ground);
}

QColor Readable::on(const QColor &ground)
{
    return contrastOf(Qt::white, ground) >= contrastOf(Qt::black, ground) ? Qt::white : Qt::black;
}

QIcon Readable::icon(const QIcon &icon, const QSize &size, double scale, const QColor &ground)
{
    if (ground.lightness() >= 128)
        return icon;
    const auto drawn = [&](QIcon::Mode mode, QIcon::State state) {
        return icon.pixmap(size, scale, mode, state).toImage().convertToFormat(QImage::Format_ARGB32);
    };
    const QImage plain = drawn(QIcon::Normal, QIcon::Off);
    int ink = 0, seen = 0;
    for (int y = 0; y < plain.height(); ++y) {
        for (int x = 0; x < plain.width(); ++x) {
            const QColor own = plain.pixelColor(x, y);
            ink += own.alpha() >= 128;
            seen += own.alpha() >= 128 && contrastOf(own, ground) >= Hints;
        }
    }
    if (seen * 30 >= ink)
        return icon;
    QIcon readable;
    for (const auto mode : {QIcon::Normal, QIcon::Active, QIcon::Disabled, QIcon::Selected}) {
        for (const auto state : {QIcon::Off, QIcon::On}) {
            QImage image = drawn(mode, state);
            for (int y = 0; y < image.height(); ++y) {
                auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
                for (int x = 0; x < image.width(); ++x) {
                    const QColor own = QColor::fromRgb(line[x]);
                    if (qAlpha(line[x]) == 0 || own.hsvSaturation() > 60 || contrastOf(own, ground) >= Hints)
                        continue;
                    const int light = 255 - own.lightness();
                    line[x] = qRgba(light, light, light, qAlpha(line[x]));
                }
            }
            readable.addPixmap(QPixmap::fromImage(image), mode, state);
        }
    }
    return readable;
}

void Readable::keepHint(QComboBox *box)
{
    static auto *watcher = new HintWatcher(qApp);
    box->lineEdit()->installEventFilter(watcher);
}

QColor Readable::warning()
{
    return warningColour;
}

QColor Readable::notAvailable()
{
    return notAvailableColour;
}

void Readable::setWarning(QLabel *label, bool warning)
{
    static auto *watcher = new WarningWatcher(qApp);
    label->removeEventFilter(watcher);
    if (warning) {
        label->installEventFilter(watcher);
        colourWarning(label);
    } else {
        label->setStyleSheet(QString());
    }
}
