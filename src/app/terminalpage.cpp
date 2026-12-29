// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "terminalpage.h"
#include "seethrough.h"

#include "sessionlogs.h"
#include "filedrop.h"
#include "filedialogs.h"
#include "clipboard.h"
#include "reconnect.h"
#include "jumphost.h"
#include "castrecorder.h"
#include "sessionendedpanel.h"
#include "sftppanel.h"
#include "streamconnection.h"

#include <QAction>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QDir>
#include <QApplication>
#include <QClipboard>
#include <QLineEdit>
#include <QInputDialog>
#include <QMimeData>
#include <QDropEvent>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QTimer>
#include <QUrl>
#include <QMenu>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <qtermwidget.h>

#include <algorithm>
#include <utility>

namespace {
void wipe(QByteArray &bytes)
{
    bytes.fill('\0');
    bytes.clear();
}

void wipe(QStringList &values)
{
    for (auto &value : values)
        value.fill(QChar(0));
    values.clear();
}
}

TerminalPage::TerminalPage(const TerminalAppearance &appearance, QWidget *parent)
    : QWidget(parent), m_appearance(appearance)
{
    createTerminal();
    reportLocalTyping();
    m_connectionInfo = localConnectionInfo(QStringLiteral("Local shell"));
    m_terminal->setWorkingDirectory(QDir::homePath());
    m_terminal->setShellProgram(qEnvironmentVariable("SHELL", QStringLiteral("/bin/bash")));
    m_terminal->startShellProgram();
}

// A local program's typing goes straight to its pseudo-terminal; this
// passes it on too, for broadcast and multi-exec.
void TerminalPage::reportLocalTyping()
{
    connect(m_terminal, &QTermWidget::userTyped, this, [this](const char *data, int size) {
        emit userInput(QByteArray(data, size));
    });
}

TerminalPage::TerminalPage(const QString &program, const QStringList &arguments,
                           const TerminalAppearance &appearance, QWidget *parent)
    : QWidget(parent), m_appearance(appearance)
{
    createTerminal();
    reportLocalTyping();
    m_connectionInfo = programConnectionInfo(QFileInfo(program).fileName());
    m_terminal->setWorkingDirectory(QDir::homePath());
    m_terminal->setShellProgram(program);
    m_terminal->setArgs(arguments);
    m_terminal->startShellProgram();
}

TerminalPage::TerminalPage(const SshConnectionSettings &settings,
                           const TerminalAppearance &appearance, QWidget *parent)
    : QWidget(parent), m_sshSettings(settings), m_appearance(appearance)
{
    createTerminal();
    // The remote PTY handles XON/XOFF; keep Ctrl+S/Ctrl+Q flowing to it.
    m_terminal->setFlowControlEnabled(false);
    connect(m_terminal, &QTermWidget::sendData, this, &TerminalPage::handleTerminalInput);
    connect(m_terminal, &QTermWidget::terminalSizeChanged, this, [this](int lines, int columns) {
        m_sshSettings.columns = columns;
        m_sshSettings.rows = lines;
        if (m_ssh)
            m_ssh->resizeTerminal(columns, lines);
    });
    m_terminal->startTerminalTeletype();
    m_fileDropKind = FileDropKind::Ssh; // dropped files go to the shell's folder on the server
    m_sftpPanel = new SftpPanel;
    m_sftpPanel->setOwnerPage(this); // its transfers belong to this tab
    m_folderTimer = new QTimer(this);
    m_folderTimer->setSingleShot(true);
    m_folderTimer->setInterval(400);
    connect(m_folderTimer, &QTimer::timeout, this, [this] {
        if (m_ssh && m_sshSettings.followTerminalFolder && !m_folderReported)
            m_ssh->queryShellFolder();
    });
    startSsh();
}

TerminalPage::~TerminalPage()
{
    delete m_sftpPanel.data();
    m_sshSettings.password.fill(QChar(0));
    m_sshSettings.keyPassphrase.fill(QChar(0));
    for (auto &jump : m_sshSettings.jumps)
        jump.password.fill(QChar(0));
    wipe(m_promptLine);
    wipe(m_promptAnswers);
}

void TerminalPage::setAppearance(const TerminalAppearance &appearance)
{
    if (appearance == m_appearance)
        return;
    m_appearance = appearance;
    applyTerminalAppearance(m_terminal, m_appearance);
    applyReadableText();
    applyMouseClipboard();
}

// Files dropped on the terminal go into the folder of the program in it
// (filedrop.h), unless turned off or Shift is held: then the paths are typed.
bool TerminalPage::dropFiles(const QStringList &files, bool shift)
{
    const bool on = m_appearance.uploadDroppedFiles < 0 ? m_behaviour.uploadDroppedFiles
                                                       : m_appearance.uploadDroppedFiles == 1;
    if (!on || shift || files.isEmpty() || m_fileDropKind == FileDropKind::None)
        return false;
    if (m_fileDropKind == FileDropKind::Local) {
        auto folder = FileDrop::localFolder(m_terminal->getShellPID(), m_terminal->getForegroundProcessId());
        const auto choice = FileDrop::confirm(this, files, &folder, [this, &folder] {
            return FileDialogs::existingDirectory(this, QStringLiteral("Upload Into"),
                                                  folder.path.isEmpty() ? QDir::homePath() : folder.path);
        });
        if (choice == FileDrop::Choice::PastePaths)
            return false;
        if (choice == FileDrop::Choice::Cancel)
            return true;
        QStringList clashing;
        for (const auto &file : files) {
            const auto name = QFileInfo(file).fileName();
            if (QFileInfo::exists(QDir(folder.path).filePath(name)))
                clashing.append(name);
        }
        FileDrop::Existing action;
        if (!FileDrop::existingAction(this, clashing, &action))
            return true;
        const auto target = folder.path;
        FileDrop::copyLocal(this, files, target, action, [this, files, target](const QStringList &problems) {
            FileDrop::report(this, files.size(), target, problems);
        });
        return true;
    }
    if (m_fileDropKind == FileDropKind::Ssh) {
        if (!m_ssh || !isConnected()) {
            FileDrop::report(this, files.size(), m_sshSettings.host,
                             {QStringLiteral("This tab is not connected.")});
            return true;
        }
        // The server tells where its shell is now (SshSession::queryDropFolder).
        m_droppedFiles = files;
        m_ssh->queryDropFolder();
        return true;
    }
    return false;
}

// The server's answer for files dropped on an SSH tab: ask, then upload
// through the Files panel (its transfers show there).
void TerminalPage::uploadDropped(const QString &answer)
{
    const auto files = std::exchange(m_droppedFiles, {});
    if (files.isEmpty() || !m_sftpPanel)
        return;
    const auto where = QStringLiteral("%1@%2").arg(m_sshSettings.username, m_sshSettings.host);
    auto folder = FileDrop::remoteFolder(answer, where, m_lastShellFolder);
    const auto choice = FileDrop::confirm(this, files, &folder, [this, &folder] {
        bool ok = false;
        const auto path = QInputDialog::getText(this, QStringLiteral("Upload Into"),
                                                QStringLiteral("Folder on %1:").arg(m_sshSettings.host),
                                                QLineEdit::Normal,
                                                folder.path.isEmpty() ? m_sftpPanel->currentPath() : folder.path,
                                                &ok)
                              .trimmed();
        return ok && path.startsWith(QLatin1Char('/')) ? path : QString();
    });
    if (choice == FileDrop::Choice::PastePaths) {
        QString text;
        for (const auto &file : files)
            text += QLatin1Char('\'') + QString(file).replace(QLatin1Char('\''), QStringLiteral("'\\''"))
                    + QStringLiteral("' ");
        m_terminal->pasteText(text);
        return;
    }
    if (choice == FileDrop::Choice::Cancel)
        return;
    const auto problem = m_sftpPanel->uploadInto(files, folder.path);
    if (!problem.isEmpty()) {
        FileDrop::report(this, files.size(), QStringLiteral("%1:%2").arg(where, folder.path), {problem});
        return;
    }
}

// Every paste in a terminal: the text the paste rule gives (clipboard.h).
void TerminalPage::paste(bool middleClick)
{
    m_terminal->pasteText(Clipboard::textToPaste(middleClick));
}

// Ctrl+wheel zooms instead of scrolling or reaching the remote program.
bool TerminalPage::eventFilter(QObject *watched, QEvent *event)
{
    // Only physical terminal keys: pasted DEL bytes and search fields keep
    // their meaning. Modified Backspace combinations still reach the emulator.
    if (event->type() == QEvent::KeyPress && watched->inherits("Konsole::TerminalDisplay")
        && !m_sshSettings.host.isEmpty()) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Backspace && key->modifiers() == Qt::NoModifier) {
            const char erase = m_sshSettings.backspace == QStringLiteral("ctrl-h") ? '\x08' : '\x7f';
            handleTerminalInput(&erase, 1);
            key->accept();
            return true;
        }
    }
    // Dropped files (not text): uploaded, or their paths typed (filedrop.h).
    if (event->type() == QEvent::Drop && watched->inherits("Konsole::TerminalDisplay")) {
        auto *drop = static_cast<QDropEvent *>(event);
        QStringList files;
        for (const auto &url : drop->mimeData()->urls())
            if (url.isLocalFile())
                files.append(url.toLocalFile());
        if (dropFiles(files, drop->modifiers() & Qt::ShiftModifier)) {
            drop->acceptProposedAction();
            return true;
        }
    }
    // Middle-click, unless the program in the terminal takes the mouse (Shift overrides).
    if (event->type() == QEvent::MouseButtonPress && watched->inherits("Konsole::TerminalDisplay")) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::MiddleButton
            && (!m_terminal->terminalUsesMouse() || (mouse->modifiers() & Qt::ShiftModifier))) {
            const auto &action = Clipboard::preferences().middleClick;
            if (action == QStringLiteral("paste"))
                paste(true);
            else if (action == QStringLiteral("menu"))
                showTerminalMenu(static_cast<QWidget *>(watched)->mapTo(m_terminal,
                                                                         mouse->position().toPoint()),
                                 true);
            mouse->accept();
            return true;
        }
    }
    if (event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (wheel->modifiers() & Qt::ControlModifier) {
            // Touchpads deliver small steps; zoom once per notch (120 units).
            m_wheelZoomDelta += wheel->angleDelta().y();
            for (; m_wheelZoomDelta >= 120; m_wheelZoomDelta -= 120)
                m_terminal->zoomIn();
            for (; m_wheelZoomDelta <= -120; m_wheelZoomDelta += 120)
                m_terminal->zoomOut();
            wheel->accept();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void TerminalPage::setBehaviour(const TerminalBehaviour &behaviour)
{
    m_behaviour = behaviour;
    m_terminal->setHistorySize(behaviour.scrollbackLines == 0 ? -1 : behaviour.scrollbackLines);
    using Shape = QTermWidget::KeyboardCursorShape;
    m_terminal->setKeyboardCursorShape(
        behaviour.cursorShape == QStringLiteral("underline") ? Shape::UnderlineCursor
        : behaviour.cursorShape == QStringLiteral("ibeam")   ? Shape::IBeamCursor
                                                             : Shape::BlockCursor);
    m_terminal->setBlinkingCursor(behaviour.cursorBlinks);
    m_terminal->setScrollBarPosition(
        behaviour.scrollBar == QStringLiteral("left")     ? QTermWidget::ScrollBarLeft
        : behaviour.scrollBar == QStringLiteral("hidden") ? QTermWidget::NoScrollBar
                                                          : QTermWidget::ScrollBarRight);
    m_terminal->setMargin(behaviour.padding);
    applyReadableText();
    applyMouseClipboard();
}

// Preferences → Terminals → Behaviour → Readable text, or the session's own choice.
void TerminalPage::applyReadableText()
{
    m_terminal->setReadableText(m_appearance.readableText < 0 ? m_behaviour.readableText
                                                              : m_appearance.readableText == 1);
}

// Preferences → Workspace → Mouse and clipboard, with the session's own
// links, multi-line confirmation and line-by-line pasting.
void TerminalPage::applyMouseClipboard()
{
    const auto &mouse = Clipboard::preferences();
    m_terminal->setConfirmMultilinePaste(m_appearance.confirmMultilinePaste < 0
                                             ? mouse.confirmMultilinePaste
                                             : m_appearance.confirmMultilinePaste == 1);
    m_terminal->setEditMultilinePaste(mouse.editMultilinePaste);
    m_terminal->setPasteLineByLine(m_appearance.pasteLineByLine < 0 ? mouse.pasteLineByLine
                                                                    : m_appearance.pasteLineByLine == 1);
    m_terminal->setTrimPastedTrailingNewlines(mouse.trimPastedNewlines);
    m_terminal->setWordCharacters(Clipboard::wordCharacters());
    const bool enabled = m_appearance.linksEnabled < 0 ? mouse.links != QStringLiteral("off")
                                                     : m_appearance.linksEnabled == 1;
    m_terminal->setLinksEnabled(enabled);
    m_terminal->setLinkTooltipsEnabled(enabled);
}

void TerminalPage::setShortcuts(const QHash<QString, QKeySequence> &shortcuts)
{
    const auto keypad = [](Qt::Key key) {
        return QKeySequence(QKeyCombination(Qt::ControlModifier | Qt::KeypadModifier, key));
    };
    // Zoom keeps its alternatives (Ctrl+=, keypad) while the main key is the default.
    auto zoomKeys = [&](const QString &id, const QList<QKeySequence> &alternatives) {
        const auto key = shortcuts.value(id);
        const auto &definitions = shortcutDefinitions();
        const auto definition = std::find_if(definitions.cbegin(), definitions.cend(),
                                             [&](const auto &d) { return d.id == id; });
        if (definition != definitions.cend() && key == definition->defaultKey)
            return QList<QKeySequence>{key} + alternatives;
        return key.isEmpty() ? QList<QKeySequence>{} : QList<QKeySequence>{key};
    };
    m_zoomInAction->setShortcuts(zoomKeys(QStringLiteral("zoom_in"),
                                          {QKeySequence(Qt::CTRL | Qt::Key_Equal),
                                           QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Plus),
                                           keypad(Qt::Key_Plus)}));
    m_zoomOutAction->setShortcuts(zoomKeys(QStringLiteral("zoom_out"), {keypad(Qt::Key_Minus)}));
    m_resetZoomAction->setShortcuts(zoomKeys(QStringLiteral("zoom_reset"), {keypad(Qt::Key_0)}));
    m_copyAction->setShortcut(shortcuts.value(QStringLiteral("copy")));
    const auto paste = shortcuts.value(QStringLiteral("paste"));
    const QKeySequence shiftInsert(Qt::SHIFT | Qt::Key_Insert);
    QList<QKeySequence> pasteKeys{shiftInsert};
    if (!paste.isEmpty() && paste != shiftInsert)
        pasteKeys.prepend(paste);
    m_pasteAction->setShortcuts(pasteKeys);
    m_findAction->setShortcut(shortcuts.value(QStringLiteral("find")));
    m_clearAction->setShortcut(shortcuts.value(QStringLiteral("clear")));
}

void TerminalPage::setConnectionInfo(const ConnectionInfo &info)
{
    m_connectionInfo = info;
    emit connectionInfoChanged();
}

bool TerminalPage::isConnected() const
{
    if (m_stream)
        return m_inputMode == InputMode::Remote;
    return !m_ssh ? m_sshSettings.host.isEmpty() : m_inputMode != InputMode::Closed;
}

SftpPanel *TerminalPage::sftpPanel() const
{
    return m_sftpPanel;
}

void TerminalPage::createTerminal()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_terminal = new QTermWidget(0, this);
    m_terminal->setAutoClose(false);
    registerTerminalResources(m_terminal);
    applyTerminalAppearance(m_terminal, m_appearance);
    m_terminal->setContextMenuPolicy(Qt::CustomContextMenu);
    // Above the terminal once an SSH session has ended.
    m_endedBar = new SessionEndedPanel(SessionEndedPanel::Style::Bar, this);
    m_endedBar->hide();
    connect(m_endedBar, &SessionEndedPanel::reconnectRequested, this, [this] {
        reconnect();
        m_terminal->setFocus();
    });
    connect(m_endedBar, &SessionEndedPanel::closeRequested, this, &TerminalPage::closeRequested);
    m_multiExecBar = new QWidget(this);
    m_multiExecBar->setFixedHeight(3);
    m_multiExecBar->setAutoFillBackground(true);
    m_multiExecBar->setBackgroundRole(QPalette::Highlight);
    m_multiExecBar->setToolTip(QStringLiteral("Multi-exec: typing here also goes to the other chosen terminals"));
    m_multiExecBar->hide();
    layout->addWidget(m_multiExecBar);
    layout->addWidget(m_endedBar);
    layout->addWidget(m_terminal);
    // Recordings get the output of local shells here; remote output comes
    // through logOutput().
    connect(m_terminal, &QTermWidget::receivedData, this, [this](const QString &text) {
        if (m_automation && !m_ssh && !m_stream && m_sshSettings.host.isEmpty())
            m_automation->feed(text.toUtf8());
        if (m_recorder && !m_ssh && !m_stream && m_sshSettings.host.isEmpty()) {
            m_recorder->output(text.toUtf8());
            checkRecording();
        }
    });
    connect(m_terminal, &QTermWidget::terminalSizeChanged, this, [this](int lines, int columns) {
        if (m_recorder) {
            m_recorder->resize(columns, lines);
            checkRecording();
        }
    });
    setFocusProxy(m_terminal);
    setBehaviour(loadTerminalBehaviour());
    connect(Clipboard::notifier(), &Clipboard::Notifier::changed, this, &TerminalPage::applyMouseClipboard);

    // Page-level shortcuts take priority over the terminal, which does not
    // claim Ctrl+=/-/0 for the remote program. Ctrl+= and Ctrl+Shift++ cover
    // layouts where "+" needs Shift.
    auto addZoomAction = [this](const QString &text, const QList<QKeySequence> &shortcuts) {
        auto *action = new QAction(text, this);
        action->setShortcuts(shortcuts);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        addAction(action);
        return action;
    };
    const auto keypad = [](Qt::Key key) {
        return QKeySequence(QKeyCombination(Qt::ControlModifier | Qt::KeypadModifier, key));
    };
    m_zoomInAction = addZoomAction(QStringLiteral("Zoom In"),
                                   {QKeySequence(Qt::CTRL | Qt::Key_Plus),
                                    QKeySequence(Qt::CTRL | Qt::Key_Equal),
                                    QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Plus),
                                    keypad(Qt::Key_Plus)});
    connect(m_zoomInAction, &QAction::triggered, m_terminal, &QTermWidget::zoomIn);
    m_zoomOutAction = addZoomAction(QStringLiteral("Zoom Out"),
                                    {QKeySequence(Qt::CTRL | Qt::Key_Minus),
                                     keypad(Qt::Key_Minus)});
    connect(m_zoomOutAction, &QAction::triggered, m_terminal, &QTermWidget::zoomOut);
    m_resetZoomAction = addZoomAction(QStringLiteral("Reset Zoom"),
                                      {QKeySequence(Qt::CTRL | Qt::Key_0), keypad(Qt::Key_0)});
    connect(m_resetZoomAction, &QAction::triggered, this, [this] {
        m_terminal->setTerminalFont(m_appearance.font());
    });
    m_copyAction = addZoomAction(QStringLiteral("Copy"), {});
    connect(m_copyAction, &QAction::triggered, m_terminal, &QTermWidget::copyClipboard);
    m_pasteAction = addZoomAction(QStringLiteral("Paste"), {});
    connect(m_pasteAction, &QAction::triggered, this, [this] { paste(false); });
    m_findAction = addZoomAction(QStringLiteral("Search…"), {});
    connect(m_findAction, &QAction::triggered, m_terminal, &QTermWidget::toggleShowSearchBar);
    m_clearAction = addZoomAction(QStringLiteral("Clear Terminal"), {});
    connect(m_clearAction, &QAction::triggered, m_terminal, &QTermWidget::clear);
    setShortcuts(loadShortcuts());

    // Once a selection is finished (not on every mouse move, which would fill
    // Windows' clipboard history).
    connect(m_terminal, &QTermWidget::selectionFinished, this, [this](const QString &text) {
        Clipboard::selectionFinished(text);
    });
    connect(m_terminal, &QTermWidget::urlActivated, this, [this](const QUrl &url, bool fromMenu) {
        // Ctrl+click opens them unless only the menu should; a session that
        // turns links on while they are off globally uses Ctrl+click.
        if (!m_terminal->linksEnabled() || (!fromMenu && Clipboard::preferences().links == QStringLiteral("menu")))
            return;
        const QString target = url.toDisplayString();
        switch (linkAction(url, isLocal())) {
        case LinkAction::Open:
            QDesktopServices::openUrl(url);
            return;
        case LinkAction::Refuse:
            emit statusMessage(QStringLiteral("Not opened: %1 points at a file on this computer, and links from a "
                                              "remote session never open files here.").arg(target));
            return;
        case LinkAction::Ask: {
            std::unique_ptr<QMessageBox> box(openLinkQuestion(url, this));
            box->exec();
            if (box->clickedButton() && box->buttonRole(box->clickedButton()) == QMessageBox::AcceptRole)
                QDesktopServices::openUrl(url);
            return;
        }
        }
    });
    connect(m_terminal, &QTermWidget::bell, this, [this] {
        if (m_behaviour.bell == QStringLiteral("sound")) {
            QApplication::beep();
        } else if (m_behaviour.bell == QStringLiteral("visual")) {
            // A short flash: the terminal is briefly dimmed.
            m_terminal->setTerminalOpacity(0.6 * SeeThrough::solid(SeeThrough::Part::Terminals));
            QTimer::singleShot(120, m_terminal, [this] { m_terminal->setTerminalOpacity(SeeThrough::solid(SeeThrough::Part::Terminals)); });
        }
        if (m_behaviour.bell != QStringLiteral("none"))
            emit bell();
    });
    // Local shells only; SSH output is handled where it arrives.
    connect(m_terminal, &QTermWidget::receivedData, this, [this](const QString &text) {
        logOutput(text.toLatin1());
        if (m_behaviour.markActivity)
            emit activity();
    });

    connect(m_terminal, &QWidget::customContextMenuRequested,
            this, [this](const QPoint &position) { showTerminalMenu(position); });
    for (auto *child : m_terminal->findChildren<QWidget *>()) {
        child->installEventFilter(this);
        child->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(child, &QWidget::customContextMenuRequested, this,
                [this, child](const QPoint &position) {
                    showTerminalMenu(child->mapTo(m_terminal, position));
                });
    }
}

void TerminalPage::showTerminalMenu(const QPoint &position, bool always)
{
    // Like PuTTY and MobaXterm: right-click pastes, Shift+right-click opens the menu.
    const auto &rightClick = Clipboard::preferences().rightClick;
    if (!always && rightClick != QStringLiteral("menu")
        && !(QApplication::keyboardModifiers() & Qt::ShiftModifier)) {
        if (rightClick == QStringLiteral("paste"))
            paste(false);
        return;
    }
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    m_copyAction->setEnabled(!m_terminal->selectedText().isEmpty());
    menu.addAction(m_copyAction);
    menu.addAction(m_pasteAction);

    menu.addSeparator();
    menu.addAction(m_findAction);
    menu.addAction(m_clearAction);
    if (const auto snippets = loadSnippets(); !snippets.isEmpty()) {
        auto *snippetMenu = menu.addMenu(QStringLiteral("Send Snippet"));
        for (const auto &snippet : snippets) {
            snippetMenu->addAction(snippet.name, this, [this, snippet] {
                typeText(snippet.text + (snippet.pressEnter ? QStringLiteral("\r") : QString()));
            });
        }
    }
    emit scriptMenuRequested(&menu);
    if (m_automation && m_automation->hasScript()) {
        auto *loginMenu = menu.addMenu(QStringLiteral("Login Script"));
        loginMenu->addAction(QStringLiteral("Run Again"), this, &TerminalPage::runLoginScript);
        loginMenu->addAction(QStringLiteral("Stop"), this, &TerminalPage::stopLoginScript)
            ->setEnabled(m_automation->isRunning());
    }
    auto *saveAction = menu.addAction(QStringLiteral("Save Terminal Output…"));
    connect(saveAction, &QAction::triggered, this, &TerminalPage::saveTerminalOutput);
    auto *recordAction = menu.addAction(isRecording() ? QStringLiteral("Stop Recording")
                                                      : QStringLiteral("Start Recording"));
    connect(recordAction, &QAction::triggered, this, [this] { setRecording(!isRecording()); });

    menu.addSeparator();
    emit splitMenuRequested(&menu);
    menu.addAction(QStringLiteral("Duplicate in a New Tab"), this, [this] { emit duplicateRequested(); });
    menu.addAction(QStringLiteral("Close This Terminal"), this, [this] { emit closeRequested(); });
    if (m_ssh && m_sftpPanel) {
        auto *follow = menu.addAction(QStringLiteral("Files Follow This Terminal's Folder"));
        follow->setCheckable(true);
        follow->setChecked(followsFolder());
        follow->setToolTip(QStringLiteral("For this tab only; the session's setting stays as it is."));
        connect(follow, &QAction::toggled, this, &TerminalPage::setFollowsFolder);
    }
    auto *multiExec = menu.addAction(QStringLiteral("Multi-exec: Type Into This Terminal Too"));
    multiExec->setCheckable(true);
    multiExec->setChecked(m_multiExecTarget);
    connect(multiExec, &QAction::toggled, this, [this](bool on) {
        setMultiExecTarget(on);
        emit multiExecToggled(on);
    });

    auto *reset = menu.addAction(QStringLiteral("Reset Terminal"), this, &TerminalPage::resetTerminalModes);
    reset->setToolTip(QStringLiteral("When clicks or keys type odd characters such as ^[[M after a program ended "
                                     "badly: switches off what it left on. The text stays."));

    menu.addSeparator();
    menu.addAction(m_zoomInAction);
    menu.addAction(m_zoomOutAction);
    menu.addAction(m_resetZoomAction);

    const auto urlActions = m_terminal->filterActions(position);
    if (!urlActions.isEmpty()) {
        menu.addSeparator();
        for (auto *action : urlActions)
            menu.addAction(action);
    }
    menu.exec(m_terminal->mapToGlobal(position));
}

bool TerminalPage::followsFolder() const
{
    return m_sshSettings.followTerminalFolder;
}

void TerminalPage::setFollowsFolder(bool on)
{
    // The tab's own copy of the settings: kept for its reconnects, never saved.
    m_sshSettings.followTerminalFolder = on;
    m_folderReported = false;
    if (m_folderTimer)
        m_folderTimer->stop();
    // Straight to the shell's folder, not only after the next command.
    if (on && m_ssh)
        m_ssh->queryShellFolder();
}

void TerminalPage::saveTerminalOutput()
{
    const auto filePath = FileDialogs::saveFileName(
        this, QStringLiteral("Save Terminal Output"), FileDialogs::proposedName({m_logName.isEmpty() ? QStringLiteral("terminal") : m_logName, QStringLiteral("output")}, QStringLiteral("txt")),
        QStringLiteral("Text files (*.txt);;All files (*)"));
    if (filePath.isEmpty())
        return;

    QSaveFile file(filePath);
    bool saved = file.open(QIODevice::WriteOnly);
    if (saved) {
        m_terminal->saveHistory(&file);
        saved = file.commit();
    }
    if (!saved)
        QMessageBox::warning(this, QStringLiteral("Save Terminal Output"),
                             QStringLiteral("Could not save %1: %2")
                                 .arg(QDir::toNativeSeparators(filePath), file.errorString()));
}

void TerminalPage::startSsh()
{
    if (m_endedBar)
        m_endedBar->hide();
    resetTerminalModes(); // nothing left from the last connection
    if (m_sshSettings.username.isEmpty()) {
        beginPrompts(PromptPurpose::Username, QString(), {QStringLiteral("login as: ")}, {true});
        return;
    }

    m_sftpPanel->setTitle(QStringLiteral("%1@%2").arg(m_sshSettings.username,
                                                       m_sshSettings.host));
    m_sshSettings.columns = m_terminal->screenColumnsCount();
    m_sshSettings.rows = m_terminal->screenLinesCount();
    m_inputMode = InputMode::Idle;
    m_ssh = new SshSession(this);
    setConnectionInfo({}); // until this connection's is known
    connect(m_ssh, &SshSession::connectionInfoChanged, this,
            [this] { setConnectionInfo(m_ssh->connectionInfo()); });
    connect(m_ssh, &SshSession::statusMessage, this, [this](const QString &message) {
        showLocalText(message + QLatin1Char('\n'));
    });
    connect(m_ssh, &SshSession::hostKeyVerificationRequired, this, &TerminalPage::confirmHostKey);
    connect(m_ssh, &SshSession::typedPasswordWorked, this, [this](const QString &password, bool replaces) {
        emit typedPasswordWorked({}, password, replaces);
    });
    connect(m_ssh, &SshSession::inputRequired, this,
            [this](const QString &instruction, const QStringList &prompts,
                   const QList<bool> &echo) {
                beginPrompts(PromptPurpose::Authentication, instruction, prompts, echo);
            });
    connect(m_ssh, &SshSession::connected, this, [this] {
        m_inputMode = InputMode::Remote;
        m_wasConnected = true;
        m_reconnector.worked();
        emit statusMessage({}); // connected: an earlier disconnect reason is old news
        runLoginScript();
    });
    connect(m_ssh, &SshSession::dataReceived, this, [this](const QByteArray &data) {
        logOutput(data);
        if (m_automation)
            m_automation->feed(data);
        if (m_sshSettings.followTerminalFolder)
            followReportedFolder(data);
        const auto shown = highlight(data);
        m_terminal->receiveData(shown.constData(), static_cast<int>(shown.size()));
        if (m_behaviour.markActivity)
            emit activity();
    });
    connect(m_ssh, &SshSession::forwardStatus, this,
            [this](int, bool listening, const QString &message) {
                // A forward that cannot listen shows in the terminal; one
                // that listens needs no word.
                if (!listening)
                    showLocalText(QStringLiteral("\x1b[0m\r\n\x1b[1;33mPort forward: %1\x1b[0m\r\n")
                                      .arg(message));
            });
    connect(m_ssh, &SshSession::forwardConnectionFailed, this,
            [this](int, const QString &message) {
                emit statusMessage(QStringLiteral("Port forward: %1").arg(message));
            });
    connect(m_ssh, &SshSession::disconnected, this, &TerminalPage::handleSshDisconnected);
    m_sftpPanel->setSession(m_ssh);
    connect(m_ssh, &SshSession::dropFolder, this, &TerminalPage::uploadDropped);
    m_sftpPanel->setFollowControl([this] { return followsFolder(); }, [this](bool on) { setFollowsFolder(on); });
    connect(m_ssh, &SshSession::shellFolder, this,
            [this, session = QPointer<SshSession>(m_ssh)](const QString &path) {
                if (session && session == m_ssh)
                    m_lastShellFolder = path;
                // A query may complete after following was turned off or the
                // tab reconnected. Do not navigate for a stale result.
                if (session && session == m_ssh && followsFolder() && m_sftpPanel)
                    m_sftpPanel->followFolder(path);
            });
    if (m_sshSettings.jumps.empty()) {
        m_ssh->connectToHost(m_sshSettings);
        return;
    }

    // Through jump hosts: the chain's local port stands in for the server.
    m_jumpChain = new JumpChain(this);
    connect(m_jumpChain, &JumpChain::typedPasswordWorked, this, &TerminalPage::typedPasswordWorked);
    connect(m_jumpChain, &JumpChain::statusMessage, this, [this](const QString &message) {
        showLocalText(message + QLatin1Char('\n'));
    });
    connect(m_jumpChain, &JumpChain::ready, this, [this](quint16 localPort) {
        if (!m_ssh)
            return;
        auto settings = m_sshSettings;
        settings.jumps.clear();
        settings.viaLocalPort = localPort;
        m_ssh->connectToHost(settings);
        settings.password.fill(QChar(0));
    });
    connect(m_jumpChain, &JumpChain::failed, this, [this](const QString &reason, bool error) {
        if (m_inputMode == InputMode::Remote)
            return; // the SSH connection reports its own end
        if (m_ssh)
            m_ssh->disconnect(this);
        handleSshDisconnected(reason, error);
    });
    m_jumpChain->open(m_sshSettings.jumps, m_sshSettings.host, m_sshSettings.port);
}

void TerminalPage::handleTerminalInput(const char *data, int size)
{
    const QByteArray bytes(data, size);
    switch (m_inputMode) {
    case InputMode::Remote:
        if (m_stream) {
            m_stream->write(bytes);
            emit userInput(bytes);
        } else if (m_ssh) {
            m_ssh->write(bytes);
            emit userInput(bytes);
            // A command was entered: look up the shell's folder once it ran.
            if (m_sshSettings.followTerminalFolder && !m_folderReported
                && (bytes.contains('\r') || bytes.contains('\n')))
                m_folderTimer->start();
        }
        break;
    case InputMode::Prompt:
        handlePromptInput(bytes);
        break;
    case InputMode::Closed:
        // Esc alone (not an escape sequence such as an arrow key) closes.
        if (bytes == "\x1b") {
            emit closeRequested();
            break;
        }
        if (bytes.contains('\r') || bytes.contains('\n'))
            reconnect();
        break;
    case InputMode::Idle:
        break;
    }
}

// A shell that reports its folder itself (OSC 7: ESC ] 7 ; file://host/path
// BEL or ST, as zsh, fish, and many distributions' bash setups do) is
// followed directly, without asking the server.
void TerminalPage::followReportedFolder(const QByteArray &data)
{
    static const QRegularExpression osc7(
        QStringLiteral("\x1b\\]7;file://[^/\x07\x1b]*(/[^\x07\x1b]*)(?:\x07|\x1b\\\\)"));
    auto matches = osc7.globalMatch(QString::fromUtf8(data));
    QString folder;
    while (matches.hasNext())
        folder = QUrl::fromPercentEncoding(matches.next().captured(1).toUtf8());
    if (folder.isEmpty())
        return;
    m_folderReported = true;
    m_lastShellFolder = folder;
    if (m_sftpPanel)
        m_sftpPanel->followFolder(folder);
}

void TerminalPage::showLocalText(const QString &text)
{
    auto normalized = text;
    normalized.remove(QLatin1Char('\r'));
    normalized.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
    const auto bytes = normalized.toUtf8();
    m_terminal->receiveData(bytes.constData(), static_cast<int>(bytes.size()));
}

void TerminalPage::resetTerminalModes()
{
    // A program that ended without switching them off (a dropped connection,
    // a killed vim, htop or tmux) left clicks typing "^[[M !!" and focus
    // changes "^[[I" into the shell. Off: mouse reports (1000-1003, 1005,
    // 1006, 1015), focus reports (1004), bracketed paste (2004), application
    // cursor keys (1) and keypad (ESC >); back from the alternate screen
    // without moving the cursor (1047), the cursor shown, the ASCII character
    // set and plain text attributes.
    static const QByteArray off = QByteArrayLiteral(
        "\x1b[?1000l\x1b[?1001l\x1b[?1002l\x1b[?1003l\x1b[?1005l\x1b[?1006l\x1b[?1015l"
        "\x1b[?1004l\x1b[?2004l\x1b[?1l\x1b>\x1b[?1047l\x1b[?25h\x1b(B\x0f\x1b[0m");
    m_terminal->receiveData(off.constData(), static_cast<int>(off.size()));
}

void TerminalPage::confirmHostKey(SshHostKeyStatus status, const QString &keyType,
                                  const QString &fingerprint)
{
    const auto host = m_sshSettings.port == 22
        ? m_sshSettings.host
        : QStringLiteral("%1:%2").arg(m_sshSettings.host).arg(m_sshSettings.port);
    const auto keyDetails = QStringLiteral("%1 key fingerprint:\n%2").arg(keyType, fingerprint);

    QMessageBox dialog(this);
    dialog.setWindowTitle(QStringLiteral("Verify SSH Host Key"));
    QPushButton *saveButton = nullptr;
    switch (status) {
    case SshHostKeyStatus::Unknown:
        dialog.setIcon(QMessageBox::Question);
        dialog.setText(QStringLiteral("The authenticity of %1 cannot be established.").arg(host));
        dialog.setInformativeText(
            QStringLiteral("%1\n\nOnly connect if this matches the fingerprint published by the "
                           "server's administrator.").arg(keyDetails));
        saveButton = dialog.addButton(QStringLiteral("Trust and Connect"),
                                      QMessageBox::AcceptRole);
        break;
    case SshHostKeyStatus::Changed:
        dialog.setIcon(QMessageBox::Critical);
        dialog.setText(QStringLiteral("WARNING: the host key for %1 has changed!").arg(host));
        dialog.setInformativeText(
            QStringLiteral("Someone could be intercepting this connection (a man-in-the-middle "
                           "attack), or the server's key was replaced.\n\nNew %1\n\nDo not "
                           "continue unless you have confirmed the new key with the server's "
                           "administrator.").arg(keyDetails));
        saveButton = dialog.addButton(QStringLiteral("Replace Saved Key and Connect"),
                                      QMessageBox::DestructiveRole);
        break;
    case SshHostKeyStatus::OtherType:
        dialog.setIcon(QMessageBox::Warning);
        dialog.setText(QStringLiteral("%1 presented a different type of host key than the one "
                                      "saved for it.").arg(host));
        dialog.setInformativeText(
            QStringLiteral("%1\n\nThis can happen after a server upgrade, but it can also "
                           "indicate an attack. Only connect if you can verify this key.")
                .arg(keyDetails));
        saveButton = dialog.addButton(QStringLiteral("Trust and Connect"),
                                      QMessageBox::AcceptRole);
        break;
    }
    auto *onceButton = dialog.addButton(QStringLiteral("Connect Once"), QMessageBox::AcceptRole);
    auto *rejectButton = dialog.addButton(QStringLiteral("Disconnect"), QMessageBox::RejectRole);
    dialog.setDefaultButton(status == SshHostKeyStatus::Unknown ? saveButton : rejectButton);
    dialog.setEscapeButton(rejectButton);
    dialog.exec();

    if (!m_ssh)
        return;
    if (dialog.clickedButton() == saveButton)
        m_ssh->answerHostKey(SshHostKeyDecision::AcceptAndSave);
    else if (dialog.clickedButton() == onceButton)
        m_ssh->answerHostKey(SshHostKeyDecision::AcceptOnce);
    else
        m_ssh->answerHostKey(SshHostKeyDecision::Reject);
}

void TerminalPage::beginPrompts(PromptPurpose purpose, const QString &instruction,
                                const QStringList &prompts, const QList<bool> &echo)
{
    m_promptPurpose = purpose;
    m_prompts = prompts;
    m_promptEcho = echo;
    wipe(m_promptAnswers);
    if (!instruction.isEmpty())
        showLocalText(instruction + QLatin1Char('\n'));
    m_inputMode = InputMode::Prompt;
    showNextPrompt();
}

void TerminalPage::showNextPrompt()
{
    wipe(m_promptLine);
    showLocalText(m_prompts.value(m_promptAnswers.size()));
}

// Minimal line editor for prompts answered locally before the remote shell
// starts. Input is never echoed unless the server marked the prompt as echoed.
void TerminalPage::handlePromptInput(const QByteArray &data)
{
    const bool echo = m_promptEcho.value(m_promptAnswers.size(), false);
    for (qsizetype index = 0; index < data.size(); ++index) {
        const auto byte = static_cast<unsigned char>(data.at(index));
        if (byte == '\r' || byte == '\n') {
            submitPromptLine();
            return;
        }
        if (byte == 0x03 || (byte == 0x04 && m_promptLine.isEmpty())) {
            cancelPrompts();
            return;
        }
        if (byte == 0x1b) {
            // Ignore cursor and function keys: ESC [ ... final or ESC O final.
            if (index + 1 < data.size() && (data.at(index + 1) == '[' || data.at(index + 1) == 'O')) {
                index += 2;
                while (index < data.size()
                       && !(data.at(index) >= 0x40 && data.at(index) <= 0x7e))
                    ++index;
            } else {
                ++index;
            }
            continue;
        }
        if (byte == 0x7f || byte == 0x08) {
            if (m_promptLine.isEmpty())
                continue;
            while (!m_promptLine.isEmpty()
                   && (static_cast<unsigned char>(m_promptLine.back()) & 0xc0) == 0x80)
                m_promptLine.chop(1);
            m_promptLine.chop(1);
            if (echo)
                showLocalText(QStringLiteral("\b \b"));
            continue;
        }
        if (byte == 0x15) {
            if (echo) {
                for (qsizetype count = QString::fromUtf8(m_promptLine).size(); count > 0; --count)
                    showLocalText(QStringLiteral("\b \b"));
            }
            wipe(m_promptLine);
            continue;
        }
        if (byte < 0x20)
            continue;
        m_promptLine.append(static_cast<char>(byte));
        if (echo)
            m_terminal->receiveData(data.constData() + index, 1);
    }
}

void TerminalPage::submitPromptLine()
{
    showLocalText(QStringLiteral("\n"));
    m_promptAnswers.append(QString::fromUtf8(m_promptLine));
    wipe(m_promptLine);
    if (m_promptAnswers.size() < m_prompts.size()) {
        showNextPrompt();
        return;
    }

    m_inputMode = InputMode::Idle;
    if (m_promptPurpose == PromptPurpose::Username) {
        m_sshSettings.username = m_promptAnswers.value(0).trimmed();
        wipe(m_promptAnswers);
        startSsh();
        return;
    }
    if (m_ssh)
        m_ssh->answerPrompts(m_promptAnswers);
    wipe(m_promptAnswers);
}

void TerminalPage::cancelPrompts()
{
    showLocalText(QStringLiteral("^C\n"));
    wipe(m_promptLine);
    wipe(m_promptAnswers);
    if (m_promptPurpose == PromptPurpose::Authentication && m_ssh) {
        m_inputMode = InputMode::Idle;
        m_ssh->cancelPrompts();
        return;
    }
    handleSshDisconnected(QStringLiteral("Login cancelled."), false);
}

TerminalPage::TerminalPage(StreamConnection *connection, const TerminalAppearance &appearance,
                           QWidget *parent)
    : QWidget(parent), m_stream(connection), m_appearance(appearance)
{
    m_stream->setParent(this);
    // Telnet, Rlogin and RSH cross the network as they are; the rest
    // (serial ports, Windows' local consoles) stay on this computer.
    if (qobject_cast<TelnetConnection *>(m_stream))
        m_connectionInfo = unencryptedConnectionInfo(QStringLiteral("Telnet"));
    else if (qobject_cast<RServiceConnection *>(m_stream))
        m_connectionInfo = unencryptedConnectionInfo(QStringLiteral("Rlogin / RSH"));
    else
        m_connectionInfo = localConnectionInfo(m_stream->description());
    createTerminal();
    m_terminal->setFlowControlEnabled(false);
    connect(m_terminal, &QTermWidget::sendData, this, &TerminalPage::handleTerminalInput);
    connect(m_terminal, &QTermWidget::terminalSizeChanged, this, [this](int lines, int columns) {
        m_stream->resize(columns, lines);
    });
    m_terminal->startTerminalTeletype();
    connect(m_stream, &StreamConnection::connected, this, [this] {
        m_inputMode = InputMode::Remote;
        m_wasConnected = true;
        m_endedBar->hide();
        m_stream->resize(m_terminal->screenColumnsCount(), m_terminal->screenLinesCount());
        emit statusMessage({}); // connected: an earlier disconnect reason is old news
        runLoginScript();
    });
    connect(m_stream, &StreamConnection::dataReceived, this, [this](const QByteArray &data) {
        m_streamLastData.start();
        if (!m_streamWorksNow) {
            // The server answered: tries start again at the next drop.
            m_streamWorksNow = m_streamWorked = true;
            m_reconnector.worked();
            qInfo("Connection: %s works", qUtf8Printable(m_stream->description()));
        }
        logOutput(data);
        if (m_automation)
            m_automation->feed(data);
        const auto shown = highlight(data);
        m_terminal->receiveData(shown.constData(), static_cast<int>(shown.size()));
        if (m_behaviour.markActivity)
            emit activity();
    });
    connect(m_stream, &StreamConnection::disconnected, this, &TerminalPage::handleStreamDisconnected);
    startStream();
}

QMessageBox *TerminalPage::openLinkQuestion(const QUrl &url, QWidget *parent)
{
    auto *box = new QMessageBox(QMessageBox::Question, QStringLiteral("Open Link"),
                                QStringLiteral("Open this %1: link with its program on this computer?")
                                    .arg(url.scheme().toLower()),
                                QMessageBox::NoButton, parent);
    box->setInformativeText(url.toDisplayString());
    box->addButton(QStringLiteral("Open"), QMessageBox::AcceptRole);
    box->setDefaultButton(box->addButton(QMessageBox::Cancel));
    return box;
}

TerminalPage::LinkAction TerminalPage::linkAction(const QUrl &url, bool localSession)
{
    const QString scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("http") || scheme == QStringLiteral("https") || scheme == QStringLiteral("ftp")
        || scheme == QStringLiteral("mailto"))
        return LinkAction::Open;
    if ((url.isLocalFile() || scheme == QStringLiteral("file")) && !localSession)
        return LinkAction::Refuse;
    return LinkAction::Ask;
}

void TerminalPage::setStreamReconnect(const ReconnectOptions &options)
{
    m_streamReconnect = options;
    if (m_stream && options.autoReconnect == 1)
        m_stream->setDeadNetworkSeconds(DeadNetworkSeconds);
}

void TerminalPage::startStream()
{
    m_streamWorksNow = false;
    m_inputMode = InputMode::Idle;
    resetTerminalModes(); // nothing left from the last connection
    m_endedBar->hide();
    if (m_stream->announcesStart())
        showLocalText(QStringLiteral("Connecting: %1…\n").arg(m_stream->description()));
    m_stream->open();
}

void TerminalPage::handleStreamDisconnected(const QString &reason, bool error)
{
    m_stream->close();
    m_inputMode = InputMode::Closed;
    resetTerminalModes();
    showLocalText(QStringLiteral("\x1b[0m\n\x1b[1%1m%2\x1b[0m\nPress Enter to reconnect, or Esc to close the tab.\n")
                      .arg(error ? QStringLiteral(";31") : QString(), reason));
    m_endedBar->setMessage(QStringLiteral("Disconnected: %1").arg(m_stream->description()), reason,
                           error);
    m_endedBar->show();
    emit statusMessage(QStringLiteral("%1: %2").arg(m_stream->description(), reason));
    // Telnet and Rlogin end a logout the same way as a reset: an error
    // counts as a drop, and so does a close after a quiet while (a dead
    // network found by the probes of setStreamReconnect looks like a close
    // on Windows); a logout's text comes right before its close.
    const bool quiet = m_streamReconnect.autoReconnect == 1 && !error && m_streamWorksNow && m_streamLastData.isValid()
                       && m_streamLastData.elapsed() >= QuietCloseSeconds * 1000;
    qInfo("Connection: %s ended%s: %s", qUtf8Printable(m_stream->description()),
          error ? " (error)" : quiet ? " (after a quiet while: counted as a drop)" : "", qUtf8Printable(reason));
    // Only once a connection of this tab worked.
    const auto &policy = m_streamReconnect;
    if (policy.autoReconnect != 1 || !(error || quiet) || !m_streamWorked)
        return;
    const QString attempt = m_reconnector.retry(policy, this, m_stream->description(), [this] {
        if (m_inputMode == InputMode::Closed)
            startStream();
    });
    if (!attempt.isEmpty())
        showLocalText(QStringLiteral("Reconnecting in %1 s (%2)…\n").arg(policy.delay).arg(attempt));
}

bool TerminalPage::hasEnded() const
{
    return m_endedBar && m_endedBar->isOffered();
}

// After a session ended: Enter or the bar's Reconnect button.
void TerminalPage::reconnect()
{
    if (m_inputMode != InputMode::Closed)
        return;
    showLocalText(QStringLiteral("\n"));
    if (m_stream)
        startStream();
    else if (!m_ssh)
        startSsh();
}

void TerminalPage::handleSshDisconnected(const QString &reason, bool error)
{
    if (m_ssh) {
        m_ssh->deleteLater();
        m_ssh = nullptr;
    }
    if (m_jumpChain) {
        m_jumpChain->disconnect(this);
        m_jumpChain->deleteLater();
        m_jumpChain = nullptr;
    }
    if (m_sftpPanel)
        m_sftpPanel->setSession(nullptr);
    m_inputMode = InputMode::Closed;
    resetTerminalModes();
    // Reset attributes, then show the reason in bold (red for errors).
    showLocalText(QStringLiteral("\x1b[0m\n\x1b[1%1m%2\x1b[0m\nPress Enter to reconnect, or Esc to close the tab.\n")
                      .arg(error ? QStringLiteral(";31") : QString(), reason));
    m_endedBar->setMessage(QStringLiteral("Disconnected from %1").arg(m_sshSettings.host), reason,
                           error);
    m_endedBar->show();
    emit statusMessage(QStringLiteral("%1: %2").arg(m_sshSettings.host, reason));

    // A dropped connection (not a failed login or a clean logout) reconnects
    // by itself when enabled.
    const auto &policy = m_sshSettings.reconnect;
    if (policy.autoReconnect != 1 || !error || !m_wasConnected)
        return;
    const QString attempt = m_reconnector.retry(policy, this, m_sshSettings.host, [this] {
        if (m_inputMode == InputMode::Closed && !m_ssh)
            startSsh();
    });
    if (!attempt.isEmpty())
        showLocalText(QStringLiteral("Reconnecting in %1 s (%2)…\n").arg(policy.delay).arg(attempt));
}

// Starts or stops an asciinema recording of this tab, in the log folder.
void TerminalPage::setRecording(bool on)
{
    if (!on) {
        if (m_recorder)
            emit statusMessage(QStringLiteral("Recording saved: %1")
                                   .arg(QDir::toNativeSeparators(m_recorder->path())));
        m_recorder.reset();
        return;
    }
    if (m_recorder)
        return;
    const auto path = SessionLogs::newPath(sessionLogFolder(m_logging), m_logName, QStringLiteral("cast"));
    auto recorder = std::make_unique<CastRecorder>();
    QString error;
    if (!recorder->start(path, m_terminal->screenColumnsCount(), m_terminal->screenLinesCount(),
                         m_logName, &error)) {
        emit statusMessage(QStringLiteral("Cannot record to %1: %2")
                               .arg(QDir::toNativeSeparators(path), error));
        return;
    }
    m_recorder = std::move(recorder);
}

// A recording that could not be written stopped itself: say so.
void TerminalPage::checkRecording()
{
    if (!m_recorder || m_recorder->isRecording())
        return;
    emit statusMessage(QStringLiteral("Recording stopped: %1 (%2)")
                           .arg(m_recorder->failure(), QDir::toNativeSeparators(m_recorder->path())));
    m_recorder.reset();
}

bool TerminalPage::isRecording() const
{
    return m_recorder != nullptr;
}

void TerminalPage::setLogging(const LoggingPreferences &preferences, const QString &name)
{
    const bool startRecording = preferences.record && !m_logging.record;
    const bool stopRecording = !preferences.record && m_logging.record;
    m_logging = preferences;
    m_logName = name;
    if (startRecording || stopRecording)
        setRecording(startRecording);
    if (!preferences.enabled) {
        delete m_log;
        m_log = nullptr;
        return;
    }
    if (m_log)
        return;
    openLog();
}

QString TerminalPage::logPath() const
{
    return m_log ? QFileInfo(*m_log).absoluteFilePath() : QString();
}

void TerminalPage::openLog()
{
    const QString folder = sessionLogFolder(m_logging);
    QDir().mkpath(folder);
    const auto path = SessionLogs::newPath(folder, m_logName, QStringLiteral("log"));
    m_log = new QFile(path, this);
    if (!m_log->open(QIODevice::Append)) {
        emit statusMessage(QStringLiteral("Cannot write the session log %1")
                               .arg(QDir::toNativeSeparators(path)));
        delete m_log;
        m_log = nullptr;
        return;
    }
    m_logAtLineStart = true;
    emit logStarted();
}

void TerminalPage::logOutput(const QByteArray &data)
{
    if (m_recorder) {
        m_recorder->output(data);
        checkRecording();
    }
    if (!m_log)
        return;
    QByteArray text = data;
    if (m_logging.plainText) {
        // Escape sequences (colours, cursor movement, window titles) and
        // carriage returns make a log unreadable in a text editor.
        static const QRegularExpression escapes(QStringLiteral(
            "\x1b\\[[0-?]*[ -/]*[@-~]|\x1b\\][^\x07\x1b]*(?:\x07|\x1b\\\\)|\x1b[()][0-9A-Za-z]|\x1b[@-Z\\\\-_=>]|\r|\x07"));
        text = QString::fromUtf8(text).remove(escapes).toUtf8();
    }
    if (m_logging.timestamps) {
        QByteArray stamped;
        for (const char c : std::as_const(text)) {
            if (m_logAtLineStart) {
                stamped += QDateTime::currentDateTime()
                               .toString(QStringLiteral("[HH:mm:ss] "))
                               .toUtf8();
                m_logAtLineStart = false;
            }
            stamped += c;
            if (c == '\n')
                m_logAtLineStart = true;
        }
        text = stamped;
    }
    m_log->write(text);
    m_log->flush();
    // On in a new file, so that this part can go one day.
    if (const qint64 part = SessionLogs::partBytes(m_logging.maxTotalMb); part > 0 && m_log->size() >= part) {
        delete std::exchange(m_log, nullptr);
        openLog();
    }
}

void TerminalPage::setHighlightRules(const QList<HighlightRule> &rules)
{
    m_highlights.clear();
    for (const auto &rule : rules) {
        if (!rule.enabled)
            continue;
        QRegularExpression expression(
            rule.pattern, rule.caseSensitive ? QRegularExpression::NoPatternOption
                                             : QRegularExpression::CaseInsensitiveOption);
        if (!expression.isValid())
            continue;
        QByteArray start = QStringLiteral("\x1b[38;2;%1;%2;%3m")
                               .arg(rule.color.red())
                               .arg(rule.color.green())
                               .arg(rule.color.blue())
                               .toLatin1();
        if (rule.bold)
            start += "\x1b[1m";
        m_highlights.append({expression, start});
    }
}

// Colours rule matches in plain text, leaving escape sequences alone. Full
// screen programs (the alternate screen: vim, top, less) are not touched.
QByteArray TerminalPage::highlight(const QByteArray &data)
{
    if (m_highlights.isEmpty())
        return data;
    const QString text = m_decoder.decode(data);
    static const QRegularExpression escape(QStringLiteral(
        "\x1b\\[[0-?]*[ -/]*[@-~]|\x1b\\][^\x07\x1b]*(?:\x07|\x1b\\\\)|\x1b."));
    QByteArray result;
    qsizetype position = 0;
    auto addText = [&](const QString &plain) {
        if (m_alternateScreen) {
            result += plain.toUtf8();
            return;
        }
        // Mark the characters covered by the first matching rule.
        QList<int> owner(plain.size(), -1);
        for (int index = 0; index < m_highlights.size(); ++index) {
            auto matches = m_highlights[index].expression.globalMatch(plain);
            while (matches.hasNext()) {
                const auto match = matches.next();
                for (qsizetype c = match.capturedStart(); c < match.capturedEnd(); ++c) {
                    if (owner[c] < 0)
                        owner[c] = index;
                }
            }
        }
        // Written in whole stretches: an emoji is two QChars, and each half on
        // its own is lost in UTF-8 (0.7.1 and before, no. 133).
        int current = -1;
        for (qsizetype start = 0; start < plain.size();) {
            qsizetype end = start + 1;
            while (end < plain.size() && owner[end] == owner[start])
                ++end;
            if (current >= 0)
                result += "\x1b[39;22m";
            current = owner[start];
            if (current >= 0)
                result += m_highlights[current].start;
            result += QStringView(plain).sliced(start, end - start).toUtf8();
            start = end;
        }
        if (current >= 0)
            result += "\x1b[39;22m";
    };
    auto matches = escape.globalMatch(text);
    while (matches.hasNext()) {
        const auto match = matches.next();
        addText(text.mid(position, match.capturedStart() - position));
        const auto sequence = match.captured();
        if (sequence == QStringLiteral("\x1b[?1049h") || sequence == QStringLiteral("\x1b[?1047h")
            || sequence == QStringLiteral("\x1b[?47h"))
            m_alternateScreen = true;
        else if (sequence == QStringLiteral("\x1b[?1049l") || sequence == QStringLiteral("\x1b[?1047l")
                 || sequence == QStringLiteral("\x1b[?47l"))
            m_alternateScreen = false;
        result += sequence.toUtf8();
        position = match.capturedEnd();
    }
    addText(text.mid(position));
    return result;
}

void TerminalPage::typeText(const QString &text)
{
    m_terminal->sendText(text);
    m_terminal->setFocus();
}

void TerminalPage::sendInput(const QByteArray &data)
{
    if (m_stream && m_inputMode == InputMode::Remote)
        m_stream->write(data);
    else if (m_ssh && m_inputMode == InputMode::Remote)
        m_ssh->write(data);
    else if (!m_stream && !m_ssh && m_sshSettings.host.isEmpty())
        m_terminal->sendText(QString::fromUtf8(data));
}

void TerminalPage::setAutomation(const QList<LoginStep> &script, const QList<OutputTrigger> &triggers,
                                 const AutomationPreferences &preferences,
                                 const QHash<QString, QString> &values)
{
    if (!m_automation) {
        m_automation = new AutomationRunner([this](const QByteArray &data) { sendInput(data); }, this);
        connect(m_automation, &AutomationRunner::status, this, &TerminalPage::statusMessage);
        connect(m_automation, &AutomationRunner::notify, this, &TerminalPage::automationNotice);
        connect(m_automation, &AutomationRunner::markTab, this, &TerminalPage::automationMark);
        connect(m_automation, &AutomationRunner::beep, this, [] { QApplication::beep(); });
        connect(m_automation, &AutomationRunner::scriptFinished, this, &TerminalPage::loggedOn);
    }
    m_automation->configure(script, triggers, preferences, values);
    // A local program is running already.
    if (!m_ssh && !m_stream && m_sshSettings.host.isEmpty())
        QTimer::singleShot(0, this, &TerminalPage::runLoginScript);
}

void TerminalPage::runLoginScript()
{
    if (!m_automation || !m_automation->hasScript()) {
        emit loggedOn();
        return;
    }
    m_automation->start();
}

void TerminalPage::stopLoginScript()
{
    if (m_automation)
        m_automation->stop(QStringLiteral("Login script stopped."));
}

void TerminalPage::setMultiExecTarget(bool on)
{
    m_multiExecTarget = on;
    m_multiExecBar->setVisible(on);
}

void TerminalPage::setZoomSteps(int steps)
{
    m_terminal->setTerminalFont(m_appearance.font());
    for (int step = 0; step < steps; ++step)
        m_terminal->zoomIn();
}
