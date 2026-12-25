// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// MainWindow: each tab's connection info (how it is protected) in the tab
// tooltip, a status bar indicator and the Connection Info window, as chosen
// in Preferences → Connections → Connection info.

#include "mainwindow_p.h"

#include "connectioninfo.h"
#include "filespage.h"
#include "splittab.h"
#include "statusindicators.h"

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QPushButton>
#include <QToolTip>
#include <QVBoxLayout>

ConnectionInfo MainWindow::connectionInfoOf(QWidget *page) const
{
    if (!page)
        page = m_sessionTabs->currentWidget();
    if (auto *terminal = activeTerminal(page))
        return terminal->connectionInfo();
    if (auto *screen = qobject_cast<RemoteScreenPage *>(page))
        return screen->connectionInfo();
    if (auto *files = qobject_cast<FilesPage *>(page))
        return files->connectionInfo();
    return {};
}

// Whether page's session (a split tab: its active pane's) is over or could
// not connect, and waits for Reconnect.
bool MainWindow::sessionEnded(QWidget *page) const
{
    if (!page)
        page = m_sessionTabs->currentWidget();
    if (auto *terminal = activeTerminal(page))
        return terminal->hasEnded();
    if (auto *screen = qobject_cast<RemoteScreenPage *>(page))
        return screen->hasEnded();
    if (auto *files = qobject_cast<FilesPage *>(page))
        return files->hasEnded();
    return false;
}

// Any tab or pane with a connectionInfoChanged() signal keeps the indicator
// current.
void MainWindow::watchConnectionInfo(QObject *page)
{
    if (page->metaObject()->indexOfSignal("connectionInfoChanged()") < 0)
        return;
    if (auto *files = qobject_cast<FilesPage *>(page); files && !files->property("opsremoteInfoWatched").toBool()) {
        files->setProperty("opsremoteInfoWatched", true);
        files->setConnectionInfoItem(m_connectionInfo.menuItem);
        connect(files, &FilesPage::connectionInfoRequested, this, [this, files] { showConnectionInfo(files); });
    }
    // Once per screen (a lambda cannot be a unique connection).
    if (auto *screen = qobject_cast<RemoteScreenPage *>(page);
        screen && !screen->property("opsremoteInfoWatched").toBool()) {
        screen->setProperty("opsremoteInfoWatched", true);
        connect(screen, &RemoteScreenPage::connectionInfoRequested, this,
                [this, screen] { showConnectionInfo(screen); });
    }
    connect(page, SIGNAL(connectionInfoChanged()), this, SLOT(updateConnectionIndicator()),
            Qt::UniqueConnection);
}

void MainWindow::setConnectionInfoPreferences(const ConnectionInfoPreferences &preferences)
{
    m_connectionInfo = preferences;
    saveConnectionInfoPreferences(preferences);
    if (m_connectionInfoAction)
        m_connectionInfoAction->setVisible(preferences.menuItem);
    RemoteScreenPage::setShowFullScreenLock(preferences.statusIndicator); // shown at the next full screen
    for (auto *files : findChildren<FilesPage *>())
        files->setConnectionInfoItem(preferences.menuItem);
    updateConnectionIndicator();
}

void MainWindow::updateConnectionIndicator()
{
    if (!m_connectionIndicator)
        return;
    m_connectionIndicator->setVisible(m_connectionInfo.statusIndicator && m_sessionTabs->count() > 0);
    if (!m_connectionIndicator->isVisible())
        return;
    const auto info = connectionInfoOf(m_sessionTabs->currentWidget());
    const bool ended = sessionEnded(nullptr);
    const auto label = connectionLabel(info, ended);
    m_connectionIndicator->setIcon(themedIcon(label.icon, QStyle::SP_MessageBoxInformation));
    // Greyed until the connection is up, and after it ended.
    m_connectionIndicator->setState(label.text, info.isKnown() && !ended);
    m_connectionIndicator->setTip(!info.isKnown() ? ended ? QStringLiteral("Not connected.")
                                                          : QStringLiteral("Not connected yet.")
                                  : ended ? QStringLiteral("Not connected any more. It was: %1\nClick for the details.")
                                                .arg(info.summary)
                                          : QStringLiteral("%1\nClick for the details.").arg(info.summary));
}

// The tab bar's tooltip: the tab's own text, then how it is protected.
bool MainWindow::showTabToolTip(QHelpEvent *event)
{
    auto *bar = m_sessionTabs->tabBar();
    const int index = bar->tabAt(event->pos());
    if (index < 0 || !m_connectionInfo.tabToolTip)
        return false;
    QString text = m_sessionTabs->tabToolTip(index);
    const auto info = connectionInfoOf(m_sessionTabs->widget(index));
    if (info.isKnown())
        text += (text.isEmpty() ? QString() : QStringLiteral("\n")) + info.summary;
    if (text.isEmpty())
        return false;
    QToolTip::showText(event->globalPos(), text, bar, bar->tabRect(index));
    return true;
}

void MainWindow::showConnectionInfo(QWidget *page)
{
    if (!page)
        page = m_sessionTabs->currentWidget();
    if (!page)
        return;
    const int index = m_sessionTabs->indexOf(page);
    // A remote screen in full screen has left the tab bar: its host.
    auto *screen = qobject_cast<RemoteScreenPage *>(page);
    const QString name = index >= 0 ? m_sessionTabs->tabText(index).remove(QLatin1Char('&'))
                         : screen   ? screen->host()
                                    : QStringLiteral("Tab");
    const auto info = connectionInfoOf(page);
    // Over a remote screen in full screen too (its own window).
    QDialog dialog(page->window());
    dialog.setWindowTitle(QStringLiteral("Connection Info: %1").arg(name));
    auto *layout = new QVBoxLayout(&dialog);
    // Plain text: banners and certificate fields come from the server, and
    // Qt would otherwise read them as rich text (S9).
    auto *summary = new QLabel(info.isKnown() ? info.summary : QStringLiteral("Not connected yet."));
    summary->setTextFormat(Qt::PlainText);
    QFont bold = summary->font();
    bold.setBold(true);
    summary->setFont(bold);
    layout->addWidget(summary);
    auto *form = new QFormLayout;
    QStringList lines{summary->text()};
    for (const auto &[label, value] : info.details) {
        auto *field = new QLabel(value);
        field->setTextFormat(Qt::PlainText);
        auto *name = new QLabel(label);
        name->setTextFormat(Qt::PlainText);
        field->setTextInteractionFlags(Qt::TextSelectableByMouse);
        field->setWordWrap(true);
        form->addRow(name, field);
        lines.append(QStringLiteral("%1: %2").arg(label, value));
    }
    layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *copy = buttons->addButton(QStringLiteral("Copy"), QDialogButtonBox::ActionRole);
    connect(copy, &QPushButton::clicked, &dialog,
            [lines] { QApplication::clipboard()->setText(lines.join(QLatin1Char('\n'))); });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.setMinimumWidth(420);
    dialog.exec();
}
