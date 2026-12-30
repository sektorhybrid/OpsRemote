// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QList>
#include <QString>
#include <QWidget>

class MainWindow;
class QLineEdit;
class QStackedWidget;
class SettingsCard;
class SettingsNavigation;
class SettingsPage;

// Settings window in the style of Windows 11: pages listed on the left with a
// search box, each page made of cards of setting rows. Changes apply
// immediately; there is no OK or Cancel.
class PreferencesWindow final : public QWidget
{
    Q_OBJECT

public:
    explicit PreferencesWindow(MainWindow *mainWindow);

    // Shows the window at a category or page id ("appearance", "rdp",
    // "about"), or keeps the current page when id is empty.
    // targets: titles of rows or cards on that page to scroll to and mark
    // for a moment (a link row's destination).
    void showPage(const QString &id, const QStringList &targets = {});

protected:
    void changeEvent(QEvent *event) override;

private:
    void addLinkRow(SettingsCard *card, const QString &title, const QString &description,
                    const QString &where, const QString &pageId, const QString &keywords,
                    const QStringList &targets = {});
    void markTargets(QWidget *page, const QStringList &targets);
    // The pages added after a category belong to it.
    void addCategory(const QString &id, const QString &title);
    SettingsPage *addPage(const QString &id, const QString &title);
    void buildAppearancePage();
    void buildTerminalPage();
    void buildTabActivityCard(SettingsPage *page);
    void buildLocalShellPage();
    void buildStartupPage();
    void buildMouseClipboardPage();
    void buildShortcutsPage();
    void buildSshPage();
    void buildAutomationPage();
    void buildScriptsPage();
    void buildKeysPage();
    void buildKerberosPage();
    void buildDockerPage();
    void buildKubernetesPage();
    void buildWslPage();
    void buildRdpPage();
    void buildVncPage();
    void buildFtpPage();
    void buildRunCommandPage();
    void buildNetworkToolsPage();
    void buildLimitsPage();
    void buildHttpRequestPage();
    void buildTelnetPage();
    void buildRshPage();
    void buildXdmcpPage();
    void buildProxyPage();
    SettingsPage *buildLooksPage();
    void buildPages();
    // The list at the left as wide as its longest name.
    void fitNavigation();
    // Builds every page again (after a look changed many settings at once).
    void rebuild();
    void buildSftpPage();
    void buildSecurityPage();
    void buildLoggingPage();
    void buildConnectionInfoPage();
    void buildSnippetsPage();
    void buildHighlightsPage();
    void buildPresentationPage();
    void buildEffectsPage();
    void buildSessionListPage();
    void buildDataPage();
    void buildAboutPage();
    void filter(const QString &text);
    void applyStyleSheet();

    MainWindow *m_mainWindow = nullptr;
    QLineEdit *m_search = nullptr;
    SettingsNavigation *m_navigation = nullptr;
    QStackedWidget *m_pages = nullptr;
    struct Category
    {
        QString id;
        int firstPage = 0;
    };
    QList<Category> m_categories;
    QList<SettingsPage *> m_settingsPages;
    bool m_applyingStyle = false;
};
