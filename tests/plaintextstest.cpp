// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Texts from elsewhere are shown as they are (plaintexts.h): a name such as
// "<img src=...>" never opens a file, in a label, a message box or a tooltip.

#include "plaintexts.h"

#include <QApplication>
#include <QEventLoop>
#include <QHelpEvent>
#include <QImage>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolTip>

#include <cstdio>

namespace {

int failures = 0;

void check(const char *what, bool good)
{
    std::printf("%s  %s\n", good ? "ok  " : "FAIL", what);
    failures += good ? 0 : 1;
}

QLabel *tip()
{
    for (auto *window : QApplication::topLevelWidgets())
        if (window->inherits("QTipLabel") && window->isVisible())
            return static_cast<QLabel *>(window);
    return nullptr;
}

void hover(QWidget *widget, const QPoint &at)
{
    QHelpEvent event(QEvent::ToolTip, at, widget->mapToGlobal(at));
    QApplication::sendEvent(widget, &event);
}

bool plain(const QLabel *label)
{
    return label && label->textFormat() == Qt::PlainText;
}

} // namespace

int main(int argc, char **argv)
{
    QApplication application(argc, argv);
    // A picture that is there, 400 pixels tall: a text that opens it shows
    // by its size.
    QTemporaryDir folder;
    const QString picture = folder.filePath(QStringLiteral("picture.png"));
    QImage image(400, 400, QImage::Format_RGB32);
    image.fill(Qt::red);
    if (!image.save(picture))
        return 2;
    const QString name = QStringLiteral("<img src=\"%1\">").arg(picture);
    {
        QLabel guessed(name);
        check("without the rule, a label opens the picture", guessed.sizeHint().height() >= 400);
    }
    PlainTexts::install();

    QLabel label(name);
    check("a label shows the name", label.sizeHint().height() < 100 && plain(&label));
    label.setText(name + QStringLiteral(" again"));
    check("and the next one", label.sizeHint().height() < 100);
    QLabel own(name);
    own.setTextFormat(Qt::RichText);
    check("our own formatted text stays formatted", own.sizeHint().height() >= 400);

    QMessageBox box(QMessageBox::Warning, QStringLiteral("Title"), name);
    box.setInformativeText(name);
    box.open();
    int labels = 0;
    bool allPlain = true;
    for (const auto *each : box.findChildren<QLabel *>()) {
        if (each->text() != name)
            continue;
        ++labels;
        allPlain = allPlain && plain(each) && each->height() < 200;
    }
    check("a message box, both texts", labels == 2 && allPlain);
    box.close();

    QInputDialog input;
    input.setLabelText(name);
    input.open();
    bool inputPlain = false;
    for (const auto *each : input.findChildren<QLabel *>())
        inputPlain = inputPlain || (each->text() == name && plain(each));
    check("an input box", inputPlain);
    input.close();

    QWidget window;
    window.resize(400, 300);
    auto *list = new QListWidget(&window);
    list->resize(200, 300);
    list->addItem(QStringLiteral("file"));
    list->item(0)->setToolTip(name);
    auto *info = new QWidget(&window);
    info->setGeometry(220, 0, 100, 100);
    info->setToolTip(QStringLiteral("<b>ours</b>"));
    PlainTexts::allowFormattedTips(info);
    window.show();
    hover(list->viewport(), list->visualItemRect(list->item(0)).center());
    check("a tooltip of a list", plain(tip()) && tip()->height() < 200);
    hover(info, QPoint(10, 10));
    check("our own formatted tooltip after it", tip() && tip()->text() == info->toolTip() && !plain(tip()));
    hover(list->viewport(), list->visualItemRect(list->item(0)).center());
    check("and a name again", tip() && tip()->text() == name && plain(tip()) && tip()->height() < 200);
    QToolTip::hideText();
    QEventLoop faded;
    QTimer::singleShot(500, &faded, &QEventLoop::quit);
    faded.exec();
    PlainTexts::showFormattedTip(window.mapToGlobal(QPoint(250, 50)), QStringLiteral("<b>ours</b>"), info, 1000);
    check("our own, shown by a click", tip() && !plain(tip()));
    return failures ? 1 : 0;
}
