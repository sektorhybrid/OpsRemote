// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "passwordstest.h"

#include "appdirs.h"
#include "mainwindow.h"
#include "mainwindow_p.h"
#include "panelmenu.h"
#include "passworddialogs.h"
#include "passwordspanel.h"
#include "statusindicators.h"
#include "visualrules.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QProxyStyle>
#include <QPushButton>
#include <QRadioButton>
#include <QStackedWidget>
#include <QTimer>
#include <QTreeWidget>

#include <cstdio>

namespace {

QMap<QString, QString> &memory()
{
    static QMap<QString, QString> entries;
    return entries;
}

const QString &master()
{
    static const QString text = QStringLiteral("Made-up-master-1");
    return text;
}

void check(bool good, const QString &what, const QString &got = {})
{
    std::printf("%s: %s%s\n", good ? "ok" : "FAULT", qPrintable(what), good || got.isEmpty() ? "" : qPrintable(QStringLiteral(" (got: ") + got + QLatin1Char(')')));
    std::fflush(stdout);
}

void wait(int milliseconds)
{
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

// Does something with the next dialog that opens, while open() waits in it.
template<typename Dialog>
bool answer(const std::function<void()> &open, const std::function<void(Dialog *)> &use)
{
    bool used = false;
    QTimer look;
    QElapsedTimer clock;
    clock.start();
    QObject::connect(&look, &QTimer::timeout, [&] {
        auto *dialog = qobject_cast<Dialog *>(QApplication::activeModalWidget());
        if (dialog && !used) {
            used = true;
            use(dialog);
        } else if (!dialog && clock.elapsed() > 10000) {
            look.stop();
        }
    });
    look.start(60);
    open();
    while (!used && clock.elapsed() < 5000)
        wait(50);
    wait(50);
    return used;
}

void press(QMessageBox *box, const QString &text)
{
    for (auto *button : box->buttons())
        if (button->text().remove(QLatin1Char('&')) == text) {
            button->click();
            return;
        }
    check(false, QStringLiteral("a button %1").arg(text), box->text());
    box->reject();
}

class Page
{
public:
    explicit Page(PasswordsPanel *panel, const QString &folder) : panel(panel), tree(panel->findChild<QTreeWidget *>()), m_folder(folder) {}

    void picture(const QString &name, QWidget *of = nullptr) const
    {
        wait(80);
        auto *window = of ? of : panel->window();
        const QImage image = window->grab().toImage();
        image.save(QDir(m_folder).filePath(name + QStringLiteral(".png")));
        // The rules of CI 59, which sees this page only locked.
        if (VisualRules::wanted())
            VisualRules::inspect(window, name, image, name + QStringLiteral(".png"));
    }
    QTreeWidgetItem *line(const QString &name) const
    {
        for (int row = 0; row < tree->topLevelItemCount(); ++row)
            if (tree->topLevelItem(row)->text(0) == name)
                return tree->topLevelItem(row);
        return nullptr;
    }
    QTreeWidgetItem *line(const QString &name, const QString &place) const
    {
        auto *item = line(name);
        for (int i = 0; item && i < item->childCount(); ++i)
            if (item->child(i)->text(3) == place)
                return item->child(i);
        return nullptr;
    }
    // Which: from the right, the bin is 0.
    void icon(QTreeWidgetItem *item, int which) const
    {
        if (!item)
            return check(false, QStringLiteral("a line to click"));
        if (item->parent())
            item->parent()->setExpanded(true);
        tree->scrollToItem(item);
        const QRect cell = tree->visualItemRect(item);
        const QRect last = tree->visualRect(tree->model()->index(0, 4));
        const QPointF at(last.right() - 2 - which * 18 - 9, cell.center().y());
        auto *view = tree->viewport();
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, at, view->mapToGlobal(at), Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(view, &event);
        }
    }
    QPushButton *button(const QString &text) const
    {
        for (auto *one : panel->findChildren<QPushButton *>())
            if (one->text() == text)
                return one;
        return nullptr;
    }
    QString below() const
    {
        for (auto *label : panel->findChildren<QLabel *>())
            if (label->inherits("StatusLine"))
                return label->text();
        return {};
    }

    PasswordsPanel *panel;
    QTreeWidget *tree;

private:
    QString m_folder;
};

constexpr int Bin = 0, Pencil = 1, CopyTo = 2, Copy = 3, Eye = 4;

void use(MainWindow *window, const QString &folder)
{
    QDir().mkpath(folder);
    // What draws the windows: a theme that is not there is another look.
    std::printf("look:");
    for (const QStyle *style = QApplication::style(); style; style = qobject_cast<const QProxyStyle *>(style) ? static_cast<const QProxyStyle *>(style)->baseStyle() : nullptr)
        std::printf(" %s", style->metaObject()->className());
    std::printf("\n");
    auto &vault = window->vault();
    QString error;
    vault.setWantedStrength(VaultStrength::Standard);
    window->showPreferences(QStringLiteral("passwords"));
    wait(600);
    auto *panel = QApplication::activeWindow() ? QApplication::activeWindow()->findChild<PasswordsPanel *>() : nullptr;
    if (!panel)
        for (auto *top : QApplication::topLevelWidgets())
            if (top->isVisible() && !panel)
                panel = top->findChild<PasswordsPanel *>();
    if (!panel)
        return check(false, QStringLiteral("the page of the passwords"));
    const Page page(panel, folder);
    check(page.button(QStringLiteral("Create Vault…")) != nullptr, QStringLiteral("without a vault the page offers to create one"));
    page.picture(QStringLiteral("1-no-vault"));

    check(vault.initialize(master(), &error), QStringLiteral("a vault"), error);
    const auto known = window->passwordSources().known();
    const auto key = [&known](const QString &name) {
        for (const auto &one : known)
            if (one.name == name)
                return one.key;
        check(false, QStringLiteral("%1 is known").arg(name));
        return QString();
    };
    const QString db1 = key(QStringLiteral("db-01")), db2 = key(QStringLiteral("db-02")), web1 = key(QStringLiteral("web-01")), windows = key(QStringLiteral("Windows 11")), proxy = key(QStringLiteral("proxy.example:3128")),
                  gateway = key(QStringLiteral("gateway")), production = key(QStringLiteral("production")), idKey = key(QStringLiteral("id_ed25519"));
    const QMap<QString, QString> kept{{db1, QStringLiteral("Quiet-Harbor-7")}, {db2, QStringLiteral("River7stone")}, {web1, QStringLiteral("Blue-Kettle-41")}, {windows, QStringLiteral("Maple.Train.88")},
                                      {gateway, QStringLiteral("=Lamp!Forest9")}, {production, QStringLiteral("apiVersion: v1\nkind: Config\n")}, {idKey, QStringLiteral("Orange-Cloud-5")}, {QStringLiteral("gone-session"), QStringLiteral("Old-Stone-3")}};
    for (auto at = kept.cbegin(); at != kept.cend(); ++at)
        vault.setVaultPassword(at.key(), at.value());
    memory() = {{db2, QStringLiteral("Lamp-Forest-9")}, {web1, kept[web1]}, {windows, QStringLiteral("Other.Train.12")}, {gateway, QStringLiteral("tunnel-two")}, {proxy, QStringLiteral("Green-Paper-2")}};

    // ---- The master password, though the vault is open ----
    wait(700);
    panel->hide();
    panel->show();
    auto *unlock = page.button(QStringLiteral("Unlock…"));
    check(unlock && vault.isUnlocked() && !panel->isOpen(), QStringLiteral("the page is locked though the vault is open"));
    page.picture(QStringLiteral("2-locked"));
    if (!unlock)
        return;
    int asked = 0;
    QTimer typing;
    QObject::connect(&typing, &QTimer::timeout, [&] {
        if (auto *question = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
            question->setTextValue(++asked == 1 ? QStringLiteral("wrong") : master());
            question->accept();
        }
    });
    typing.start(100);
    unlock->click();
    typing.stop();
    check(asked == 2 && panel->isOpen(), QStringLiteral("a wrong master password is asked again, the right one opens"), QString::number(asked));
    check(vault.isUnlocked() && vault.vaultPassword(db2) == kept[db2], QStringLiteral("the vault stayed open for the sessions meanwhile"));
    if (!panel->isOpen())
        return;
    page.picture(QStringLiteral("3-list"));

    // ---- The list ----
    const auto *two = page.line(QStringLiteral("db-02"));
    check(two && two->text(3) == QStringLiteral("2 places") && two->childCount() == 2, QStringLiteral("a name with its places"));
    check(two && two->isExpanded() && !page.line(QStringLiteral("web-01"))->isExpanded(), QStringLiteral("those that differ are open, the others closed"));
    check(page.line(QStringLiteral("web-02")) && page.line(QStringLiteral("web-02"))->text(3) == QString(QChar(0x2013)), QStringLiteral("a name without a password stays"));
    check(!page.line(QStringLiteral("serial line")), QStringLiteral("what takes no password is not listed"));
    int deleted = 0;
    for (int row = 0; row < page.tree->topLevelItemCount(); ++row)
        deleted += page.tree->topLevelItem(row)->text(0) == QStringLiteral("unknown server") ? 1 : 0;
    check(deleted == 1, QStringLiteral("the password of a deleted session is listed"), QString::number(deleted));
    check(page.below() == QStringLiteral("Make the places the same: 3 names differ, 4 are missing somewhere."), QStringLiteral("what differs and what is missing"), page.below());

    // ---- One password ----
    page.icon(page.line(QStringLiteral("db-02"), QStringLiteral("System")), Eye);
    page.icon(page.line(QStringLiteral("db-01"), QStringLiteral("Vault")), Copy);
    wait(50);
    page.line(QStringLiteral("web-01"))->setExpanded(true);
    page.picture(QStringLiteral("4-one-shown"));
    check(QApplication::clipboard()->text() == kept[db1], QStringLiteral("a password is copied"));
    const auto exported = PanelMenu::rows(page.tree, false, true);
    bool masked = true, secret = false;
    for (const auto &row : exported.mid(1)) {
        masked = masked && (row.value(4) == QStringLiteral("********") || row.value(4) == QString(QChar(0x2013)));
        for (const auto &cell : row)
            for (const auto &password : kept.values() + memory().values())
                secret = secret || cell.contains(password);
    }
    check(masked && !secret && exported.size() > 5, QStringLiteral("the list's own export has ******** also with one shown"));

    // ---- The two choices for lists with levels, as the user makes them ----
    page.line(QStringLiteral("web-01"))->setExpanded(false);
    auto *handle = panel->findChild<PanelMenu *>();
    // The entry pressed in the menu of the table; false when it cannot be.
    const auto choose = [handle](const QString &entry) {
        handle->click();
        auto *menu = handle->findChildren<QMenu *>(Qt::FindDirectChildrenOnly).constLast();
        QAction *chosen = nullptr;
        for (auto *action : menu->actions())
            if (action->text() == entry && action->isEnabled())
                chosen = action;
        menu->close();
        if (chosen)
            chosen->trigger();
        return chosen != nullptr;
    };
    // What Copy All gives: all lines, those without a name, those of web-01.
    struct Copied { int lines = 0, unnamed = 0, web = 0; };
    const auto copied = [&choose] {
        Copied counted;
        QApplication::clipboard()->clear();
        choose(QStringLiteral("Copy All"));
        for (const auto &line : QApplication::clipboard()->text().split(QLatin1Char('\n')).mid(1)) {
            ++counted.lines;
            counted.unnamed += line.startsWith(QLatin1Char('\t')) ? 1 : 0;
            counted.web += line.startsWith(QStringLiteral("web-01\t")) ? 1 : 0;
        }
        return counted;
    };
    const auto counts = [](const Copied &one) { return QStringLiteral("%1 lines, %2 unnamed, %3 of web-01").arg(one.lines).arg(one.unnamed).arg(one.web); };
    const QString collapsedEntry = QStringLiteral("Include Collapsed Rows"), repeatEntry = QStringLiteral("Repeat Names on Every Row");
    const auto before = PanelMenu::Levels::load();
    if (!before.collapsed)
        choose(collapsedEntry);
    if (before.repeat)
        choose(repeatEntry);
    const Copied all = copied();
    check(choose(collapsedEntry) && !PanelMenu::Levels::load().collapsed, QStringLiteral("\"Include Collapsed Rows\" is switched off in the menu and kept"));
    const Copied visible = copied();
    check(visible.lines < all.lines && visible.lines > 5 && visible.web == 1, QStringLiteral("then only what is seen is copied"), counts(all) + QStringLiteral("; ") + counts(visible));
    choose(collapsedEntry);
    check(choose(repeatEntry) && PanelMenu::Levels::load().repeat, QStringLiteral("\"Repeat Names on Every Row\" is switched on in the menu and kept"));
    const Copied repeated = copied();
    check(all.unnamed > 0 && repeated.unnamed == 0 && repeated.web == page.line(QStringLiteral("web-01"))->childCount(),
          QStringLiteral("then every copied line has its name"), counts(all) + QStringLiteral("; ") + counts(repeated));
    PanelMenu::Levels::save(before);
    page.line(QStringLiteral("web-01"))->setExpanded(true);

    page.icon(page.line(QStringLiteral("db-01"), QStringLiteral("Vault")), CopyTo);
    wait(80);
    check(memory().value(db1) == kept[db1], QStringLiteral("copied to the other place"));
    check(answer<QMessageBox>([&] { page.icon(page.line(QStringLiteral("db-02"), QStringLiteral("Vault")), CopyTo); }, [](QMessageBox *box) { press(box, QStringLiteral("Cancel")); }),
          QStringLiteral("asks before one is replaced"));
    check(memory().value(db2) != kept[db2], QStringLiteral("Cancel replaces nothing"));
    check(answer<EditPasswordDialog>([&] { page.icon(page.line(QStringLiteral("web-02")), Bin); },
                                     [](EditPasswordDialog *dialog) {
                                         dialog->findChild<QLineEdit *>()->setText(QStringLiteral("New-Window-6"));
                                         dialog->accept();
                                     })
              && vault.vaultPassword(key(QStringLiteral("web-02"))) == QStringLiteral("New-Window-6"),
          QStringLiteral("a password is set where there was none"));
    check(answer<QMessageBox>([&] { page.icon(page.line(QStringLiteral("web-02"), QStringLiteral("Vault")), Bin); }, [](QMessageBox *box) { press(box, QStringLiteral("Delete")); })
              && vault.vaultPassword(key(QStringLiteral("web-02"))).isEmpty() && page.line(QStringLiteral("web-02")),
          QStringLiteral("a password is deleted, its name stays"));
    check(answer<EditPasswordDialog>([&] { page.icon(page.line(QStringLiteral("web-01"), QStringLiteral("System")), Pencil); }, [](EditPasswordDialog *dialog) { dialog->reject(); }),
          QStringLiteral("the pencil asks for a new password"));

    // ---- Merge ----
    check(answer<MergePasswordsDialog>([&] { page.button(QStringLiteral("Merge Different…"))->click(); },
                                       [&](MergePasswordsDialog *dialog) {
                                           const auto choose = [dialog](const QString &what) {
                                               wait(50); // the next name's own choices
                                               for (auto *one : dialog->findChildren<QRadioButton *>())
                                                   if (one->text() == what && one->isVisible())
                                                       one->click();
                                           };
                                           const auto next = [dialog] {
                                               for (auto *one : dialog->findChildren<QPushButton *>())
                                                   if (one->isDefault())
                                                       return one;
                                               return static_cast<QPushButton *>(nullptr);
                                           };
                                           check(!next()->isEnabled(), QStringLiteral("Next waits for a choice"));
                                           page.picture(QStringLiteral("5-merge-first"), dialog);
                                           choose(QStringLiteral("Vault"));
                                           page.picture(QStringLiteral("6-merge-chosen"), dialog);
                                           next()->click(); // gateway
                                           choose(QStringLiteral("System"));
                                           page.picture(QStringLiteral("7-merge-second"), dialog);
                                           next()->click(); // Windows 11
                                           choose(QStringLiteral("Leave as they are"));
                                           next()->click();
                                           wait(50);
                                           check(memory().value(db2) != kept[db2] && vault.vaultPassword(gateway) == kept[gateway], QStringLiteral("nothing has changed before the last step"));
                                           check(next()->text() == QStringLiteral("Merge 2 Passwords"), QStringLiteral("how many are merged"), next()->text());
                                           page.picture(QStringLiteral("8-merge-last"), dialog);
                                           next()->click();
                                       }),
          QStringLiteral("the window that merges"));
    check(memory().value(db2) == kept[db2] && vault.vaultPassword(gateway) == QStringLiteral("tunnel-two"), QStringLiteral("each keeps the password chosen"));
    check(vault.vaultPassword(windows) == kept[windows] && memory().value(windows) != kept[windows], QStringLiteral("the one left alone still differs"));

    // ---- Copy the missing ones ----
    check(answer<CopyMissingDialog>([&] { page.button(QStringLiteral("Copy Missing…"))->click(); },
                                    [&](CopyMissingDialog *dialog) {
                                        page.picture(QStringLiteral("9-missing"), dialog);
                                        auto *list = dialog->findChild<QTreeWidget *>();
                                        check(list->topLevelItemCount() == 3, QStringLiteral("three are missing somewhere"), QString::number(list->topLevelItemCount()));
                                        dialog->findChildren<QComboBox *>().value(1)->setCurrentIndex(2);
                                        for (int row = 0; row < list->topLevelItemCount(); ++row)
                                            if (list->topLevelItem(row)->text(0) == QStringLiteral("production"))
                                                list->topLevelItem(row)->setCheckState(0, Qt::Unchecked);
                                        page.picture(QStringLiteral("10-missing-one-way"), dialog);
                                        dialog->accept();
                                    }),
          QStringLiteral("the window that copies what is missing"));
    check(memory().value(idKey) == kept[idKey] && !memory().contains(production) && vault.vaultPassword(proxy).isEmpty() && !memory().contains(QStringLiteral("gone-session")),
          QStringLiteral("only what is ticked, only that way, nothing of a deleted session"));

    // ---- All of them ----
    page.button(QStringLiteral("Show All"))->click();
    page.picture(QStringLiteral("11-all-shown"));
    check(page.button(QStringLiteral("Hide All")) != nullptr, QStringLiteral("Show All becomes Hide All"));
    const QString file = QDir(folder).filePath(QStringLiteral("exported.csv"));
    QFile::remove(file);
    auto *exports = page.button(QStringLiteral("Export All"))->menu();
    check(answer<QFileDialog>([&] { exports->actions().constFirst()->trigger(); },
                              [&](QFileDialog *files) {
                                  files->setDirectory(folder);
                                  files->findChild<QLineEdit *>()->setText(QStringLiteral("exported.csv"));
                                  static_cast<QDialog *>(files)->accept();
                              }),
          QStringLiteral("a file is asked for"));
    QFile written(file);
    const bool readable = written.open(QIODevice::ReadOnly);
    const QString content = QString::fromUtf8(written.readAll());
    check(readable && content.contains(kept[db2]) && content.contains(QStringLiteral("db-02,SSH,postgres,System,River7stone")), QStringLiteral("Export All with passwords has them"));
    written.close();
    const QString who = ownerOnlyReport(file); // 600, or on Windows a list with this user alone
    check(who == QStringLiteral("600") || who == QStringLiteral("protected 1, others 0"), QStringLiteral("the file is for this user only"), who);
    QFile::remove(file);

    // ---- Locking ----
    check(answer<CopyMissingDialog>([&] { page.button(QStringLiteral("Copy Missing…"))->click(); }, [&](CopyMissingDialog *) { vault.lock(); }) && !panel->isOpen(),
          QStringLiteral("the page locks with the vault, and its window closes"));
    wait(700);
    check(!memory().contains(production), QStringLiteral("a window closed by locking changes nothing"));
    check(page.tree->topLevelItemCount() == 0, QStringLiteral("no names are left in the locked page"));
    typing.start(100);
    page.button(QStringLiteral("Unlock…"))->click();
    typing.stop();
    check(panel->isOpen() && vault.isUnlocked(), QStringLiteral("it opens the vault too"));
    panel->window()->close();
    wait(100);
    check(!panel->isOpen() && vault.isUnlocked(), QStringLiteral("closing Preferences locks the page, not the vault"));

    // ---- A deleted session (no. 218) ----
    auto *tree = window->findChild<QTreeWidget *>(QStringLiteral("sessionTree"));
    QAction *remove = nullptr;
    for (auto *action : window->findChildren<QAction *>())
        if (action->text() == QStringLiteral("Delete…"))
            remove = action;
    check(tree && remove, QStringLiteral("the session list and its Delete"));
    if (!tree || !remove)
        return;
    for (const auto *name : {"db-02", "web-02"}) {
        const auto found = tree->findItems(QLatin1String(name), Qt::MatchStartsWith | Qt::MatchRecursive);
        check(!found.isEmpty(), QStringLiteral("%1 in the session list").arg(QLatin1String(name)));
        if (found.isEmpty())
            return;
        tree->setCurrentItem(found.first());
        check(answer<QMessageBox>([&] { remove->trigger(); }, [](QMessageBox *question) {
                  check(!question->text().contains(QStringLiteral("password")) && question->informativeText().isEmpty(), QStringLiteral("deleting a session says nothing of passwords"), question->informativeText());
                  press(question, QStringLiteral("Delete Session"));
              }),
              QStringLiteral("a session is deleted"));
    }
    const auto gone = window->passwordSources().describe(db2);
    check(gone.deleted && gone.name == QStringLiteral("db-02, 10.0.0.22") && gone.user == QStringLiteral("postgres"), QStringLiteral("a deleted session keeps its server's name"), gone.name);
    check(vault.vaultPassword(db2) == kept[db2], QStringLiteral("its password stays"));
    QFile names(mainwindow_p::stateFilePath(QStringLiteral("deleted-sessions.yaml")));
    const QString list = names.open(QIODevice::ReadOnly) ? QString::fromUtf8(names.readAll()) : QString();
    check(list.contains(QStringLiteral("db-02")) && !list.contains(QStringLiteral("web-02")) && !list.contains(kept[db2]), QStringLiteral("only names, and only of those with a password"), list);
    typing.start(100);
    window->showPreferences(QStringLiteral("passwords"));
    wait(700);
    auto *again = window->findChild<PasswordsPanel *>();
    for (auto *top : QApplication::topLevelWidgets())
        if (auto *one = top->isVisible() ? top->findChild<PasswordsPanel *>() : nullptr)
            again = one;
    check(again != nullptr, QStringLiteral("the page opens again"));
    if (!again)
        return;
    const Page after(again, folder);
    if (auto *open = after.button(QStringLiteral("Unlock…")); open && !again->isOpen())
        open->click();
    typing.stop();
    after.tree->scrollToBottom();
    after.picture(QStringLiteral("12-deleted"));
    check(after.line(QStringLiteral("db-02, 10.0.0.22")) && after.line(QStringLiteral("unknown server")), QStringLiteral("deleted sessions are listed with their server"));
    const auto *grey = after.line(QStringLiteral("db-02, 10.0.0.22"));
    check(grey && grey->toolTip(0).contains(QStringLiteral("From a deleted session")) && grey->foreground(0) != after.line(QStringLiteral("db-01"))->foreground(0), QStringLiteral("in grey, and the reason on hover"));
    again->window()->close();

    // ---- The session made again (no. 220) ----
    QAction *create = nullptr;
    for (auto *action : window->findChildren<QAction *>())
        if (action->text() == QStringLiteral("New Session…"))
            create = action;
    check(create != nullptr, QStringLiteral("New Session…"));
    if (!create)
        return;
    const auto make = [&](const QString &name, const QString &user, const QString &port) {
        check(answer<QDialog>([&] { create->trigger(); }, [&](QDialog *dialog) {
                  for (auto *box : dialog->findChildren<QComboBox *>())
                      if (box->findText(QStringLiteral("SSH")) >= 0 && box->findText(QStringLiteral("Telnet")) >= 0)
                          box->setCurrentText(QStringLiteral("SSH"));
                  auto *form = qobject_cast<QFormLayout *>(dialog->layout());
                  const auto field = [&](const QString &title) {
                      for (int row = 0; form && row < form->rowCount(); ++row) {
                          auto *label = form->itemAt(row, QFormLayout::LabelRole);
                          if (auto *text = label ? qobject_cast<QLabel *>(label->widget()) : nullptr; text && text->text() == title)
                              return qobject_cast<QLineEdit *>(form->itemAt(row, QFormLayout::FieldRole)->widget());
                      }
                      return static_cast<QLineEdit *>(nullptr);
                  };
                  auto *nameField = field(QStringLiteral("Name:")), *host = field(QStringLiteral("Host:")), *userField = field(QStringLiteral("Username:")), *portField = field(QStringLiteral("Port:"));
                  check(nameField && host && userField && portField, QStringLiteral("the fields of a new session"));
                  if (!nameField || !host || !userField || !portField)
                      return dialog->reject();
                  nameField->setText(name);
                  host->setText(QStringLiteral("10.0.0.22"));
                  userField->setText(user);
                  portField->setText(port);
                  dialog->accept();
              }),
              QStringLiteral("a new session: %1").arg(name));
        for (const auto &one : window->passwordSources().known())
            if (one.name == name)
                return one.key;
        return QString();
    };
    const QString other = make(QStringLiteral("other user"), QStringLiteral("root"), QString());
    check(!other.isEmpty() && other != db2 && vault.vaultPassword(other).isEmpty(), QStringLiteral("another user of the same server does not get the password"));
    const QString elsewhere = make(QStringLiteral("other port"), QStringLiteral("postgres"), QStringLiteral("2222"));
    check(!elsewhere.isEmpty() && elsewhere != db2, QStringLiteral("nor does another port"));
    vault.lock(); // it is not asked for: the password is not moved
    const QString same = make(QStringLiteral("db-02 again"), QStringLiteral("postgres"), QStringLiteral("22"));
    check(same == db2, QStringLiteral("made again, with a new name: it has the password of before"), same);
    const QString second = make(QStringLiteral("db-02 twice"), QStringLiteral("postgres"), QString());
    check(!second.isEmpty() && second != db2, QStringLiteral("only the first one takes it"));
    const auto told = [window] {
        int times = 0;
        for (const auto *log : window->findChildren<MessageLog *>())
            for (const auto &entry : log->entries())
                times += entry.text.contains(QStringLiteral("is used again"));
        return times;
    };
    check(told() == 1, QStringLiteral("a message says so, once"), QString::number(told()));
    // One that never had a password, deleted while the vault is closed.
    if (const auto found = tree->findItems(QStringLiteral("other user"), Qt::MatchStartsWith | Qt::MatchRecursive); !found.isEmpty())
        tree->setCurrentItem(found.first());
    check(answer<QMessageBox>([&] { remove->trigger(); }, [](QMessageBox *question) { press(question, QStringLiteral("Delete Session")); }) && window->passwordSources().describe(other).deleted,
          QStringLiteral("one without a password is deleted"));
    make(QStringLiteral("other again"), QStringLiteral("root"), QString());
    check(told() == 1, QStringLiteral("made again, nothing is said of a password it never had"), QString::number(told()));
    QString why;
    check(vault.unlock(master(), &why) && vault.passwordForSession(same) == kept[db2], QStringLiteral("and it is the same password"), why);
}

}

std::optional<PasswordPlace> PasswordsTest::memoryStore()
{
    if (!qEnvironmentVariableIsSet("OPSREMOTE_TEST_PASSWORDS"))
        return std::nullopt;
    return PasswordPlace{QStringLiteral("System"), QStringLiteral("the system store"), true,
                         [](QString *) { return memory().keys(); },
                         [](const QString &key, QString *) { return memory().value(key); },
                         [](const QString &key, const QString &password, QString *) {
                             memory()[key] = password;
                             return true;
                         },
                         [](const QString &key, QString *) {
                             memory().remove(key);
                             return true;
                         }};
}

void PasswordsTest::run(MainWindow *window, const QString &folder)
{
    // The system's own window for saving (macOS, Windows) cannot be answered.
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    use(window, folder);
    std::printf("end\n");
    std::fflush(stdout);
    qApp->quit();
}
