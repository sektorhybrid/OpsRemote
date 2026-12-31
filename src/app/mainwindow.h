// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "listarrow.h"
#include "transfers.h"
#include "panedrag.h"

#include "looks.h"
#include "hoststatus.h"
#include "session.h"
#include "sessionimport.h"
#include "credentialvault.h"
#include "terminalappearance.h"
#include "clipboard.h"
#include "connectioninfo.h"
#include "preferences.h"
#include "runcommand.h"
#include "sshsession.h"
#include "tunnels.h"
#include "seethrough.h"

#include <QMainWindow>
#include <functional>
#include <QHash>
#include <QColor>
#include <QPalette>
#include <QPointer>
#include <QSet>
#include <QStyle>
#include <QFont>
#include <QElapsedTimer>

class QAction;
class QMenu;
class RemoteScreenPage;
class SplitTab;
class JumpHostEditor;
class PortForwardListEditor;
class ProxyEditor;
class TunnelsWindow;
class NetworkToolsWindow;
class SerialOptionsEditor;
class SshOptionsEditor;
class VncOptionsEditor;
class FtpOptionsEditor;
struct FtpOptions;
struct VncOptions;
struct PasswordSources;
class PreferencesWindow;
class QTreeWidget;
class AutomationEditor;
class ScriptsWindow;
class TerminalPage;
class CommandsPanel;
class ScriptsPanel;
class LocalSessionEditor;
class LocalServersWindow;
class QDialog;
class QDialogButtonBox;
class WakeOnLanEditor;
class QTimer;
class QToolButton;
class MessageLog;
class TabPrompt;
class SftpPanel;
class QTreeWidgetItem;
class QTabWidget;
class QStackedWidget;
class QLabel;
class QHBoxLayout;
class QLineEdit;
class QComboBox;
class QFormLayout;
class QActionGroup;
class QCloseEvent;
namespace YAML { class Node; }

// See mainwindow.cpp.
QByteArray settingsSnapshot();

// Polishes open widgets again after the application font changed, so those
// under a style sheet follow too (mainwindow.cpp).
void refreshWidgetFonts();

class MainWindow final : public QMainWindow
{
    Q_OBJECT

public:
    // A message about the tab (or split tab's pane) page, in its strip.
    void tabMessage(QWidget *page, const QString &text, bool warning = false);
    // For tests: writes sessions.yaml as a change in the list does.
    void saveSessionsForTest() { saveSessions(); }
    // For tests: page as a new session tab.
    void openTestTab(QWidget *page, const QString &title) { addSessionTab(page, title, title); }
    // Saved SSH sessions that can be a jump host: (id, label).
    QList<QPair<QString, QString>> jumpHostChoices() const;
    // A new SSH session made in the session window over `over` (for "New…"
    // in the lists of sessions); its id, or empty when cancelled.
    QString createSshSession(QWidget *over);
    // Run on Hosts: the connections of these sessions, asking for the vault
    // at most once; a session that cannot be used gets a problem instead.
    QList<RunCommandWindow::Resolved> resolveCommandHosts(const QStringList &ids);
    QString inheritedJumpHost(const QTreeWidgetItem *folder) const;
    QString effectiveJumpHost(const SessionDefinition &session) const;
    QString jumpHostLabel(const QString &jumpHost) const;
    void addProtocolTab(QComboBox *protocolCombo, TerminalAppearanceEditor *sshTabsMember,
                        QWidget *rdpEditor, QWidget *vncEditor, QWidget *page, const QString &title);
    void addNetworkTab(QComboBox *protocolCombo, TerminalAppearanceEditor *sshTabsMember,
                       QWidget *rdpEditor, QWidget *vncEditor, JumpHostEditor *jumpHost,
                       PortForwardListEditor *forwards, ProxyEditor *proxy, QWidget *wakeOnLan);
    ProxyEditor *newProxyEditor(const QString &value, const QTreeWidgetItem *folder);
    QString inheritedProxy(const QTreeWidgetItem *folder) const;
    bool inheritedKerberos(const QTreeWidgetItem *folder) const;
    SshOptions sessionSshOptions(const SessionDefinition &session) const;
    AutomationOptions inheritedAutomation(const QTreeWidgetItem *folder) const;
    void applySessionAutomation(TerminalPage *page, const SessionDefinition &session);
    // Saved scripts (Tools → Scripts).
    QStringList savedScriptNames() const;
    void runSavedScriptInTab(TerminalPage *page, const QString &name);
    ProxySettings effectiveProxy(const SessionDefinition &session) const;
    void applyProxy(const SessionDefinition &session, SshConnectionSettings *server,
                    std::vector<SshConnectionSettings> &jumps) const;
    void saveProxyPassword(const QString &value, QString password);
    JumpHostEditor *newJumpHostEditor(const QString &value, const QTreeWidgetItem *folder,
                                      const QString &sessionId);
    void editFolderSettings(QTreeWidgetItem *folder);
    bool resolveTunnelServer(const QString &server, SshConnectionSettings *settings);
    bool resolveTunnel(const SavedTunnel &tunnel, SshConnectionSettings *settings);
    TunnelServerInfo describeTunnelServer(const QString &server, const QStringList &via) const;
    SshSession *openTabConnection(const QString &sessionId) const;
    void showTunnels();
    void showKeyManager();
    // Run on Hosts for a folder's SSH sessions (with its subfolders), or
    // for every saved SSH session when folder is null.
    void showRunCommand(QTreeWidgetItem *folder, const QString &command = QString());
    void showScripts(const QString &select = QString());
    // A Run Script ▸ menu: run in page (or the current tab), Edit Scripts….
    void addScriptMenu(QMenu *menu, TerminalPage *page);
    void sendSnippet(const Snippet &snippet, bool toMultiExec, bool withoutEnter);
    void showNetworkTools();
    NetworkToolsWindow *networkTools();
    bool resolveJumpHosts(const SessionDefinition &session,
                          std::vector<SshConnectionSettings> *jumps);
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // Opens a quick-connect target ([protocol://][user@]host[:port]); false
    // with *error set if it cannot be read.
    bool openTarget(const QString &target, QString *error = nullptr);
    // Opens a saved session by name or by "Folder/Sub/Name"; false if none
    // or several match.
    bool openSessionByPath(const QString &path, QString *error = nullptr);
    // Handles the command line of this or a second start (see main.cpp).
    void handleCommandLine(const QStringList &arguments);
    void openInSplit(Qt::Orientation orientation, const QString &choice);
    void openLocalTerminal();
    void openLocalTerminalAsAdministrator();
    // A local program (e.g. kinit) in a new terminal tab.
    void openLocalProgram(const QString &program, const QStringList &arguments, const QString &label);
    void updateMultiExecIndicator();
    QComboBox *passwordStoreChoice(const QString &value, QWidget *parent) const;
    void validateSessionDialog(QDialog *dialog, QFormLayout *form, QDialogButtonBox *buttons,
                               QComboBox *protocolCombo, QLineEdit *nameEdit, QLineEdit *hostEdit,
                               QLineEdit *portEdit, WakeOnLanEditor *wakeEditor);
    void importResult(const QString &source, const SessionImport::Result &result);

    // Preferences: current values, and setters that apply, save, and keep the
    // View menu in sync. Used by the View menu and the Preferences window.
    QString uiStyle() const { return m_selectedStyleKey; }
    QString uiStyleLabel(const QString &styleKey) const;
    // Looks: built-in and saved combinations of the appearance settings.
    QList<Look> looks() const;
    QString missingForLook(const Look &look) const;
    void tellMissingLook();
    Look currentLook() const;
    QString matchingLookId() const;
    void applyLook(const Look &look);
    QList<Look> ownLooks() const { return m_userLooks; }
    // named: the names of the new look (theme and variant).
    bool saveCurrentLookAs(const Look &named);
    // The theme's name changes for all its variants.
    void renameLook(const QString &id, const QString &theme, const QString &variant);
    // "Light", "Dark" or "Auto", by its colours.
    QString lookKind(const Look &look) const;
    void deleteLook(const QString &id);
    // The look the current appearance started from (applied, saved or
    // overwritten last), also once it was changed by hand; empty if none.
    QString baseLookId() const;
    void rememberStartLook();
    // Your own look id gets the current appearance (name and id stay).
    void overwriteLook(const QString &id);
    // Adds a copy (a duplicate, an imported file) as one of your own looks
    // under a new id; false if the limit is reached.
    bool addLook(Look look);
    static QStringList availableUiStyles();
    static QStyle *newUiStyle(const QString &key);
    void setUiStyle(const QString &styleKey);
    QString colorTheme() const { return m_colorThemeKey; }
    QList<QPair<QString, QString>> colorThemeChoices() const;
    void setColorTheme(const QString &themeKey);
    void editCustomColors();
    bool isDarkInterface() const;
    QString iconThemeChoice() const { return m_iconTheme; }
    void setIconThemeChoice(const QString &themeName);
    QFont systemFont() const { return m_systemFont; }
    QString interfaceFontFamily() const;
    int interfaceFontSize() const;
    void setInterfaceFont(const QString &family, int pointSize);
    bool windowBorders() const;
    void setWindowBorders(bool enabled);
    // Of the tabs and the side panel's list: 0 (square) to 10 px.
    int cornerRadius() const;
    void setCornerRadius(int radius);
    void setListArrow(ListArrow::Kind kind);
    // The Messages and Transfers lists: slightly see-through, or solid.
    void setTransparency(const SeeThrough::Transparency &transparency);
    TerminalAppearance defaultTerminalAppearance() const { return m_terminalAppearance; }
    void setDefaultTerminalAppearance(const TerminalAppearance &appearance);
    QString darkTerminalColorScheme() const { return m_darkTerminalColorScheme; }
    void setDarkTerminalColorScheme(const QString &scheme);
    TerminalBehaviour terminalBehaviour() const { return m_behaviour; }
    // The mark colours of background tabs with new output, as shown now.
    std::pair<QColor, QColor> activityColors() const;
    void setTerminalBehaviour(const TerminalBehaviour &behaviour);
    StartupPreferences startupPreferences() const { return m_startup; }
    void setStartupPreferences(const StartupPreferences &preferences);
    // Preferences → Workspace → Mouse and clipboard (clipboard.h).
    MouseClipboardPreferences mouseClipboardPreferences() const { return Clipboard::preferences(); }
    void setMouseClipboardPreferences(const MouseClipboardPreferences &preferences);
    QHash<QString, QKeySequence> shortcuts() const { return m_shortcuts; }
    void setShortcuts(const QHash<QString, QKeySequence> &shortcuts);
    SshPreferences sshPreferences() const { return loadSshPreferences(); }
    void setSshPreferences(const SshPreferences &preferences) { saveSshPreferences(preferences); }
    SftpPreferences sftpPreferences() const { return loadSftpPreferences(); }
    void setSftpPreferences(const SftpPreferences &preferences) { saveSftpPreferences(preferences); }
    SecurityPreferences securityPreferences() const { return m_security; }
    void setSecurityPreferences(const SecurityPreferences &preferences);
    ConnectionInfoPreferences connectionInfoPreferences() const { return m_connectionInfo; }
    void setConnectionInfoPreferences(const ConnectionInfoPreferences &preferences);
    // A tab's connection info (its active pane's, for a split tab);
    // nullptr: the current tab's.
    ConnectionInfo connectionInfoOf(QWidget *page) const;
    bool sessionEnded(QWidget *page) const;
    // nullptr: the current tab's.
    void showConnectionInfo(QWidget *page);
    LoggingPreferences loggingPreferences() const { return m_logging; }
    void setLoggingPreferences(const LoggingPreferences &preferences);
    LocalShellPreferences localShellPreferences() const { return m_localShell; }
    void setLocalShellPreferences(const LocalShellPreferences &preferences);
    SessionListPreferences sessionListPreferences() const { return m_sessionList; }
    void setSessionListPreferences(const SessionListPreferences &preferences);
    PresentationPreferences presentationPreferences() const { return m_presentation; }
    void setPresentationPreferences(const PresentationPreferences &preferences);
    QList<HighlightRule> highlightRules() const { return m_highlightRules; }
    void setHighlightRules(const QList<HighlightRule> &rules);
    QList<Snippet> snippets() const { return m_snippets; }
    void setSnippets(const QList<Snippet> &snippets);
    CredentialVault &vault() { return m_vault; }
    // Prompts for the master password as needed; false if the user gave up.
    bool unlockVault() { return ensureVaultUnlocked(); }
    // For the page of the passwords (mainwindow_passwords.cpp).
    PasswordSources passwordSources();
    void setPresentationMode(bool on);
    // Opens (or raises) the Preferences window at a page id, e.g. "about".
    void showPreferences(const QString &page = QString());

private slots:
    void createFolder();
    void deleteSelectedFolder();
    void deleteSelectedItem();
    void createSession();
    // The New Session window over `over`, with only `protocol` when given;
    // the saved session's id, or empty when cancelled.
    QString createSessionOver(QWidget *over, const QString &protocol);
    void editSelectedSession();
    void openSelectedSession();
    void showTreeContextMenu(const QPoint &position);
    void closeSessionTab(int index);
    bool tabIsConnected(QWidget *page) const;
    void renameTreeItem(QTreeWidgetItem *item, const QString &newName);
    void duplicateSession(QTreeWidgetItem *item);
    void addRemoteScreenActions(QMenu *menu, RemoteScreenPage *screen);
    void importSessions();
    void exportSessions();

signals:
    // Any appearance setting or the list of looks changed.
    void appearanceChanged();
    // A look was applied, or looks were saved, renamed or deleted: every
    // appearance control may show something else now.
    void looksChanged();
    // Preferences → Terminal behaviour (also tab activity marks) changed.
    void terminalBehaviourChanged();

protected:
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    enum class ItemKind { Folder, Session };

    // The session window, one for New Session and Edit Saved Session: the
    // common fields and every protocol's tabs, filled from a session (empty
    // for a new one); read() gives the edited session back.
    struct SessionWindow;
    SessionWindow buildSessionWindow(QDialog &dialog, const SessionDefinition &value, QTreeWidgetItem *folder,
                                     bool isNew, bool fixedProtocol);

    void createMenus();
    // Gives action the configurable shortcut id and keeps it up to date.
    void bindShortcut(QAction *action, const QString &id);
    void addSessionTab(QWidget *page, const QString &title, const QString &toolTip);
    void connectTerminalPage(class TerminalPage *page);
    // Background tabs with new output (Preferences → Terminal → Notifications).
    void markTabActivity(QWidget *page);
    void clearTabActivity(int index);
    void showTabActivity(int index);
    void duplicateTab(int index);
    void showTabContextMenu(const QPoint &position);
    void restoreStartupTabs();
    void setBroadcast(bool on);
    void applyTabSettings(class TerminalPage *page, const QString &logName);
    void lockVaultFor(const QString &reason);
    QStringList openSessionIds() const;
    void createToolbar();
    void applyUiStyle(const QString &styleKey);
    void applyColorTheme(const QString &themeKey);
public:
    static QPalette withFadedDisabledButtons(QPalette palette);
    QPalette paletteFor(const QString &themeKey, const QHash<QString, QColor> &customColors) const;
private slots:
    void updateConnectionIndicator();

private:
    void watchConnectionInfo(QObject *page);
    bool showTabToolTip(class QHelpEvent *event);
    // Passes the Preferences' vault key strength to m_vault.
    void applyVaultKeyStrength();
    void syncMenuChecks();
    TerminalAppearance effectiveTerminalAppearance() const;
    bool ensureVaultUnlocked();
    bool enterMasterPassword(QWidget *over);
    void passwordChanged(const QString &key, bool saved);
    void rememberDeleted(const QStringList &ids);
    QString takeDeletedTwin(const SessionDefinition &session, QString *store);
    bool passwordSaved(const QString &key);
    // Says once per run that the vault could not be re-keyed at the unlock.
    void reportVaultUpgradeProblem();
    // After page logged on with a password typed at a prompt: asks in the
    // tab whether to keep it for the saved session key (none for quick
    // connections); replaces: the saved one had been rejected.
    void offerToSavePassword(QWidget *page, const QString &key, const QString &label, const QString &password,
                             bool replaces);
    // The same for a saved tunnel's server or its key, asked over SSH Tunnels;
    // saved() is called once it is stored.
    void offerToSaveTunnelSecret(const SavedTunnel &tunnel, bool passphrase, const QString &secret, bool replaces,
                                 const std::function<void()> &saved);
    // The private key file a tunnel logs on with, as its settings have it.
    QString tunnelKeyFile(const SavedTunnel &tunnel) const;
    // Asks with a question of its own (not blocking) whether to keep a secret.
    void askToSaveSecret(QWidget *over, const QString &question, bool replaces, std::function<void()> save,
                         std::function<void()> forget);
    bool appendSessionYaml(const YAML::Node &roots, QTreeWidgetItem *parent, QString *error);
    YAML::Node sessionsDocument(const QTreeWidgetItem *root) const;
    bool appendCompactSessionYaml(const YAML::Node &folders, QTreeWidgetItem *parent,
                                  QString *error, const YAML::Node &rootSessions = YAML::Node());
    void restoreFolderExpansion();
    void saveFolderExpansion() const;
    QString folderStateKey(const QTreeWidgetItem *folder) const;
    void loadSessions();
    void saveSessions();
    void addExampleSessions();
    QTreeWidgetItem *selectedFolder() const;
    int folderDepth(const QTreeWidgetItem *folder) const;
    QTreeWidgetItem *addFolder(const QString &name, QTreeWidgetItem *parent);
    void addSession(const SessionDefinition &session, QTreeWidgetItem *parent);
    QString sessionLabel(const SessionDefinition &session) const;
    void openSession(const SessionDefinition &session);
    void setItemKind(QTreeWidgetItem *item, ItemKind kind);
    bool isFolder(const QTreeWidgetItem *item) const;
    QTreeWidgetItem *selectedItem() const;
    bool isQuickItem(const QTreeWidgetItem *item) const;
    QTreeWidgetItem *realSessionItem(const QString &id) const;
    void recordRecentSession(const QString &id);
    void applySessionListPreferences();
    int summaryColumn() const;
    QPair<int, int> folderStatusCounts(const QTreeWidgetItem *folder) const;
    void refreshSessionList();
    void fitSessionPanel();
    void alignSidePanelRows();
    int fitSessionColumns();
    QSize allSessionRowsSize(int column) const;
    int sessionListWidth(int columnsWidth) const;
    void fitSidePanelToContents();
    void setSidePanelWidth(int width);
    void updateSidePanelMinimum();
    void checkHostStatus();
    void applySessionFilter();
    QList<TerminalPage *> terminalPagesIn(QWidget *tab) const;
    QList<TerminalPage *> allTerminalPages() const;
    TerminalPage *activeTerminal(QWidget *tab) const;
    int tabIndexOf(QWidget *page) const;
    void splitActivePane(Qt::Orientation orientation, const QString &what = QStringLiteral("choose"));
    void addSplitMenus(QMenu *menu, const std::function<bool()> &makeActive);
    std::optional<QString> choosePaneSession(const QString &currentId);
    void insertPane(TerminalPage *beside, TerminalPage *added, Qt::Orientation orientation);
    void closePane(TerminalPage *pane);
    // Moving panes and tabs to other places (dragged: see PaneDrag).
    SplitTab *splitTabOf(TerminalPage *beside);
    void placePane(TerminalPage *pane, TerminalPage *beside, Qt::Orientation orientation, bool before);
    void rememberTab(QWidget *page, int index);
    void unsplitIfSingle(SplitTab *split);
    void takePaneOut(TerminalPage *pane);
    bool canDropOn(QWidget *dragged, TerminalPage *target) const;
    void moveDropped(QWidget *dragged, const PaneDrag::Drop &drop);
    void fillMoveMenu(QMenu *menu, TerminalPage *page);
    void applyMoveSettings();
    void chooseMultiExecTargets();
    TerminalPage *newLocalProgramPage(const QString &program, const QStringList &arguments,
                                      const QString &label, const TerminalAppearance &appearance,
                                      const QString &folder = QString());
    TerminalPage *openLocalSession(const SessionDefinition &session);
    TerminalPage *administratorTerminal(const LocalSessionOptions &options, const TerminalAppearance &appearance,
                                        QString *label);
    void openContainerOn(const QString &serverId);
    bool sshSettingsForSession(const SessionDefinition &session, SshConnectionSettings *settings);
    // passwordEdit and sessionId: for the token of a Kubernetes session.
    LocalSessionEditor *addLocalSessionTab(QComboBox *protocolCombo, TerminalAppearanceEditor *sshTabsMember,
                                           const LocalSessionOptions &value, QLineEdit *passwordEdit,
                                           const QString &sessionId);
    void showKubeCredentials(QWidget *over);
    QString kubeCredentialContents(const QString &name);
    void focusSessionSearch();
    QTreeWidgetItem *firstVisibleSession() const;
    void showSftpPanelForCurrentTab();
    void setThemedIcon(QAction *action, const QString &name, QStyle::StandardPixmap fallback);
    void refreshIcons();
    void applyTerminalAppearanceToTabs();
    void connectHostField(QComboBox *protocolCombo, QLineEdit *hostEdit, QLineEdit *portEdit);
    AutomationEditor *addAutomationTab(TerminalAppearanceEditor *sshTabsMember,
                                       const AutomationOptions &value);
    TerminalAppearanceEditor *addTerminalAppearanceGroup(QFormLayout *form, QComboBox *protocolCombo,
                                                         const TerminalAppearance &value,
                                                         const SshOptions &ssh,
                                                         SshOptionsEditor **sshEditor,
                                                         const SerialOptions &serial,
                                                         SerialOptionsEditor **serialEditor);
    TelnetOptionsEditor *addTelnetOptionsTab(TerminalAppearanceEditor *sshTabsMember, const TelnetOptions &value);
    RshOptionsEditor *addRshOptionsTab(QComboBox *protocolCombo, TerminalAppearanceEditor *sshTabsMember,
                                       const RshOptions &value);
    SshConnectionSettings sshSettingsFor(const QString &host, quint16 port,
                                         const QString &username,
                                         const SshOptions &options = {}) const;

    QTabWidget *m_leftTabs = nullptr;
    QTreeWidget *m_sessionTree = nullptr;
    QStackedWidget *m_sftpStack = nullptr;
    SftpPanel *m_sftpPlaceholder = nullptr;
    QTabWidget *m_sessionTabs = nullptr;
    QHash<QString, SessionDefinition> m_sessions;
    QHash<QString, QColor> m_customColors;
    QList<Look> m_userLooks;
    QString m_baseLookId; // see baseLookId()
    void setBaseLook(const QString &id);
    QPalette m_systemPalette;
    QFont m_systemFont;
    QString m_iconTheme;
    QString m_darkTerminalColorScheme;
    QActionGroup *m_styleGroup = nullptr;
    QActionGroup *m_colorThemeGroup = nullptr;
    QActionGroup *m_iconThemeGroup = nullptr;
    QPointer<PreferencesWindow> m_preferencesWindow;
    TunnelsWindow *m_tunnelsWindow = nullptr;
    QPointer<NetworkToolsWindow> m_networkTools;
    // Sessions waiting after a Wake-on-LAN packet before they connect.
    QSet<QString> m_waking;
    struct ThemedAction
    {
        QPointer<QAction> action;
        QString name;
        QStyle::StandardPixmap fallback;
    };
    QList<ThemedAction> m_themedActions;
    QString m_systemStyleKey;
    QString m_selectedStyleKey;
    QString m_colorThemeKey;
    TerminalAppearance m_terminalAppearance;
    CredentialVault m_vault;
    TerminalBehaviour m_behaviour;
    StartupPreferences m_startup;
    QHash<QString, QKeySequence> m_shortcuts;
    QHash<QString, QAction *> m_shortcutActions;
    SecurityPreferences m_security;
    LoggingPreferences m_logging;
    // Deletes the oldest session logs over the limit; the first time it asks.
    void fitLogs();
    QTimer *m_fitLogs = nullptr;
    bool m_logQuestion = false; // asked in this run
    ConnectionInfoPreferences m_connectionInfo;
    PresentationPreferences m_presentation;
    SessionListPreferences m_sessionList;
    LocalShellPreferences m_localShell;
    QStringList m_recentSessions;
    QTreeWidgetItem *m_pinnedFolder = nullptr;
    QTreeWidgetItem *m_recentFolder = nullptr;
    HostStatusChecker *m_hostStatus = nullptr;
    QTimer *m_statusTimer = nullptr;
    QTimer *m_blinkTimer = nullptr;
    bool m_blinkOn = false;
    bool m_vaultUpgradeReported = false;
    bool m_sessionsNotLoaded = false; // sessions.yaml is there but could not be read
    QLineEdit *m_sessionSearch = nullptr;
    QHBoxLayout *m_sessionSearchRow = nullptr;
    int m_sidePanelInset = 0; // where the side panel's rows start (the list's frame)
    QLabel *m_noSessionMatches = nullptr;
    // While a search filters the list, expanding folders to show matches is
    // not remembered; the folders' own state comes back afterwards.
    bool m_filtering = false;
    QToolButton *m_multiExecIndicator = nullptr;
    // A message for the whole application, kept in the messages list.
    void notify(const QString &text, bool warning = false);
    MessageLog *tabLog(QWidget *page);
    QList<QPair<QString, QWidget *>> tabPages(QWidget *tab);
    static TabPrompt *promptOf(QWidget *page);
    QString paneLabel(QWidget *page) const;
    void updatePaneBars();
    void panesChanged();
    void updatePaneBar(QWidget *page);
    void hideNoticeLater(QWidget *page, const QDateTime &time);
    std::optional<TransferList::Transfer> paneTransfer(QWidget *page) const;
    void updateTransfers();
    QString transferPlace(QWidget *owner) const;
    class PaneBars *m_paneBars = nullptr;
    PaneDrag *m_paneDrag = nullptr;
    QSet<int> m_transfersPutAway; // ended transfers whose ✕ was clicked in a pane's bar
    QSet<QPair<QObject *, qint64>> m_noticeTimers; // see hideNoticeLater()
    // Fixed-width status-bar indicators, always the rightmost.
    MessageLog *m_messageLog = nullptr;
    class MessagesIndicator *m_messagesIndicator = nullptr;
    class StatusIndicator *m_transfersIndicator = nullptr;
    class StatusIndicator *m_connectionIndicator = nullptr;
    QAction *m_connectionInfoAction = nullptr; // Tabs → Connection Info…
    LocalServersWindow *m_localServersWindow = nullptr;
    QPointer<ScriptsWindow> m_scriptsWindow;
    CommandsPanel *m_commandsPanel = nullptr;
    ScriptsPanel *m_scriptsPanel = nullptr;
    // Set while Split Right / Split Down opens the new pane's terminal.
    struct PendingSplit
    {
        TerminalPage *beside = nullptr;
        Qt::Orientation orientation = Qt::Horizontal;
    };
    PendingSplit m_pendingSplit;
    bool m_pinnedExpandedBeforeSearch = true;
    bool m_recentExpandedBeforeSearch = true;
    QList<HighlightRule> m_highlightRules;
    QList<Snippet> m_snippets;
    QElapsedTimer m_lastInput;
    bool m_broadcast = false;
    bool m_broadcasting = false; // re-entrancy guard while forwarding input
    QAction *m_broadcastAction = nullptr;
    QAction *m_presentationAction = nullptr;
    QLabel *m_broadcastIndicator = nullptr;
    struct PresentationState
    {
        bool active = false;
        Qt::WindowStates windowState;
        bool sidePanel = true;
        bool toolbar = true;
        bool statusBar = true;
    } m_presentationState;
};
