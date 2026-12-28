// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "formstyle.h"
#include "seethroughstyle.h"

#include <QFormLayout>
#include <QProxyStyle>
#include <QWidget>

namespace {

class CommonFormRules : public QProxyStyle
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
    const bool complete = style->styleHint(QStyle::SH_FormLayoutFieldGrowthPolicy) == QFormLayout::AllNonFixedFieldsGrow
                          && dynamic_cast<SeeThroughLayer *>(style);
    return complete ? style : new SeeThroughStyle<CommonFormRules>(style);
}
