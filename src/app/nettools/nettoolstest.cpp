// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "nettoolstest.h"

#include "networktools.h"
#include "../httprequest.h"
#include "panelmenu.h"
#include "statuspanel.h"
#include "tablebox.h"
#include "tabletest.h"
#include "toolpage.h"

#include <QAbstractScrollArea>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <memory>

namespace NetToolsTest {

bool setField(NetworkToolsWindow *tools, const QString &tool, const QString &field, const QString &value)
{
    auto *page = tools->page(tool);
    auto *widget = page ? page->findChild<QWidget *>(field) : nullptr;
    if (!widget || !widget->isEnabled())
        return false;
    if (auto *edit = qobject_cast<QLineEdit *>(widget)) {
        edit->setText(value);
        return true;
    }
    if (auto *text = qobject_cast<QPlainTextEdit *>(widget)) {
        text->setPlainText(value);
        return true;
    }
    if (auto *slider = qobject_cast<QSlider *>(widget)) {
        slider->setValue(value.toInt());
        return slider->value() == value.toInt();
    }
    // Headers of a request: a line each, "- " before one that is not sent.
    if (auto *table = qobject_cast<QTableWidget *>(widget)) {
        table->setRowCount(0);
        for (const auto &line : value.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            if (!press(tools, tool, QStringLiteral("addHeader")))
                return false;
            const int row = table->rowCount() - 1;
            const bool off = line.startsWith(QStringLiteral("- "));
            table->item(row, 0)->setCheckState(off ? Qt::Unchecked : Qt::Checked);
            table->item(row, 1)->setText(line.section(QLatin1Char(':'), 0, 0).mid(off ? 2 : 0));
            table->item(row, 2)->setText(line.section(QLatin1Char(':'), 1).trimmed());
        }
        return true;
    }
    if (auto *spin = qobject_cast<QSpinBox *>(widget)) {
        spin->setValue(value.toInt());
        return spin->value() == value.toInt();
    }
    if (auto *check = qobject_cast<QCheckBox *>(widget)) {
        check->setChecked(value == QStringLiteral("true"));
        return true;
    }
    if (auto *combo = qobject_cast<QComboBox *>(widget)) {
        int index = combo->findText(value, Qt::MatchFixedString);
        if (index < 0)
            index = combo->findText(value, Qt::MatchStartsWith);
        if (index < 0 && combo->isEditable()) {
            combo->setCurrentText(value);
            return true;
        }
        if (index < 0 || !(combo->model()->flags(combo->model()->index(index, 0)) & Qt::ItemIsEnabled))
            return false;
        combo->setCurrentIndex(index);
        emit combo->activated(index); // as when chosen by hand
        return true;
    }
    return false;
}

// Chooses an entry of the menu that handle opened last.
bool choose(NetworkToolsWindow *tools, const PanelMenu *handle, const QString &entry)
{
    const auto menus = handle->findChildren<QMenu *>(Qt::FindDirectChildrenOnly);
    if (menus.isEmpty())
        return false;
    auto *menu = menus.constLast();
    // "=file": the window with the open menu, pictured.
    if (entry.startsWith(QLatin1Char('='))) {
        QPixmap shot = tools->grab();
        QPainter painter(&shot);
        painter.drawPixmap(tools->mapFromGlobal(menu->pos()), menu->grab());
        painter.end();
        menu->close();
        return shot.save(entry.mid(1));
    }
    for (auto *action : menu->actions()) {
        if (action->text() != entry || !action->isEnabled())
            continue;
        menu->close();
        action->trigger();
        return true;
    }
    return false;
}

using TableTest::mouse;

// The mouse in a table, cells as "line,column" from 0:
//   click:BOX:2,1  add:BOX:4,1 (with Ctrl)  double:BOX:2,1  drag:BOX:1,0:3,1
//   line:BOX:2:ENTRY (its dot)  right:BOX:2,1:ENTRY
bool useTable(NetworkToolsWindow *tools, QWidget *page, const QString &what)
{
    const auto part = what.split(QLatin1Char(':'));
    auto *table = page->findChild<QAbstractItemView *>(part.value(1));
    auto *box = table ? TableBox::of(table) : nullptr;
    if (!box)
        return false;
    const auto cell = [&](int i) { return table->model()->index(part.value(i).section(QLatin1Char(','), 0, 0).toInt(), part.value(i).section(QLatin1Char(','), 1, 1).toInt()); };
    const auto middle = [&](int i) { return table->visualRect(cell(i)).center(); };
    const PanelMenu *handle = nullptr;
    for (const auto *one : page->findChildren<PanelMenu *>())
        if (one->box() == table)
            handle = one;
    if (!handle || !cell(2).isValid())
        return false;
    auto *view = table->viewport();
    if (part[0] == QStringLiteral("line")) {
        const QPoint where = box->linePlace(cell(2)).center();
        auto *strip = box->childAt(where);
        if (!strip)
            return false;
        strip->setAttribute(Qt::WA_UnderMouse); // as when the mouse is there, for a picture
        mouse(strip, QEvent::MouseMove, strip->mapFrom(box, where), Qt::NoButton, Qt::NoButton);
        mouse(strip, QEvent::MouseButtonPress, strip->mapFrom(box, where), Qt::LeftButton, Qt::LeftButton);
        return choose(tools, handle, what.section(QLatin1Char(':'), 3));
    }
    if (part[0] == QStringLiteral("right")) {
        mouse(view, QEvent::MouseButtonPress, middle(2), Qt::RightButton, Qt::RightButton);
        emit table->customContextMenuRequested(middle(2));
        return choose(tools, handle, what.section(QLatin1Char(':'), 3));
    }
    const auto keys = part[0] == QStringLiteral("add") ? Qt::ControlModifier : Qt::NoModifier;
    mouse(view, QEvent::MouseButtonPress, middle(2), Qt::LeftButton, Qt::LeftButton, keys);
    const int end = part[0] == QStringLiteral("drag") ? 3 : 2;
    if (end == 3)
        for (int step = 1; step <= 10; ++step)
            mouse(view, QEvent::MouseMove, middle(2) + (middle(3) - middle(2)) * step / 10, Qt::NoButton, Qt::LeftButton);
    mouse(view, QEvent::MouseButtonRelease, middle(end), Qt::LeftButton, Qt::NoButton, keys);
    if (part[0] == QStringLiteral("double")) {
        mouse(view, QEvent::MouseButtonDblClick, middle(2), Qt::LeftButton, Qt::LeftButton);
        mouse(view, QEvent::MouseButtonRelease, middle(2), Qt::LeftButton, Qt::NoButton);
    }
    return true;
}

bool press(NetworkToolsWindow *tools, const QString &tool, const QString &button)
{
    auto *page = tools->page(tool);
    if (button == QStringLiteral("close")) { // the window; "answer": the button in the question
        tools->close();
        return true;
    }
    // "menu:box:entry": the handle in that box, then the entry.
    if (button.startsWith(QStringLiteral("menu:"))) {
        for (auto *handle : page->findChildren<PanelMenu *>()) {
            if (handle->box()->objectName() != button.section(QLatin1Char(':'), 1, 1))
                continue;
            handle->click();
            return choose(tools, handle, button.section(QLatin1Char(':'), 2));
        }
        return false;
    }
    for (const char *how : {"click:", "add:", "double:", "drag:", "line:", "right:"})
        if (button.startsWith(QLatin1StringView(how)))
            return page && useTable(tools, page, button);
    auto *found = page ? page->findChild<QPushButton *>(button) : nullptr;
    if (!found)
        found = tools->findChild<QPushButton *>(button);
    for (auto *action : tools->findChild<StatusPanel *>()->findChildren<QPushButton *>())
        if (!found && action->text() == button && !action->isHidden())
            found = action;
    if (!found || !found->isEnabled())
        return false;
    found->click();
    return true;
}

namespace {

void say(const char *what, const QString &text)
{
    std::printf("%s%s\n", what, qPrintable(text));
}

// What a field shows now; a list's text.
QString valueOf(const QWidget *widget)
{
    if (const auto *edit = qobject_cast<const QLineEdit *>(widget))
        return edit->text();
    if (const auto *text = qobject_cast<const QPlainTextEdit *>(widget))
        return text->toPlainText().replace(QLatin1Char('\n'), QLatin1Char(' '));
    if (const auto *spin = qobject_cast<const QSpinBox *>(widget))
        return QString::number(spin->value());
    if (const auto *slider = qobject_cast<const QSlider *>(widget))
        return QString::number(slider->value());
    if (const auto *check = qobject_cast<const QCheckBox *>(widget))
        return check->isChecked() ? QStringLiteral("true") : QStringLiteral("false");
    if (const auto *combo = qobject_cast<const QComboBox *>(widget))
        return combo->currentText();
    if (const auto *table = qobject_cast<const QTableWidget *>(widget))
        return QStringLiteral("%1 rows").arg(table->rowCount());
    return {};
}

// Every field a user can change, for the check that a case changes each:
// "FIELD<TAB>tool<TAB>field<TAB>value now<TAB>each entry of a list…". One
// without a name is "?" and its class: no case can reach it.
void listFields(NetworkToolsWindow *tools)
{
    for (const auto *page : tools->findChildren<ToolPage *>()) {
        for (auto *widget : page->findChildren<QWidget *>()) {
            const auto *edit = qobject_cast<QLineEdit *>(widget);
            const auto *text = qobject_cast<QPlainTextEdit *>(widget);
            const auto *table = qobject_cast<QTableWidget *>(widget);
            auto *combo = qobject_cast<QComboBox *>(widget);
            // The editors inside lists and number fields are part of those.
            if (edit && (edit->isReadOnly() || qobject_cast<QComboBox *>(edit->parent()) || qobject_cast<QAbstractSpinBox *>(edit->parent())))
                continue;
            if ((text && text->isReadOnly()) || (table && table->editTriggers() == QAbstractItemView::NoEditTriggers))
                continue;
            if (widget->property("unused").toBool()) // in grey, where other tools have a field
                continue;
            if (!edit && !text && !table && !combo && !qobject_cast<QSpinBox *>(widget) && !qobject_cast<QSlider *>(widget) && !qobject_cast<QCheckBox *>(widget))
                continue;
            QStringList parts{page->about().id, widget->objectName().isEmpty() ? QStringLiteral("?%1").arg(QLatin1StringView(widget->metaObject()->className())) : widget->objectName(),
                              valueOf(widget)};
            for (int i = 0; combo && i < combo->count(); ++i)
                parts << combo->itemText(i);
            say("FIELD\t", parts.join(QLatin1Char('\t')));
        }
    }
}

// Answers the next question window: a name, or a file to save.
void answerNext(QObject *context, const QString &answer)
{
    auto *timer = new QTimer(context);
    QObject::connect(timer, &QTimer::timeout, context, [timer, answer] {
        auto *window = QApplication::activeModalWidget();
        if (auto *input = qobject_cast<QInputDialog *>(window)) {
            input->setTextValue(answer);
            input->accept();
        } else if (auto *files = qobject_cast<QFileDialog *>(window)) {
            say("proposed: ", files->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"))->text());
            files->setDirectory(QFileInfo(answer).absolutePath());
            files->findChild<QLineEdit *>()->setText(QFileInfo(answer).fileName());
            static_cast<QDialog *>(files)->accept(); // public there
        } else if (auto *question = qobject_cast<QMessageBox *>(window)) {
            say("asked: ", question->text() + QLatin1Char(' ') + question->informativeText().replace(QLatin1Char('\n'), QLatin1Char(' ')));
            for (auto *button : question->buttons())
                if (button->text().remove(QLatin1Char('&')) == answer)
                    button->click();
        } else {
            return;
        }
        timer->deleteLater();
    });
    timer->start(50);
}

struct Run
{
    QPointer<NetworkToolsWindow> tools;
    QJsonArray cases;
    qsizetype next = 0;
    QStringList dead; // servers that did not connect: not waited for again
    std::function<void()> done;
};

void runNext(const std::shared_ptr<Run> &run);

// Whether a line lies out of sight above or below: the table needs its bar.
bool needsBar(const QAbstractItemView *table)
{
    const auto *model = table->model();
    for (int row = model->rowCount() - 1; row >= 0; --row) {
        const QRect place = table->visualRect(model->index(row, 0));
        if (place.isValid() && (place.top() < 0 || place.bottom() > table->viewport()->height()))
            return true;
    }
    return false;
}

void report(const std::shared_ptr<Run> &run, const QJsonObject &one, const char *how)
{
    auto *tools = run->tools.data();
    auto *page = tools->page(one["tool"].toString());
    const auto text = page->report();
    const auto write = [&text] {
        for (const auto &line : text.split(QLatin1Char('\n')))
            say("| ", line);
    };
    // A long one beside the window, or this test's own writing counts as the
    // window standing still (growth-encode-quick, 2026-12-30).
    if (text.size() > 1'000'000) {
        QEventLoop written;
        const std::unique_ptr<QThread> writer(QThread::create(write));
        QObject::connect(writer.get(), &QThread::finished, &written, &QEventLoop::quit);
        writer->start();
        written.exec();
        writer->wait();
    } else {
        write();
    }
    say("status: ", page->status());
    say("problem: ", page->statusIsProblem() ? QStringLiteral("yes") : QStringLiteral("no"));
    say("note: ", tools->note());
    QStringList running;
    for (const auto *other : tools->findChildren<ToolPage *>())
        if (other->running())
            running << other->about().id;
    say("running: ", running.join(QStringLiteral(", ")));
    say("window: ", tools->isVisible() ? QStringLiteral("open") : QStringLiteral("closed"));
    tools->show();
    say("panel: ", tools->findChild<StatusPanel *>()->text());
    // In every table: its bars inside, all columns in sight, its menus outside it.
    for (const auto *box : page->findChildren<TableBox *>()) {
        const auto *table = box->findChild<QAbstractItemView *>();
        if (!box->isVisible())
            continue;
        // Asked in the moment the last line came: the bar at the side takes its
        // room only now. What counts is what stays (no. 138).
        if (const auto early = TableTest::faults(box); !early.isEmpty()) {
            say("while filling: ", early.join(QStringLiteral(", ")));
            QEventLoop settle;
            QTimer::singleShot(300, &settle, &QEventLoop::quit);
            settle.exec();
        }
        // The bar comes with the table's next layout, late in a slow build
        // (the memory check, no. 191). One that never comes is a fault.
        QElapsedTimer waited;
        waited.start();
        while (needsBar(table) && !table->verticalScrollBar()->isVisible() && waited.elapsed() < 2000) {
            QEventLoop turn;
            QTimer::singleShot(20, &turn, &QEventLoop::quit);
            turn.exec();
        }
        if (waited.elapsed() >= 20)
            say("while filling: ", QStringLiteral("the bar came after %1 ms").arg(waited.elapsed()));
        if (needsBar(table) && !table->verticalScrollBar()->isVisible())
            say("BAR MISSING: ", table->objectName());
        for (const auto &fault : TableTest::faults(box))
            say(qPrintable(fault + QStringLiteral(": ")), table->objectName());
        if (table->verticalScrollBar()->isVisible())
            say("bar: below the titles", {}); // else it is a fault above
        if (const QString chosen = PanelMenu::text(table, true); !chosen.isEmpty())
            say("selected: ", QString(chosen).replace(QLatin1Char('\n'), QStringLiteral(" / ")));
    }
    if (const auto *more = page->findChild<QPushButton *>(QStringLiteral("more")); more->isEnabled())
        say("more: ", QStringLiteral("%1, %2").arg(more->text().startsWith(QStringLiteral("Less")) ? QStringLiteral("open") : QStringLiteral("shut"), more->text().endsWith(QStringLiteral("•")) ? QStringLiteral("changed") : QStringLiteral("default")));
    say("works: ", page->fitness().works ? QStringLiteral("yes") : QStringLiteral("no"));
    if (one.contains(QStringLiteral("find"))) {
        const auto *list = tools->findChild<QListWidget *>();
        QStringList shown;
        for (int row = 0; row < list->count(); ++row)
            if (!list->item(row)->isHidden())
                shown << list->item(row)->text().trimmed();
        say("list: ", shown.join(QStringLiteral(", ")));
        say("chosen: ", list->currentItem()->text().trimmed());
        tools->findChild<QLineEdit *>(QStringLiteral("findTool"))->clear();
    }
    if (one["clipboard"].toBool())
        say("clipboard: ", QGuiApplication::clipboard()->text().replace(QLatin1Char('\n'), QLatin1Char(' ')));
    if (const auto picture = one["picture"].toString(); !picture.isEmpty())
        tools->grab().save(picture);
    say("ended: ", QString::fromLatin1(how));
    std::fflush(stdout);
    // "leave": it goes on while other tools are used; a later case looks.
    if (one["leave"].toBool()) {
        say("left running: ", page->running() ? QStringLiteral("yes") : QStringLiteral("no"));
        QTimer::singleShot(20, tools, [run] { runNext(run); });
        return;
    }
    if (page->running())
        page->stop();
    // Download and bandwidth end by their own button.
    if (auto *start = page->findChild<QPushButton *>(QStringLiteral("start")); start && start->text() == QStringLiteral("Stop"))
        start->click();
    QTimer::singleShot(20, tools, [run] { runNext(run); });
}

void watch(const std::shared_ptr<Run> &run, const QJsonObject &one)
{
    auto *tools = run->tools.data();
    auto *timer = new QTimer(tools);
    QElapsedTimer clock;
    clock.start();
    QObject::connect(timer, &QTimer::timeout, tools, [run, one, timer, clock, tools] {
        auto *page = tools->page(one["tool"].toString());
        const double seconds = double(clock.elapsed()) / 1000;
        const auto until = one["until"].toString();
        const auto after = one["stop_after"].toDouble();
        const char *how = nullptr;
        // Raw connection: this line is sent once it is connected, and once the
        // server has said what "send_after" names (else the two lines change
        // places on a slow computer).
        if (const auto line = one["send"].toString(); !line.isEmpty() && !timer->property("sent").toBool()
            && page->report().contains(one["send_after"].toString())
            && setField(tools, one["tool"].toString(), QStringLiteral("line"), line)) {
            timer->setProperty("sent", true);
            press(tools, one["tool"].toString(), QStringLiteral("send"));
        }
        // The status panel's button, once it is there.
        if (const auto action = one["then"].toString(); !action.isEmpty() && !timer->property("then").toBool()) {
            if (!press(tools, one["tool"].toString(), action)) {
                if (seconds <= one["seconds"].toDouble(30))
                    return;
            }
            timer->setProperty("then", true);
            return;
        }
        if (!until.isEmpty()) {
            if (page->report().contains(until) || page->status().contains(until))
                how = "until";
        } else if (after > 0) {
            // Not while the server is still asked what it has: the panel then
            // says only that (no. 244). Too long ends by the time limit below.
            if (seconds >= after && !tools->checking())
                how = "stopped";
        } else if (!page->running()) {
            how = "finished";
        }
        if (!how && seconds > one["seconds"].toDouble(30))
            how = "TIME LIMIT";
        if (!how)
            return;
        timer->stop();
        timer->deleteLater();
        report(run, one, how);
    });
    timer->start(30);
}

void fillAndPress(const std::shared_ptr<Run> &run, const QJsonObject &one)
{
    auto *tools = run->tools.data();
    const auto tool = one["tool"].toString();
    // In the order of the fields' list, where one decides what another offers.
    const auto fields = one["fields"].toArray();
    for (const auto &entry : fields) {
        const auto pair = entry.toArray();
        const auto value = pair.at(1).isBool() ? (pair.at(1).toBool() ? QStringLiteral("true") : QStringLiteral("false")) : pair.at(1).toVariant().toString();
        if (!setField(tools, tool, pair.at(0).toString(), value))
            say("FIELD NOT SET: ", pair.at(0).toString() + QLatin1Char('=') + value);
        else
            say("SET\t", QStringList{tool, pair.at(0).toString(), valueOf(tools->page(tool)->findChild<QWidget *>(pair.at(0).toString()))}.join(QLatin1Char('\t')));
    }
    if (one.contains(QStringLiteral("find")))
        tools->findChild<QLineEdit *>(QStringLiteral("findTool"))->setText(one["find"].toString());
    if (one.contains(QStringLiteral("answer")))
        answerNext(tools, one["answer"].toString());
    const auto buttons = one["press"].isArray() ? one["press"].toArray() : QJsonArray{QStringLiteral("start")};
    for (const auto &button : buttons)
        if (!press(tools, tool, button.toString()))
            say("NOT PRESSED: ", button.toString());
    // The main button once more at the very moment the request ends, when it
    // may still read "Stop": it must not send it again (no. 155).
    if (one["press_at_end"].toBool()) {
        auto *page = tools->page(tool);
        auto *start = page->findChild<QPushButton *>(QStringLiteral("start"));
        QObject::connect(page->findChild<HttpRequester *>(), &HttpRequester::finished, page, [page, start] {
            const QString read = start->text();
            start->click();
            say("pressed at the end: ", read + (page->running() ? QStringLiteral(", sent again") : QStringLiteral(", nothing sent")));
        }, Qt::SingleShotConnection);
    }
    if (one.contains(QStringLiteral("put")))
        QGuiApplication::clipboard()->setText(one["put"].toString());
    watch(run, one);
}

void runNext(const std::shared_ptr<Run> &run)
{
    if (!run->tools)
        return;
    if (run->next >= run->cases.size()) {
        run->done();
        return;
    }
    auto *tools = run->tools.data();
    const auto one = run->cases.at(run->next++).toObject();
    say("== ", one["name"].toString());
    std::fflush(stdout);
    const auto tool = one["tool"].toString();
    if (!tools->page(tool)) {
        say("NO SUCH TOOL: ", tool);
        runNext(run);
        return;
    }
    tools->showTool(tool);
    // The session may still be connecting, the server still be asked.
    const auto from = one["from"].toString();
    auto *timer = new QTimer(tools);
    QElapsedTimer clock;
    clock.start();
    QObject::connect(timer, &QTimer::timeout, tools, [run, one, from, timer, clock, tools] {
        const bool there = from.isEmpty() ? tools->runFrom({}) : tools->runFrom(from);
        const bool ready = there && !tools->checking();
        if (!ready && !run->dead.contains(from) && clock.elapsed() < 15000)
            return;
        timer->stop();
        timer->deleteLater();
        if (!ready) {
            run->dead << from;
            say("NOT CONNECTED: ", from);
            report(run, one, "not run");
            return;
        }
        fillAndPress(run, one);
    });
    timer->start(30);
}

}

void run(NetworkToolsWindow *tools, const QString &file, const std::function<void()> &done)
{
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly)) {
        say("NO CASES: ", file);
        done();
        return;
    }
    // The system's own window for saving (macOS, Windows) cannot be answered.
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    auto state = std::make_shared<Run>();
    state->tools = tools;
    QJsonParseError error;
    state->cases = QJsonDocument::fromJson(input.readAll(), &error).array();
    if (error.error != QJsonParseError::NoError)
        say("NO CASES: ", error.errorString());
    state->done = done;
    listFields(tools);
    runNext(state);
}

}
