// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QIcon>
#include <QPushButton>

// Simple one-colour drawings for the everyday buttons, in the colour of a
// button's text: the same in every look, whatever the icon theme.
enum class LineIcon { Copy, Save, SaveAs, Delete, Add, Remove, Show, Hide, CopyTo, Edit, Lock, Up, Down, Send, Run, Hosts };
QIcon lineIcon(LineIcon icon);
void paintLineIcon(QPainter *painter, const QRectF &place, LineIcon icon, const QColor &colour);

// A small square button with such an icon; its name shows on hover and is
// what screen readers say.
class IconButton final : public QPushButton
{
public:
    IconButton(LineIcon icon, const QString &name, QWidget *parent);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
};
