// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "looknamedialog.h"

#include "statusline.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

bool askLookName(QWidget *parent, const LookNameQuestion &question, const QList<Look> &own, Look *look)
{
    constexpr int LongestName = 40;
    QDialog dialog(parent);
    dialog.setWindowTitle(question.title);
    dialog.setMinimumWidth(400);
    auto *form = new QFormLayout(&dialog);
    if (!question.from.isEmpty()) {
        auto *from = new QLabel(question.from, &dialog);
        from->setTextFormat(Qt::PlainText);
        form->addRow(QStringLiteral("Starts from:"), from);
    }
    // The user's themes to choose from; another name makes a new one.
    QLineEdit *theme = nullptr;
    if (question.rename) {
        theme = new QLineEdit(&dialog);
        form->addRow(QStringLiteral("Theme:"), theme);
    } else {
        auto *box = new QComboBox(&dialog);
        box->setEditable(true);
        box->setInsertPolicy(QComboBox::NoInsert);
        for (const auto &each : own)
            if (box->findText(each.name, Qt::MatchFixedString) < 0)
                box->addItem(each.name);
        theme = box->lineEdit();
        form->addRow(QStringLiteral("Theme:"), box);
    }
    theme->setObjectName(QStringLiteral("lookTheme"));
    theme->setMaxLength(LongestName);
    theme->setText(look->name);
    auto *variant = new QLineEdit(look->variant, &dialog);
    variant->setObjectName(QStringLiteral("lookVariant"));
    variant->setMaxLength(LongestName);
    variant->setPlaceholderText(QStringLiteral("e.g. Night"));
    form->addRow(QStringLiteral("Variant:"), variant);
    auto *status = new StatusLine(&dialog);
    form->addRow(QString(), status);
    auto *buttons = new QDialogButtonBox(&dialog);
    auto *save = buttons->addButton(question.button, QDialogButtonBox::AcceptRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const auto check = [&] {
        const QString name = theme->text().trimmed(), kind = variant->text().trimmed();
        const QString problem = name.isEmpty() || kind.isEmpty() ? QString() : lookNameProblem(own, name, kind, question.rename ? look->id : QString());
        save->setEnabled(!name.isEmpty() && !kind.isEmpty() && problem.isEmpty());
        status->setStatus(!problem.isEmpty() ? problem
                          : question.rename  ? QStringLiteral("The theme's name changes for all its variants.")
                                             : QStringLiteral("Theme: one of yours, or a new name."),
                          !problem.isEmpty());
    };
    QObject::connect(theme, &QLineEdit::textChanged, &dialog, check);
    QObject::connect(variant, &QLineEdit::textChanged, &dialog, check);
    check();
    if (question.rename || look->variant.isEmpty()) {
        variant->setFocus();
        variant->selectAll();
    } else {
        theme->setFocus();
        theme->selectAll();
    }
    if (dialog.exec() != QDialog::Accepted)
        return false;
    look->name = theme->text().trimmed();
    look->variant = variant->text().trimmed();
    return true;
}
