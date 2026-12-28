// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

namespace YAML { class Node; }

#include "reconnect.h"

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QKeySequence>
#include <QList>
#include <QString>
#include <QStringList>

// How terminals behave, shared by every tab (settings.yaml "behaviour:").
struct TerminalBehaviour
{
    int scrollbackLines = 10000; // 0 keeps everything.
    QString cursorShape = QStringLiteral("block"); // block, underline, ibeam
    bool cursorBlinks = false;
    QString scrollBar = QStringLiteral("right"); // left, right, hidden
    int padding = 2;
    // Text hardly different from its background (yellow on white) is drawn
    // darker, or lighter on a dark one. Sessions can choose for themselves.
    bool readableText = true;
    QString bell = QStringLiteral("visual"); // none, visual, sound
    // Files dropped on a terminal go into the folder of the program in it
    // (asking first); off: their paths are typed, as before.
    bool uploadDroppedFiles = true;
    bool markActivity = true; // Marks background tabs that print output.
    // How: "pulse" (a dot fading between two colours), "steady" (a dot), or
    // "text" (the title's colour; Kvantum styles keep their own).
    QString activityStyle = QStringLiteral("pulse");
    // Empty: chosen from the look so they show against the tab bar.
    QColor activityColor;
    QColor activityPulseColor;

    bool operator==(const TerminalBehaviour &) const = default;
};

// What happens at startup and how tabs behave (settings.yaml "startup:").
struct StartupPreferences
{
    QString onStartup = QStringLiteral("nothing"); // nothing, local, restore
    bool confirmCloseConnected = true;
    bool confirmExit = true;
    bool newTabNextToCurrent = false;
    QString messageStrip = QStringLiteral("top"); // top, bottom, off: each pane's bar with its messages and transfers
    QString messageBar = QStringLiteral("fixed"); // fixed: always there; auto: only when there is something (PaneBars)
    // fixed: the handle, the message and the transfer keep their places
    // (dividers); used: the transfer part only while transferring.
    QString paneBarParts = QStringLiteral("fixed");
    // Moving terminals to other places (PaneDrag): on/off; dragged by the
    // whole bar ("bar") or only its handle ("handle"); a click on the handle
    // does "nothing" or opens the Move "menu"; tabs pulled out of the strip;
    // a tab held over while dragging opens after moveOpenTabMs.
    bool moveTerminals = true;
    QString moveDragBy = QStringLiteral("bar");
    QString moveHandleClick = QStringLiteral("nothing");
    bool movePullTabs = true;
    bool moveOpenTab = true;
    int moveOpenTabMs = 500;
    // Off: choosing an already-open saved session focuses its existing tab.
    // On: every Open command starts an independent tab/connection.
    bool allowDuplicateSessionTabs = false;
    QString tabTitle = QStringLiteral("name"); // name, userhost, both ("Name (user@host)")
    bool rememberWindow = true;
    // Session list entries read "Name (host)".
    // Starting OpsRemote again brings the running copy forward instead.
    bool singleInstance = true;
    // Wayland: let OpsRemote ask the desktop to bring its windows forward
    // (xdg-activation). Off: GNOME shows its busy pointer for several
    // seconds after each request, that is after most menus and dialogs.
    bool waylandActivation = false;
    // Linux: keep a hidden desktop file so the taskbar shows OpsRemote's
    // icon (desktopentry.h).
    bool taskbarIcon = true;

    bool operator==(const StartupPreferences &) const = default;
};

// Mouse and clipboard, the same in terminals and every other place of
// OpsRemote and on every system (settings.yaml "mouse_clipboard:"; used
// through clipboard.h).
struct MouseClipboardPreferences
{
    // Selected text also goes to the clipboard when a selection is finished.
    bool copyOnSelect = true;
    // Double-click: "word-characters" (letters, digits and wordCharacters)
    // or "letters" (letters and digits only).
    QString doubleClick = QStringLiteral("word-characters");
    QString wordCharacters = QStringLiteral(":@-./_~?&=%+#");
    // What every paste pastes: "newest" (the last selection made in
    // OpsRemote or the last clipboard copy, whichever is newer),
    // "clipboard", or "system" (Linux: middle-click the selection).
    QString paste = QStringLiteral("newest");
    // Linux, with "newest": selections in other programs count too.
    bool otherProgramsSelection = false;
    QString rightClick = QStringLiteral("menu"); // menu, paste, none
    QString middleClick = QStringLiteral("paste"); // paste, menu, none
    bool middleClickClosesTab = true;
    // The mouse wheel over drop-down lists and number fields: "focused"
    // (only after clicking the field; otherwise it scrolls the page),
    // "always" (Qt's default), or "never".
    QString wheelOnFields = QStringLiteral("focused");
    bool confirmMultilinePaste = true;
    // That window (and the Commands tab's) opens with its text editable.
    bool editMultilinePaste = false;
    // Several lines go as if typed, not as one block (bracketed paste).
    bool pasteLineByLine = false;
    bool trimPastedNewlines = false;
    // Links in terminal output: "ctrl-click" (Ctrl+click or the right-click
    // menu opens them), "menu" (only the menu), "off" (not recognised). A
    // session can turn them on or off for itself.
    QString links = QStringLiteral("ctrl-click");

    bool operator==(const MouseClipboardPreferences &) const = default;
};

MouseClipboardPreferences loadMouseClipboardPreferences();
void saveMouseClipboardPreferences(const MouseClipboardPreferences &value);

// SSH connections (settings.yaml "ssh:").
struct SshPreferences
{
    int connectTimeout = 15; // seconds
    int keepaliveSeconds = 60; // 0 turns keepalives off
    bool compression = false;
    bool tryPublicKeys = true; // ~/.ssh keys and the SSH agent
    bool forwardAgent = false; // the server may use the local SSH agent (ssh -A)
    QString agent = QStringLiteral("auto"); // Windows: auto, openssh, pageant
    QString proxy = QStringLiteral("none"); // see ProxySettings
    QString identityFile; // an extra private key tried first
    // A key's certificate (key-cert.pub next to it) is sent with the key.
    bool useCertificates = true;
    // FIDO2 security keys (sk-ed25519, sk-ecdsa: YubiKey, Windows Hello).
    bool securityKeys = true;
    // Kerberos (GSSAPI) logons with the user's ticket; delegation passes the
    // ticket on to the server (ssh -K).
    bool kerberos = false;
    // Where Kerberos comes in the sequence of authentication: "first",
    // "after-keys", or "last" (after keys and the saved password, still
    // before anything that asks).
    QString kerberosOrder = QStringLiteral("first");
    bool kerberosDelegate = false;
    ReconnectOptions reconnect = ReconnectOptions::builtIn();
    QString terminalType = QStringLiteral("xterm-256color");
    bool followTerminalFolder = false; // opt-in: the Files pane follows the shell's folder
    bool forwardX11 = false; // remote X11 programs show on this computer (ssh -Y)
    // The file browser's protocol: auto (SFTP, else SCP), sftp, or scp.
    QString fileTransfer = QStringLiteral("auto");

    bool operator==(const SshPreferences &) const = default;
};

// The SFTP side panel (settings.yaml "sftp:").
struct SftpPreferences
{
    bool showHidden = true;
    bool showPlaces = true; // "." and ".." at the top of the list
    bool askDownloadFolder = true;
    QString downloadFolder; // empty: the system's Downloads folder
    QString conflict = QStringLiteral("ask"); // ask, overwrite, rename, skip
    bool confirmDelete = true;
    // Uploads go to "name.filepart" and replace name when complete (as
    // WinSCP does): "above" (files of temporaryUploadKb or more), "all", or
    // "off".
    QString temporaryUpload = QStringLiteral("above");
    int temporaryUploadKb = 100;
    bool openFolderAfterDownload = false;
    // Program that edits remote files (with arguments); empty: the system's
    // program for the file type.
    QString editor;

    bool operator==(const SftpPreferences &) const = default;
};

// Credential vault (settings.yaml "security:").
struct SecurityPreferences
{
    int autoLockMinutes = 0; // 0: never; counts time without keyboard or mouse input
    bool lockOnMinimize = false;
    bool unlockAtStartup = false;
    // Where passwords are kept: vault, system, both (see PasswordStore).
    QString passwordStore = QStringLiteral("vault");
    // After a log-on with a typed password: offer to save it.
    bool offerToSave = true;
    // Argon2id cost of the vault key: strong (256 MB) or standard (64 MB).
    QString vaultKeyStrength = QStringLiteral("strong");

    bool operator==(const SecurityPreferences &) const = default;
};

// Where each tab's connection info shows (settings.yaml "connection_info:"):
// how it is protected, key exchange (post-quantum or not), cipher, host key
// or certificate.
struct ConnectionInfoPreferences
{
    bool tabToolTip = true;      // a line in the tab's tooltip
    bool statusIndicator = false; // an icon in the status bar, for the current tab
    bool menuItem = true;        // Connection Info… in the tab's menus and the Tabs menu

    bool operator==(const ConnectionInfoPreferences &) const = default;
};

// Session logging (settings.yaml "logging:").
struct LoggingPreferences
{
    bool enabled = false;
    QString folder; // empty: settings/logs
    bool timestamps = true;
    bool plainText = true; // strips colours and other escape sequences
    bool record = false; // also records every session as an asciinema .cast
    int maxTotalMb = 200; // all logs together, the oldest are deleted; 0: no limit
    // The user knows of the limit: chose it, or was asked when the logs first
    // were over it. Nothing is deleted before.
    bool limitKnown = false;

    bool operator==(const LoggingPreferences &) const = default;
};

// The shell of local terminals (settings.yaml "local_shell:"), one choice per
// operating system, as both share the settings.
struct LocalShellPreferences
{
    // Which shell a terminal runs is the Local session's choice (File → New
    // Local Terminal: the system's default).
    bool useSudo = true; // run as administrator through Windows sudo when it is on (inline)
    QString linuxElevation = QStringLiteral("sudo"); // sudo or pkexec

    bool operator==(const LocalShellPreferences &) const = default;
};

// A local file server, as last set in Tools → Local Servers (settings.yaml
// "local_servers: tftp:" and "http:"). Servers only run while that window
// is open.
struct LocalServerSettings
{
    int port = 0;
    QString folder = QStringLiteral("shared"); // shared (the package's shared/), custom
    QString customFolder;
    bool uploads = false; // read-only unless on
    QString listen = QStringLiteral("all"); // see ListenAddress
    int maxUploadMb = 4096; // the largest file a device may upload

    bool operator==(const LocalServerSettings &) const = default;
};

struct LocalServersPreferences
{
    LocalServerSettings tftp{69};
    LocalServerSettings http{80};

    bool operator==(const LocalServersPreferences &) const = default;
};

// The session list (settings.yaml "session_list:").
struct SessionListPreferences
{
    bool showPinned = true;
    bool showRecent = true;
    int recentCount = 5;
    bool showHost = true; // columns; the status dot and the name always show
    bool showProtocol = false;
    bool checkStatus = true; // whether each host answers on its port
    int checkSeconds = 60;
    // Folder summaries: "name" (after the folder name), "column" (in the
    // column after the name), or "off".
    QString folderSummary = QStringLiteral("name");
    bool showSearch = true; // the search box above the list
    // The side panel's width: "manual" (dragged), "open" (follows the rows
    // of open folders), or "all" (closed folders' rows too, so opening one
    // does not change it).
    QString panelWidth = QStringLiteral("open");
    int indentation = 12; // pixels per folder level
    int folderGap = 4; // pixels between a folder's arrow and its icon
    // Folders when OpsRemote starts: "remember" (as they were when it was
    // closed; folders it knows nothing about are collapsed), "expanded", or
    // "collapsed".
    QString foldersAtStart = QStringLiteral("remember");
    // Session and folder windows: a ↺ button on rows with their own value,
    // back to the inherited one (inheritance.h).
    bool showRevertButtons = true;

    bool operator==(const SessionListPreferences &) const = default;
};

// Presentation mode (settings.yaml "presentation:").
struct PresentationPreferences
{
    int zoomSteps = 4;
    bool fullScreen = true;
    bool hidePanels = true; // side panel, toolbar, and status bar

    bool operator==(const PresentationPreferences &) const = default;
};

// Portable data backups (settings.yaml "backup:").
struct BackupPreferences
{
    bool backupOnStart = true;
    int keep = 10;
    // Delete the unpacked program (runtime/...) when OpsRemote
    // closes; the next start unpacks it again.
    bool removeRuntimeOnExit = true;

    bool operator==(const BackupPreferences &) const = default;
};

// Run a command on hosts (settings.yaml "run_command:"): the defaults each
// Run on Hosts window starts with, and the commands run lately.
struct RunCommandPreferences
{
    int parallel = 5; // hosts at once
    int timeoutSeconds = 60; // per host, for the command
    bool terminal = false; // a pseudo-terminal for the command
    int outputKb = 1024; // kept per host
    int keepRecent = 15;
    QStringList recent; // newest first

    bool operator==(const RunCommandPreferences &) const = default;
};

// Network Tools → HTTP Request (settings.yaml "http_request:"): what each
// request starts with; the tab changes them for itself.
struct HttpRequestPreferences
{
    int timeoutSeconds = 30;
    bool followRedirects = true;
    int maxRedirects = 10;
    bool verifyCertificates = true;
    QString userAgent = QStringLiteral("OpsRemote");
    int maxBodyMb = 50;

    bool operator==(const HttpRequestPreferences &) const = default;
};

HttpRequestPreferences loadHttpRequestPreferences();
void saveHttpRequestPreferences(const HttpRequestPreferences &preferences);

RunCommandPreferences loadRunCommandPreferences();
void saveRunCommandPreferences(const RunCommandPreferences &preferences);

struct Snippet
{
    QString name;
    QString text; // "#!script NAME": runs that saved script instead
    bool pressEnter = true;
    // Its folder in the Commands tab (empty: "General").
    QString group;

    bool operator==(const Snippet &) const = default;
};

// Colours matching text in SSH output.
struct HighlightRule
{
    QString pattern; // a regular expression
    QColor color;
    bool bold = false;
    bool caseSensitive = false;
    bool enabled = true;

    bool operator==(const HighlightRule &) const = default;
};

// The side panel's Commands tab, and which of its tabs show (settings.yaml
// "commands:").
struct CommandsPreferences
{
    // Asking before a command of several lines is the terminal's
    // confirmMultilinePaste (TerminalBehaviour).
    bool showFiles = true;
    bool showCommands = true;
    bool showScripts = true;

    bool operator==(const CommandsPreferences &) const = default;
};

CommandsPreferences loadCommandsPreferences();
void saveCommandsPreferences(const CommandsPreferences &preferences);

TerminalBehaviour loadTerminalBehaviour();
void saveTerminalBehaviour(const TerminalBehaviour &behaviour);
StartupPreferences loadStartupPreferences();
// waylandActivation, read before QApplication exists (it decides how Qt
// talks to the desktop).
bool waylandActivationBeforeStart();
void saveStartupPreferences(const StartupPreferences &preferences);

SshPreferences loadSshPreferences();
void saveSshPreferences(const SshPreferences &preferences);
SftpPreferences loadSftpPreferences();
void saveSftpPreferences(const SftpPreferences &preferences);
SecurityPreferences loadSecurityPreferences();
void saveSecurityPreferences(const SecurityPreferences &preferences);
ConnectionInfoPreferences loadConnectionInfoPreferences();
void saveConnectionInfoPreferences(const ConnectionInfoPreferences &preferences);
LoggingPreferences loadLoggingPreferences();
void saveLoggingPreferences(const LoggingPreferences &preferences);
QString sessionLogFolder(const LoggingPreferences &preferences);
LocalServersPreferences loadLocalServersPreferences();
void saveLocalServersPreferences(const LocalServersPreferences &preferences);
LocalShellPreferences loadLocalShellPreferences();
void saveLocalShellPreferences(const LocalShellPreferences &preferences);
SessionListPreferences loadSessionListPreferences();
void saveSessionListPreferences(const SessionListPreferences &preferences);
PresentationPreferences loadPresentationPreferences();
void savePresentationPreferences(const PresentationPreferences &preferences);
BackupPreferences loadBackupPreferences();
void saveBackupPreferences(const BackupPreferences &preferences);
// settings.yaml is read once and kept; whoever writes it other than
// savePreferencesSection() (main() after the migration, a restored backup)
// calls this so the next read takes the file again. (A change on disk is
// noticed anyway, by its size and time.)
void forgetCachedSettings();
// A top-level section of settings.yaml (an empty map when missing), for
// modules that keep their own settings.
YAML::Node loadPreferencesSection(const char *section);
void savePreferencesSection(const char *section, const YAML::Node &node);
// Until called with nullptr, sections are read from and written to document,
// never to settings.yaml (the settings snapshot, see settingsSnapshot()).
void captureSettings(YAML::Node *document);
QList<Snippet> loadSnippets();
void saveSnippets(const QList<Snippet> &snippets);
QList<HighlightRule> loadHighlightRules();
void saveHighlightRules(const QList<HighlightRule> &rules);

// Backups of the settings folder, in backups/<yyyy-MM-dd_HH-mm-ss>/ next to
// settings/. createBackup() returns the new folder, or an empty string.
QString backupsFolder();
QString createBackup(QString *error = nullptr);
QStringList listBackups(); // newest first, folder names
void pruneBackups(int keep);
// Copies a backup over settings/ (after backing up the current state).
bool restoreBackup(const QString &name, QString *error = nullptr);

// Removes the unpacked program folder this process runs from, if it runs
// from <portable home>/runtime/<name> and no other process uses that copy.
// Call when exiting; on Windows the launcher deletes it once this has ended.
void scheduleRuntimeRemoval();
// Marks (or unmarks) the unpacked copy this process runs from for the
// launcher, which waits for the program and removes a marked copy however it
// ended: closed, crashed or killed (unless another OpsRemote runs from it).
// Called at start and when the setting changes; nothing for other copies.
void markRuntimeForRemoval(bool on);

// Saved session IDs reopened by onStartup == "restore", and the window geometry.
QStringList loadOpenSessions();
void saveOpenSessions(const QStringList &sessionIds);
QByteArray loadWindowGeometry();
void saveWindowGeometry(const QByteArray &geometry);

// Configurable keyboard shortcuts (settings.yaml "shortcuts:", only the ones
// that differ from the default).
struct ShortcutDefinition
{
    QString id;
    QString label;
    QString category;
    QKeySequence defaultKey;
    // Listed in Preferences for reference only; never changed or saved.
    bool fixed = false;
};

const QList<ShortcutDefinition> &shortcutDefinitions();
// Current shortcut of every definition, by ID.
QHash<QString, QKeySequence> loadShortcuts();
void saveShortcuts(const QHash<QString, QKeySequence> &shortcuts);
