// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "roundedcorners.h"
#include "lookchange.h"
#include "seethrough.h"

#include <QApplication>
#include <QEvent>
#include <QFrame>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTimer>
#include <QWidget>

namespace {

enum Corner { TopLeft, TopRight, BottomLeft, BottomRight };

int cornerRadius = 0;
QList<QPointer<RoundedCorners>> everyCorners;

bool nearly(const QColor &a, const QColor &b)
{
    return qAbs(a.red() - b.red()) < 3 && qAbs(a.green() - b.green()) < 3 && qAbs(a.blue() - b.blue()) < 3;
}

class CornerPiece final : public QWidget
{
public:
    CornerPiece(Corner corner, QWidget *parent) : QWidget(parent), m_corner(corner)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }
    QColor border; // the area's own border, curved here too (invalid: none)

protected:
    void paintEvent(QPaintEvent *) override
    {
        // The square less a quarter circle centred on the inner corner.
        const qreal side = width();
        const QPointF centre(m_corner == TopLeft || m_corner == BottomLeft ? side : 0,
                             m_corner == TopLeft || m_corner == TopRight ? side : 0);
        QPainterPath outside;
        outside.addRect(rect());
        QPainterPath inside;
        inside.addEllipse(centre, side, side);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        SeeThrough::fill(painter, this, outside.subtracted(inside), SeeThrough::windowColour(window()), SeeThrough::Part::Background);
        if (border.isValid()) {
            // Meets the straight border lines (1 px, on the area's edge) at the
            // square's sides.
            painter.setPen(QPen(border, 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(centre, side - 0.5, side - 0.5);
        }
    }

private:
    Corner m_corner;
};

}

RoundedCorners::RoundedCorners(QWidget *parent) : QObject(parent)
{
    for (int corner = TopLeft; corner <= BottomRight; ++corner) {
        m_pieces[corner] = new CornerPiece(Corner(corner), parent);
        m_pieces[corner]->hide();
    }
    everyCorners.append(this);
}

int RoundedCorners::radius()
{
    return cornerRadius;
}

void RoundedCorners::setRadius(int radius)
{
    if (radius == cornerRadius)
        return;
    cornerRadius = radius;
    everyCorners.removeAll(nullptr);
    for (const auto &corners : std::as_const(everyCorners))
        corners->setArea(corners->m_area);
    // Table outlines and the like read it when they are drawn.
    for (auto *widget : QApplication::allWidgets())
        widget->update();
}

void RoundedCorners::follow(QWidget *target)
{
    auto *corners = new RoundedCorners(target->parentWidget());
    corners->m_target = target;
    target->installEventFilter(corners);
    corners->setArea(target->geometry());
}

bool RoundedCorners::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::Move:
    case QEvent::Resize:
    case QEvent::Show:
    case QEvent::Hide: {
        auto *target = static_cast<QWidget *>(watched);
        setArea(target->isVisibleTo(target->parentWidget()) ? target->geometry() : QRect());
        break;
    }
    case QEvent::StyleChange:
    case QEvent::PaletteChange:
        setArea(m_area); // the border's colour again
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

void RoundedCorners::setArea(const QRect &whole)
{
    m_area = whole;
    const QRect area = whole.adjusted(m_inset, m_inset, -m_inset, -m_inset);
    const int side = radius();
    const bool shown = side > 0 && area.width() > 2 * side && area.height() > 2 * side;
    const QPoint at[4] = {area.topLeft(), {area.right() + 1 - side, area.top()},
                          {area.left(), area.bottom() + 1 - side},
                          {area.right() + 1 - side, area.bottom() + 1 - side}};
    for (int corner = TopLeft; corner <= BottomRight; ++corner) {
        m_pieces[corner]->setVisible(shown);
        if (!shown)
            continue;
        m_pieces[corner]->setGeometry(QRect(at[corner], QSize(side, side)));
        m_pieces[corner]->raise();
    }
    // A framed target (a list): its border's colour, as the style drew it
    // half way down its left edge, once it has been drawn.
    auto *frame = qobject_cast<QFrame *>(m_target.data());
    if (shown && frame && frame->frameWidth() > 0) {
        LookChange::whenSettled(this, this, [this] {
            auto *frame = qobject_cast<QFrame *>(m_target.data());
            if (!frame || !frame->isVisible())
                return;
            // Some themes draw it a pixel or two inside the list's edge.
            const auto edge = frame->grab(QRect(0, frame->height() / 2, frame->frameWidth(), 1)).toImage();
            const QColor outside = SeeThrough::windowColour(frame->window());
            int inset = 0;
            while (inset < edge.width() - 1 && nearly(edge.pixelColor(inset, 0), outside))
                ++inset;
            const QColor border = edge.pixelColor(inset, 0);
            inset = qRound(inset / edge.devicePixelRatio());
            if (inset != m_inset) {
                m_inset = inset;
                setArea(m_area);
            }
            for (auto *piece : m_pieces) {
                auto *corner = static_cast<CornerPiece *>(piece);
                if (corner->border != border) {
                    corner->border = border;
                    corner->update();
                }
            }
        });
    }
}
