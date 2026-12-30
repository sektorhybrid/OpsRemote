// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QAbstractButton>
#include <QIcon>

// An "i" in a circle: explains what is beside it, on hover or with a click.
class InfoIcon final : public QAbstractButton
{
    Q_OBJECT

public:
    // Warning: a triangle in the warning colour, for what is missing and can be
    // put right. OtherSystem: a screen with a red "not available" sign, for what
    // this operating system does not have (user, 2026-12-29).
    enum class Kind { Info, Warning, OtherSystem };
    explicit InfoIcon(QWidget *parent, Kind kind = Kind::Info);
    void setInfo(const QString &html);
    // The information at once, without hovering.
    void showInfo();
    QSize sizeHint() const override;
    // Warning or OtherSystem for an entry of a menu, a drop-down or a list.
    static QIcon sign(Kind kind);

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    Kind m_kind;
};
