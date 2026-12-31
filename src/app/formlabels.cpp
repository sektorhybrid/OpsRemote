// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "formcard.h"
#include "lookchange.h"

#include <QFormLayout>
#include <QWidget>

void alignFormLabels(QWidget *root)
{
    LookChange::follow(root, "labels", [root] {
        const auto forms = root->findChildren<QFormLayout *>();
        // At least the same width in every session type's window, so fields
        // start at the same place from tab to tab.
        int width = root->fontMetrics().horizontalAdvance(QStringLiteral("Files follow folder:")) + 8;
        for (auto *form : forms)
            for (int row = 0; row < form->rowCount(); ++row)
                if (auto *item = form->itemAt(row, QFormLayout::LabelRole); item && item->widget())
                    width = qMax(width, item->widget()->sizeHint().width());
        for (auto *form : forms)
            for (int row = 0; row < form->rowCount(); ++row)
                if (auto *item = form->itemAt(row, QFormLayout::LabelRole); item && item->widget())
                    item->widget()->setMinimumWidth(width);
    });
}
