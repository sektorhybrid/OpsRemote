// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "tunnels.h"

#include <QAbstractButton>
#include <QFrame>
#include <QLineEdit>
#include <QPointer>
#include <QWidget>

class ElidedComboBox;
class QAction;
class QCheckBox;
class QComboBox;
class QGridLayout;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;

// A port as a plain text field, like the fields beside it (a number box has
// its own shape in every style). Reports only ports that exist.
class PortField final : public QLineEdit
{
    Q_OBJECT

public:
    PortField(const QString &name, QWidget *parent);
    int value() const { return m_value; }
    void setValue(int value);
    // Not needed for this kind: greyed, with a word instead.
    void setUnused(const QString &instead);

signals:
    void valueChanged(int value);

private:
    int m_value = 0;
};

// An "i" in a circle: explains what is beside it, on hover or with a click.
class InfoIcon final : public QAbstractButton
{
    Q_OBJECT

public:
    explicit InfoIcon(QWidget *parent);
    void setInfo(const QString &html);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
};

// One box of the route: a title with its info, the fields, and a strip at the
// bottom for the status (✓ ok, … working, ✕ problem: a shape as well as a
// colour) and, below it, what more there is to say. Both lines are always
// there, so nothing moves and the boxes stay level.
class TunnelCard : public QFrame
{
    Q_OBJECT

public:
    enum class Level { None, Ok, Working, Problem };

    explicit TunnelCard(QWidget *parent);
    void setHead(const QString &icon, const QString &title);
    QVBoxLayout *body() const { return m_body; }
    void setStatus(Level level, const QString &text, const QString &more = QString());
    void setInfo(const QString &html) { m_info->setInfo(html); }

protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void applyFonts();
    void showStatus();
    QVBoxLayout *m_body = nullptr;
    QLabel *m_icon = nullptr;
    QLabel *m_title = nullptr;
    InfoIcon *m_info = nullptr;
    QFrame *m_strip = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_more = nullptr;
    Level m_level = Level::None;
    QString m_statusText;
    QString m_moreText;
};

// The first and the last box: the same rows for every kind of forward, so
// that the boxes line up. Fields a kind does not need are greyed.
class TunnelEndCard final : public TunnelCard
{
    Q_OBJECT

public:
    explicit TunnelEndCard(QWidget *parent);
    // Where programs connect: who may, and the port.
    void showListening(const PortForward &forward, bool onServer);
    // What is reached: one host and port, a socket, or anything (reaches).
    void showTarget(const PortForward &forward);
    void showAnything();
    // Something to know before the start; usually nothing.
    void setWarning(const QString &text);

    QLabel *topLabel = nullptr;
    QComboBox *openTo = nullptr;
    QLineEdit *reaches = nullptr;
    QLabel *addressLabel = nullptr;
    QLineEdit *address = nullptr;
    PortField *port = nullptr;

private:
    void setFields(bool listening, const QString &label, const QString &text, bool editable);
    QLabel *m_warning = nullptr;
};

// The line between two boxes: solid for SSH (encrypted), dashed for plain
// TCP; the arrow shows which way connections are made; coloured by state.
class TunnelLink final : public QWidget
{
    Q_OBJECT

public:
    explicit TunnelLink(bool encrypted, QWidget *parent);
    void setTexts(const QString &above, const QString &below, bool leftward);
    void setLevel(TunnelCard::Level level);
    QSize minimumSizeHint() const override;
    QSize sizeHint() const override { return minimumSizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QFont smallFont() const;
    QString m_above;
    QString m_below;
    bool m_encrypted = true;
    bool m_leftward = false;
    TunnelCard::Level m_level = TunnelCard::Level::None;
};

// The selected tunnel, edited along its route. Every change is reported
// with edited() at once (the window saves it).
class TunnelEditor final : public QWidget
{
    Q_OBJECT

public:
    // What is known of the password of a server of the tunnel's own.
    enum class PasswordState { None, Kept, Saved };

    TunnelEditor(TunnelsWindow::SessionChoices sessions, NewEntry::SessionMaker makeSession,
                 TunnelsWindow::ServerDescriber describer, QWidget *parent = nullptr);

    void setTunnel(const SavedTunnel &tunnel);
    SavedTunnel tunnel() const { return m_tunnel; }
    // The running state, shown on the boxes.
    void setRunner(const TunnelRunner *runner);
    void setPasswordState(PasswordState state);
    // Results of "Run Checks", for the forward shown.
    void setCheck(int card, TunnelCard::Level level, const QString &text, const QString &more = QString());
    int currentForward() const { return m_forward; }
    enum Card { Here = 0, Server = 1, Target = 2 };
    // Where the last box begins: what is above it lines up with it.
    int lastBoxLeft(const QWidget *in) const;
    void editName();

signals:
    void edited(const SavedTunnel &tunnel);
    // Changed while running: applies when the tunnel starts again.
    void restartNeeded(bool needed);
    // Typed into the password field (never part of the tunnel itself).
    void passwordTyped(const QString &password);
    void forgetPasswordRequested();
    void checksRequested(int forward);
    void scanRequested(const QString &host);

protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    // A click beside the panel, or Escape, closes More Options.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void showMore(bool on);
    void kindChosen(PortForward::Type type);
    void showInfo();
    void fitKinds();
    void buildTop(QGridLayout *grid);
    void buildServerCard();
    void buildMore();
    void connectFields();
    void rebuild();
    void showServers();
    void showServer();
    void showRoute();
    // stale: the results of the last checks no longer apply.
    void changed(bool structure, bool stale = true);
    void updateTexts();
    void updateSummary(const TunnelServerInfo &server);
    void showWholeOnHover();
    void evenHeights();
    void addForward();
    void removeForward(int index);
    void serverChosen(int index);
    void addressEdited();
    PortForward &forward() { return m_tunnel.forwards[m_forward]; }
    bool ownServer() const;

    TunnelsWindow::SessionChoices m_sessions;
    NewEntry::SessionMaker m_makeSession;
    TunnelsWindow::ServerDescriber m_describer;
    SavedTunnel m_tunnel;
    QString m_ownAddress; // kept while a session is chosen, to go back to
    int m_forward = 0;
    QPointer<const TunnelRunner> m_runner;

    QLineEdit *m_name = nullptr;
    QListWidget *m_forwardList = nullptr;
    QToolButton *m_addForward = nullptr;
    QToolButton *m_removeForward = nullptr;
    QFrame *m_forwardBox = nullptr;
    QComboBox *m_kind = nullptr;
    InfoIcon *m_kindInfo = nullptr;
    QCheckBox *m_autoStart = nullptr;
    QCheckBox *m_reconnect = nullptr;

    TunnelEndCard *m_here = nullptr;
    TunnelCard *m_serverCard = nullptr;
    TunnelEndCard *m_there = nullptr;
    TunnelLink *m_toServer = nullptr;
    TunnelLink *m_beyond = nullptr;

    QVBoxLayout *m_serverRow = nullptr;
    ElidedComboBox *m_server = nullptr;
    QList<QPair<QString, QString>> m_listed; // the sessions m_server lists
    QLineEdit *m_address = nullptr;
    PortField *m_sshPort = nullptr;
    QComboBox *m_logOn = nullptr;
    QStackedWidget *m_logOnFields = nullptr; // by SavedTunnel::LogOn
    QLineEdit *m_key = nullptr;
    QPushButton *m_browse = nullptr;
    QLineEdit *m_password = nullptr;
    QAction *m_forget = nullptr;

    QLabel *m_summary = nullptr;
    QLineEdit *m_command = nullptr;
    QPushButton *m_open = nullptr;
    QFrame *m_more = nullptr;
    QPushButton *m_moreButton = nullptr;
    QLineEdit *m_jumps = nullptr;
    QCheckBox *m_reuseTab = nullptr;
    QLineEdit *m_wakeMac = nullptr;
    QSpinBox *m_wait = nullptr;
    struct Check
    {
        TunnelCard::Level level = TunnelCard::Level::None;
        QString text;
        QString more;
    };
    Check m_checks[3];
    bool m_updating = false;
};
