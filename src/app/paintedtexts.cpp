// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "paintedtexts.h"

#include <QPaintDevice>
#include <QPaintEngine>
#include <QPainterPath>
#include <QPen>
#include <QTransform>
#include <QWidget>

#include <optional>

namespace {

// Keeps the texts and lets everything else pass.
class TextEngine final : public QPaintEngine
{
public:
    TextEngine() : QPaintEngine(AllFeatures) {}

    bool begin(QPaintDevice *) override { return true; }
    bool end() override { return true; }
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
        texts.removeIf([&](const PaintedText &before) {
            const QPoint apart = before.where.topLeft() - here.topLeft();
            return before.text == item.text() && qAbs(apart.x()) <= 2 && qAbs(apart.y()) <= 2;
        });
        texts.append({item.text(), m_transform.mapRect(where).toAlignedRect(), colour});
    }
    void drawPixmap(const QRectF &, const QPixmap &, const QRectF &) override {}
    void drawImage(const QRectF &, const QImage &, const QRectF &, Qt::ImageConversionFlags) override {}
    void drawTiledPixmap(const QRectF &, const QPixmap &, const QPointF &) override {}
    void drawPath(const QPainterPath &) override {}
    void drawPolygon(const QPointF *, int, PolygonDrawMode) override {}
    void drawPolygon(const QPoint *, int, PolygonDrawMode) override {}
    void drawRects(const QRectF *, int) override {}
    void drawRects(const QRect *, int) override {}
    void drawLines(const QLineF *, int) override {}
    void drawLines(const QLine *, int) override {}
    void drawEllipse(const QRectF &) override {}
    void drawEllipse(const QRect &) override {}
    void drawPoints(const QPointF *, int) override {}
    void drawPoints(const QPoint *, int) override {}
    Type type() const override { return User; }

    QList<PaintedText> texts;

private:
    QTransform m_transform;
    QColor m_colour = Qt::black;
    std::optional<QPainterPath> m_clip;
    double m_opacity = 1;
};

class TextDevice final : public QPaintDevice
{
public:
    explicit TextDevice(const QWidget *widget) : m_widget(widget) {}
    QPaintEngine *paintEngine() const override { return &m_engine; }
    const QList<PaintedText> &texts() const { return m_engine.texts; }

protected:
    int metric(PaintDeviceMetric what) const override
    {
        switch (what) {
        case PdmWidth: return m_widget->width();
        case PdmHeight: return m_widget->height();
        case PdmWidthMM: return m_widget->widthMM();
        case PdmHeightMM: return m_widget->heightMM();
        case PdmDpiX:
        case PdmPhysicalDpiX: return m_widget->logicalDpiX();
        case PdmDpiY:
        case PdmPhysicalDpiY: return m_widget->logicalDpiY();
        case PdmDevicePixelRatio: return 1;
        case PdmDevicePixelRatioScaled: return int(devicePixelRatioFScale());
        case PdmNumColors: return 0;
        case PdmDepth: return 32;
        default: return QPaintDevice::metric(what);
        }
    }

private:
    const QWidget *m_widget;
    mutable TextEngine m_engine;
};

}

QList<PaintedText> paintedTexts(QWidget *widget)
{
    TextDevice device(widget);
    widget->render(&device, QPoint(), QRegion(), QWidget::RenderFlags());
    return device.texts();
}
