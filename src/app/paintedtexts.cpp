// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "paintedtexts.h"

#include <QImage>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QTransform>
#include <QWidget>

#include <optional>

namespace {

// Keeps the texts, and where everything else is drawn. All but the texts is
// painted on a picture too: a look may ask what is behind a text.
class TextEngine final : public QPaintEngine
{
public:
    explicit TextEngine(QImage *picture) : QPaintEngine(AllFeatures), m_picture(picture) {}

    bool begin(QPaintDevice *) override { return m_painter.begin(m_picture); }
    bool end() override { return m_painter.end(); }
    void updateState(const QPaintEngineState &state) override
    {
        if (state.state().testFlag(DirtyTransform))
            m_transform = state.transform();
        if (state.state() & (DirtyClipRegion | DirtyClipPath | DirtyClipEnabled)) {
            QPainterPath path;
            if (state.state().testFlag(DirtyClipPath))
                path = state.clipPath();
            else
                path.addRegion(state.clipRegion());
            if (!state.isClipEnabled() || state.clipOperation() == Qt::NoClip)
                m_clip.reset();
            else if (state.state() & (DirtyClipRegion | DirtyClipPath))
                m_clip = state.clipOperation() == Qt::IntersectClip && m_clip ? m_clip->intersected(m_transform.map(path)) : m_transform.map(path);
        }
        if (state.state().testFlag(DirtyPen))
            m_colour = state.pen().color();
        if (state.state().testFlag(DirtyOpacity))
            m_opacity = state.opacity();
        m_painter.resetTransform();
        if (m_clip)
            m_painter.setClipPath(*m_clip);
        else
            m_painter.setClipping(false);
        m_painter.setTransform(m_transform);
        m_painter.setPen(state.pen());
        m_painter.setBrush(state.brush());
        m_painter.setBrushOrigin(state.brushOrigin());
        m_painter.setOpacity(state.opacity());
        m_painter.setCompositionMode(state.compositionMode());
        m_painter.setRenderHints(m_painter.renderHints(), false);
        m_painter.setRenderHints(state.renderHints());
    }
    void drawTextItem(const QPointF &at, const QTextItem &item) override
    {
        const QRectF where(at.x(), at.y() - item.ascent(), item.width(), item.ascent() + item.descent());
        if (item.text().trimmed().isEmpty())
            return;
        QColor colour = m_colour;
        colour.setAlphaF(float(colour.alphaF() * m_opacity));
        // Some looks write a shadow first, and a field its chosen text once more
        // in another colour: what is written last is seen.
        const QRect here = m_transform.mapRect(where).toAlignedRect();
        if (m_clip && !m_clip->contains(QRectF(here).center()))
            return; // cut away: a field's chosen text in its ordinary colour
        const QRect visible = m_clip ? here & m_clip->boundingRect().toAlignedRect() : here;
        texts.removeIf([&](const PaintedText &before) {
            const QPoint apart = before.where.topLeft() - here.topLeft();
            return before.text == item.text() && qAbs(apart.x()) <= 2 && qAbs(apart.y()) <= 2;
        });
        texts.append({item.text(), visible, colour});
    }
    void drawPixmap(const QRectF &where, const QPixmap &pixmap, const QRectF &part) override
    {
        drawn(where);
        m_painter.drawPixmap(where, pixmap, part);
    }
    void drawImage(const QRectF &where, const QImage &image, const QRectF &part, Qt::ImageConversionFlags flags) override
    {
        drawn(where);
        m_painter.drawImage(where, image, part, flags);
    }
    void drawTiledPixmap(const QRectF &where, const QPixmap &pixmap, const QPointF &from) override
    {
        drawn(where);
        m_painter.drawTiledPixmap(where, pixmap, from);
    }
    void drawPath(const QPainterPath &path) override
    {
        drawn(path.boundingRect());
        m_painter.drawPath(path);
    }
    void drawPolygon(const QPointF *points, int count, PolygonDrawMode mode) override { polygon(points, count, mode); }
    void drawPolygon(const QPoint *points, int count, PolygonDrawMode mode) override { polygon(points, count, mode); }
    void drawRects(const QRectF *rects, int count) override { rectangles(rects, count); }
    void drawRects(const QRect *rects, int count) override { rectangles(rects, count); }
    void drawLines(const QLineF *lines, int count) override { strokes(lines, count); }
    void drawLines(const QLine *lines, int count) override { strokes(lines, count); }
    void drawEllipse(const QRectF &where) override { drawn(where); m_painter.drawEllipse(where); }
    void drawEllipse(const QRect &where) override { drawEllipse(QRectF(where)); }
    void drawPoints(const QPointF *, int) override {}
    void drawPoints(const QPoint *, int) override {}
    Type type() const override { return User; }

    QList<PaintedText> texts;
    QList<QRect> shapes;

private:
    void drawn(const QRectF &where) { shapes.append(m_transform.mapRect(where).toAlignedRect()); }
    template<typename Point>
    void polygon(const Point *points, int count, PolygonDrawMode mode)
    {
        QPolygonF all;
        for (int i = 0; i < count; ++i)
            all.append(points[i]);
        drawn(all.boundingRect());
        if (mode == PolylineMode)
            m_painter.drawPolyline(all);
        else
            m_painter.drawPolygon(all, mode == WindingMode ? Qt::WindingFill : Qt::OddEvenFill);
    }
    template<typename Rect>
    void rectangles(const Rect *rects, int count)
    {
        for (int i = 0; i < count; ++i)
            drawn(rects[i]);
        m_painter.drawRects(rects, count);
    }
    template<typename Line>
    void strokes(const Line *lines, int count)
    {
        for (int i = 0; i < count; ++i)
            drawn(QRectF(QLineF(lines[i]).p1(), QLineF(lines[i]).p2()).normalized());
        m_painter.drawLines(lines, count);
    }

    QImage *m_picture;
    QPainter m_painter;

    QTransform m_transform;
    QColor m_colour = Qt::black;
    std::optional<QPainterPath> m_clip;
    double m_opacity = 1;
};

// A picture for whoever paints on it, with an engine of its own.
class TextDevice final : public QImage
{
public:
    // Both share the pixels, which belong to the first.
    explicit TextDevice(QImage &pixels)
        : QImage(pixels.bits(), pixels.width(), pixels.height(), pixels.bytesPerLine(), pixels.format()), m_engine(&pixels)
    {
    }
    QPaintEngine *paintEngine() const override { return &m_engine; }
    const QList<PaintedText> &texts() const { return m_engine.texts; }
    const QList<QRect> &shapes() const { return m_engine.shapes; }

private:
    mutable TextEngine m_engine;
};

}

QList<PaintedText> paintedTexts(QWidget *widget, const QImage &behind, QList<QRect> *shapes)
{
    if (widget->size().isEmpty())
        return {};
    QImage pixels = behind.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    pixels.setDotsPerMeterX(qRound(widget->logicalDpiX() / 0.0254));
    pixels.setDotsPerMeterY(qRound(widget->logicalDpiY() / 0.0254));
    TextDevice device(pixels);
    device.setDotsPerMeterX(pixels.dotsPerMeterX());
    device.setDotsPerMeterY(pixels.dotsPerMeterY());
    widget->render(&device, QPoint(), QRegion(), QWidget::RenderFlags());
    if (shapes)
        *shapes = device.shapes();
    return device.texts();
}
