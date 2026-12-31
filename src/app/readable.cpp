// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "readable.h"

#include "lookchange.h"
#include "picturecolours.h"

#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QGroupBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPaintEngine>
#include <QPainter>
#include <QPalette>
#include <QPointer>
#include <QSet>
#include <QStyleOptionComboBox>
#include <QPixmap>
#include <QTabWidget>
#include <QTransform>

#include <algorithm>
#include <tuple>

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

// A label in the colour of warnings or of errors.
constexpr char IsError[] = "opsremote-error";
void colourLabel(QLabel *label)
{
    const QString sheet = QStringLiteral("color: %1;").arg((label->property(IsError).toBool() ? notAvailableColour : warningColour).name());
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
    // Looked at when it is painted: only then it is certain how the look draws
    // the drop-down. After a change of look that is settled late, with the tool
    // bar's place (Kvantum, no. 229): then before the first painting, or the
    // hint would change its shade a moment after the look (no. 240).
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
            auto *field = static_cast<QLineEdit *>(object);
            LookChange::whenSettled(field, this, [field] { colour(field); });
            return false;
        }
        if (event->type() != QEvent::Paint)
            return false; // also the last ones, while the field is being deleted
        if (auto *field = static_cast<QLineEdit *>(object); field->text().isEmpty() && !m_waiting.contains(field)) {
            m_waiting.insert(field);
            QMetaObject::invokeMethod(this, [this, field, there = QPointer(field)] {
                m_waiting.remove(field);
                if (there)
                    colour(field);
            }, Qt::QueuedConnection);
        }
        return false;
    }

private:
    static void colour(QLineEdit *field)
    {
        const auto *box = qobject_cast<QComboBox *>(field->parentWidget());
        if (!box || box->size().isEmpty())
            return;
        // The look's own hint, not the shade made for the look before.
        const QColor hint = QApplication::palette(field).color(QPalette::Active, QPalette::PlaceholderText), ground = groundOf(box);
        const bool fine = contrastOf(mixed(ground, hint, hint.alphaF()), ground) >= Readable::Hints;
        const QColor shown = fine ? hint : readableShade(hint, {ground}, Readable::Hints * 1.02);
        if (shown == field->palette().color(QPalette::Active, QPalette::PlaceholderText))
            return;
        QPalette palette; // this one colour; the rest stays the look's
        for (const auto group : {QPalette::Active, QPalette::Inactive})
            palette.setColor(group, QPalette::PlaceholderText, shown);
        field->setPalette(palette);
    }

    QSet<const QLineEdit *> m_waiting;
};

// Another look: another shade.
class LabelWatcher final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::PaletteChange)
            colourLabel(static_cast<QLabel *>(object));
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
    const QList<QColor> inFields{palette.color(QPalette::Base), fieldGround(palette), palette.color(QPalette::Inactive, QPalette::Base)};
    QPalette fields = palette;
    for (const auto group : {QPalette::Active, QPalette::Inactive}) {
        palette.setColor(group, QPalette::PlaceholderText, readableShade(grey, grounds, Texts));
        fields.setColor(group, QPalette::PlaceholderText, readableShade(grey, inFields, Hints * 1.05));
    }
    // Text chosen in a field: WhiteSur, dark, writes white on pale blue. Lists
    // are written by the look itself.
    for (const auto group : {QPalette::Active, QPalette::Inactive}) {
        const QColor chosen = palette.color(group, QPalette::Highlight);
        fields.setColor(group, QPalette::HighlightedText,
                        onAccent(palette.color(group, QPalette::HighlightedText), mixed(palette.color(group, QPalette::Base), chosen, chosen.alphaF())));
    }
    // Not available: faint, on these and on what buttons and chosen lines stand.
    for (QPalette *one : {&palette, &fields}) {
        const auto faint = [one](QPalette::ColorRole role, const QList<QColor> &behind) {
            const QColor own = one->color(QPalette::Disabled, role);
            const bool fine = std::all_of(behind.cbegin(), behind.cend(), [&](const QColor &ground) { return contrastOf(mixed(ground, own, own.alphaF()), ground) >= Faint; });
            if (!fine)
                one->setColor(QPalette::Disabled, role, readableShade(own, behind, Faint * 1.05));
        };
        const QList<QColor> behind = one == &fields ? inFields + grounds : grounds;
        for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::PlaceholderText})
            faint(role, behind);
        // The chosen line of a list, and tabs, are a little darker than the rest.
        faint(QPalette::Text, behind + QList<QColor>{mixed(one->color(QPalette::Base), one->color(QPalette::Text), 0.12)});
        faint(QPalette::ButtonText, behind + QList<QColor>{one->color(QPalette::Disabled, QPalette::Button)});
        faint(QPalette::HighlightedText, {one->color(QPalette::Disabled, QPalette::Highlight)});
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

namespace {

QColor groundAt(const QPainter *painter, const QRect &where, double height)
{
    // The picture the window is painted on; device() is the widget itself.
    const QPaintEngine *engine = painter->paintEngine();
    const QPaintDevice *device = engine ? engine->paintDevice() : nullptr;
    if (!device || device->devType() != QInternal::Image || where.isEmpty())
        return {};
    // Not a copy: of a picture being painted that would be all its pixels, for
    // every text.
    const auto *picture = static_cast<const QImage *>(device);
    const QRect line = painter->deviceTransform().mapRect(QRectF(where.left(), where.top() + where.height() * height, where.width(), 1)).toAlignedRect();
    constexpr int Points = 9;
    const QColor window = QApplication::palette().color(QPalette::Window);
    QHash<QRgb, int> found;
    QList<QRgb> all;
    QRgb most = 0;
    int times = 0;
    for (int point = 1; point <= Points; ++point) {
        const QPoint at = QPoint(line.left() + line.width() * point / (Points + 1), line.center().y());
        if (!picture->rect().contains(at))
            continue;
        const QColor here = picture->pixelColor(at);
        // In a see-through window the look's own colour counts, not what may shine
        // through: a dark tip over a pale window is dark (2026-12-31).
        const QRgb seen = here.alpha() >= 64 ? here.rgb() : mixed(window, here, here.alphaF()).rgb();
        all.append(seen);
        if (const int now = ++found[seen]; now > times) {
            times = now;
            most = seen;
        }
    }
    if (all.isEmpty())
        return {};
    // A ground that changes from point to point has no most frequent colour: the
    // middle shade, so one odd point decides nothing.
    if (3 * times < all.size()) {
        std::sort(all.begin(), all.end(), [](QRgb one, QRgb other) { return qGray(one) < qGray(other); });
        most = all.at(all.size() / 2);
    }
    return QColor::fromRgb(most);
}

}

QColor Readable::groundUnder(const QPainter *painter, const QRect &where)
{
    return groundAt(painter, where, 0.5);
}

QColor Readable::hardestUnder(const QPainter *painter, const QRect &where, const QColor &text)
{
    const QColor middle = groundUnder(painter, where);
    if (!middle.isValid())
        return {};
    QColor hardest = middle;
    double least = contrastOf(mixed(middle, text, text.alphaF()), middle);
    // Not what lies above or below a part that is lower than its text.
    const auto samePart = [&middle](const QColor &ground) {
        if (isColoured(middle) != isColoured(ground))
            return false;
        const int apart = qAbs(middle.hsvHue() - ground.hsvHue());
        return isColoured(middle) ? qMin(apart, 360 - apart) <= 25 : contrastOf(middle, ground) < 1.6;
    };
    // As high as the text, which can be higher than its room.
    const int side = qMax(where.height(), painter->fontMetrics().height());
    const QRect line(where.left(), where.center().y() - side / 2, where.width(), side);
    for (const double height : {0.05, 0.25, 0.75, 0.95}) {
        const QColor ground = groundAt(painter, line, height);
        if (!ground.isValid() || !samePart(ground))
            continue;
        if (const double seen = contrastOf(mixed(ground, text, text.alphaF()), ground); seen < least) {
            least = seen;
            hardest = ground;
        }
    }
    return hardest;
}

QColor Readable::onGround(const QColor &text, const QColor &ground, double least)
{
    // A paler text on a shaded line (a menu's shortcut) needs a little more; it
    // is written in its whole colour before it gets another one.
    const double seen = contrastOf(mixed(ground, text, text.alphaF()), ground);
    if (text.alpha() < 255 && least == OnAccent && isColoured(ground)) {
        if (seen >= least)
            return text;
        const QColor whole = QColor::fromRgb(text.rgb());
        return contrastOf(whole, ground) >= least ? whole : onAccent(whole, ground);
    }
    if (seen >= least)
        return text;
    static QMap<std::tuple<QRgb, QRgb, int>, QColor> known;
    const auto key = std::tuple(text.rgba(), ground.rgb(), qRound(least * 10));
    const auto before = known.constFind(key);
    if (before != known.cend())
        return *before;
    return *known.insert(key, least == OnAccent && isColoured(ground) ? onAccent(text, ground) : readableShade(text, {ground}, least * 1.02));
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

namespace {

// Whether enough of a drawing stands out from what is behind it.
bool standsOut(const QImage &drawing, const QColor &ground)
{
    int ink = 0, seen = 0;
    for (int y = 0; y < drawing.height(); ++y) {
        for (int x = 0; x < drawing.width(); ++x) {
            const QColor own = drawing.pixelColor(x, y);
            if (own.alpha() < 40)
                continue;
            ++ink;
            seen += contrastOf(mixed(ground, own, own.alphaF()), ground) >= Readable::Icons;
        }
    }
    return seen * 6 >= ink;
}

}

QIcon Readable::iconOnRow(const QIcon &icon, const QSize &size, double scale, const QColor &ground, const QColor &text, QIcon::Mode mode)
{
    const auto drawn = [&](QIcon::State state) {
        return icon.pixmap(size, scale, QIcon::Normal, state).toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    };
    if (standsOut(icon.pixmap(size, scale, mode).toImage(), ground))
        return icon;
    QIcon readable;
    for (const auto state : {QIcon::Off, QIcon::On}) {
        QImage image = drawn(state);
        QPainter painter(&image);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(QRect(QPoint(), size), text);
        painter.end();
        const QPixmap plain = QPixmap::fromImage(image);
        for (const auto shown : {QIcon::Normal, QIcon::Active, QIcon::Selected})
            readable.addPixmap(plain, shown, state);
        painter.begin(&image);
        painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        painter.fillRect(QRect(QPoint(), size), QColor(0, 0, 0, 102));
        painter.end();
        readable.addPixmap(QPixmap::fromImage(image), QIcon::Disabled, state);
    }
    return readable;
}

QPixmap Readable::iconOn(const QPixmap &icon, const QColor &ground, const QColor &colour)
{
    if (icon.isNull() || standsOut(icon.toImage(), ground))
        return icon;
    QPixmap readable(icon);
    QPainter painter(&readable);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(readable.rect(), colour);
    painter.end();
    return readable;
}

bool Readable::hasShape(const QPixmap &icon)
{
    const QImage drawn = icon.toImage().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < drawn.height(); ++y)
        for (int x = 0; x < drawn.width(); ++x)
            if (qAlpha(drawn.pixel(x, y)) >= 128)
                return true;
    return false;
}

QPixmap Readable::iconWithEdge(const QPixmap &icon, const QColor &ground)
{
    const QImage drawn = icon.toImage().convertToFormat(QImage::Format_ARGB32);
    if (drawn.isNull())
        return icon;
    // Its clearest part counts: the theme's icons stay as they are otherwise.
    QImage list(drawn.size(), QImage::Format_RGB32);
    list.setDevicePixelRatio(drawn.devicePixelRatio());
    list.fill(ground);
    QPainter(&list).drawImage(0, 0, drawn);
    if (contrastOf(clearestColour(list, ground), ground) >= Icons)
        return icon;
    const QRgb edge = readableShade(QColor(140, 140, 140), {ground}, Hints).rgb();
    const int thick = qMax(1, qRound(icon.devicePixelRatio()));
    // Its shadow is not part of the outline.
    const auto inside = [&drawn](int x, int y) { return drawn.valid(x, y) && qAlpha(drawn.pixel(x, y)) >= 128; };
    QImage edged = drawn;
    for (int y = 0; y < drawn.height(); ++y)
        for (int x = 0; x < drawn.width(); ++x)
            if (inside(x, y) && !(inside(x - thick, y) && inside(x + thick, y) && inside(x, y - thick) && inside(x, y + thick)))
                edged.setPixel(x, y, edge);
    return QPixmap::fromImage(edged);
}

QPixmap Readable::quietIcon(const QIcon &icon, const QSize &size, double scale, const QColor &ground)
{
    QPixmap usual = icon.pixmap(size, scale, QIcon::Disabled);
    if (usual.isNull() || standsOut(usual.toImage(), ground))
        return usual;
    const QImage own = icon.pixmap(size, scale).toImage().convertToFormat(QImage::Format_ARGB32);
    QImage quiet;
    // Its greys, as strong as needed; one still too close, darker or lighter too.
    for (const double change : {0.0, 0.25, 0.5}) {
        for (int tenths = 4; tenths <= 10; ++tenths) {
            const double part = tenths / 10.0;
            quiet = own;
            for (int y = 0; y < quiet.height(); ++y) {
                auto *line = reinterpret_cast<QRgb *>(quiet.scanLine(y));
                for (int x = 0; x < quiet.width(); ++x) {
                    const int grey = qRound(qGray(line[x]) * (1 - change) + (ground.lightness() < 128 ? 255 * change : 0));
                    line[x] = qRgba(grey, grey, grey, qRound(qAlpha(line[x]) * part));
                }
            }
            if (standsOut(quiet, ground))
                return QPixmap::fromImage(quiet);
        }
    }
    return QPixmap::fromImage(quiet);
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

namespace {

void setColoured(QLabel *label, bool coloured, bool error)
{
    static auto *watcher = new LabelWatcher(qApp);
    label->removeEventFilter(watcher);
    label->setProperty(IsError, coloured && error);
    if (coloured) {
        label->installEventFilter(watcher);
        colourLabel(label);
    } else {
        label->setStyleSheet(QString());
    }
}

}

void Readable::setWarning(QLabel *label, bool warning)
{
    setColoured(label, warning, false);
}

void Readable::setError(QLabel *label, bool error)
{
    setColoured(label, error, true);
}
