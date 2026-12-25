// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "formstyle.h"

#include <QFormLayout>
#include <QProxyStyle>
#include <QWidget>

namespace {

class CommonFormRules final : public QProxyStyle
{
public:
    explicit CommonFormRules(QStyle *style) : QProxyStyle(style) { setObjectName(style->objectName()); }

    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
                  QStyleHintReturn *data) const override
    {
        if (hint == SH_FormLayoutFieldGrowthPolicy)
            return QFormLayout::AllNonFixedFieldsGrow;
        return QProxyStyle::styleHint(hint, option, widget, data);
    }

    using QProxyStyle::polish;
    void polish(QWidget *widget) override
    {
        QProxyStyle::polish(widget);
        // Its whole area is its place in the layout.
        widget->setAttribute(Qt::WA_LayoutUsesWidgetRect);
    }
};

} // namespace

QStyle *withCommonFormRules(QStyle *style)
{
    return style->styleHint(QStyle::SH_FormLayoutFieldGrowthPolicy) == QFormLayout::AllNonFixedFieldsGrow
               ? style
               : new CommonFormRules(style);
}
