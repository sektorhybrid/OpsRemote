// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "toolplace.h"

#include <QHash>
#include <QList>
#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QStackedWidget;
class QTimer;
class StatusPanel;
class ToolPage;

// Tools → Network Tools: the tools in groups at the left (toolpage.h: one
// page each), the chosen one at the right, run on this computer or from the
// server of an open SSH session.
class NetworkToolsWindow final : public QWidget
{
    Q_OBJECT

public:
    // An open SSH session tools can run from.
    struct Server
    {
        SshSession *ssh = nullptr;
        QString name;
    };
    using Servers = std::function<QList<Server>()>;

    NetworkToolsWindow(Servers servers, QWidget *parent);

    // Puts a host in every tool's host field (e.g. the selected session's).
    void setHost(const QString &host);
    // Shows the port scanner with this host.
    void showPortScan(const QString &host);
    void showTool(const QString &id);
    ToolPage *page(const QString &id) const { return m_pages.value(id); }
    ToolPage *currentPage() const { return m_current; }
    // Runs the tools from the open session of this name; empty: from here.
    bool runFrom(const QString &name);
    bool checking() const { return m_place->checking(); } // what the server has
    // What the server lacks or has instead; empty when nothing.
    QString note() const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void addGroup(const QString &name);
    void addPage(ToolPage *page);
    void showCurrent();
    void filter(const QString &text);
    void listServers();
    void choosePlace(int index);
    void placeChanged();
    void updateList();
    void updateStatus();
    void sayBriefly(const QString &headline, const QString &detail, bool good);
    void applyFonts();

    Servers m_servers;
    ToolPlace *m_place;
    QLineEdit *m_search;
    QListWidget *m_list;
    QListWidgetItem *m_computerGroup = nullptr;
    QLabel *m_title, *m_hint;
    QLabel *m_fromLabel = nullptr;
    QComboBox *m_from;
    QStackedWidget *m_stack;
    StatusPanel *m_panel;
    QTimer *m_said; // until the tool's own status is shown again
    QHash<QString, ToolPage *> m_pages;
    ToolPage *m_current = nullptr;
    QString m_lost; // the server whose connection ended
    bool m_styling = false;
};
