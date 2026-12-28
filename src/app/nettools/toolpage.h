// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "toolplace.h"

#include <QHash>
#include <QList>
#include <functional>
#include <memory>
#include <QPair>
#include <QTreeWidget>
#include <QVariant>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QVBoxLayout;

// A results table: whole rows, readable colours for
// good, doubtful and bad.
class ToolTable final : public QTreeWidget
{
    Q_OBJECT

public:
    enum class Mark { None, Good, Doubtful, Bad, Quiet };

    ToolTable(const QStringList &columns, const QList<int> &widths, QWidget *parent);
    // Full (Preferences → Tools → Limits): the item is not in the table.
    QTreeWidgetItem *add(const QStringList &cells, Mark mark = Mark::None, int markedColumn = -1);
    // For checks that end in any order: the line comes after those with the same
    // or a smaller order. The last cell is also its tooltip; the second is marked.
    void addInOrder(QList<int> &orders, int order, const QStringList &cells, Mark mark);
    static void mark(QTreeWidgetItem *item, int column, Mark mark);
    void keepNewest() { m_newest = true; } // full: the first lines go
    bool full() const { return m_limit > 0 && topLevelItemCount() >= m_limit; }
    int limit() const { return m_limit; }
    void setLimit(int rows) { m_limit = rows; }
    qint64 leftOut() const { return m_leftOut; }
    bool keepsNewest() const { return m_newest; }
    // Emptied. Not a connection to the model's reset: that one also comes while
    // the table is destroyed, when its own members are gone.
    void reset() override;

protected:
    void changeEvent(QEvent *event) override;

private:
    static void paint(QTreeWidgetItem *item, int column, const QWidget *widget);

    int m_limit;
    qint64 m_leftOut = 0;
    bool m_newest = false;
    std::unique_ptr<QTreeWidgetItem> m_spare; // the last one left out
};

// Sorts by number where a cell holds one ("12 ms", port 443).
class ToolItem final : public QTreeWidgetItem
{
public:
    using QTreeWidgetItem::QTreeWidgetItem;
    bool operator<(const QTreeWidgetItem &other) const override;
};

// The last measurements as a line, with gaps where an answer was lost.
class ToolGraph final : public QWidget
{
    Q_OBJECT

public:
    explicit ToolGraph(QWidget *parent);
    void add(double value); // below 0: lost
    void clear();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QList<double> m_values;
};

// One tool of Network Tools: its form and its results. The window around it
// shows the title, where it runs, the status and Copy and Save.
class ToolPage : public QWidget
{
    Q_OBJECT

public:
    // From this computer only; through a server's connection; by a server's
    // own programs.
    enum class Runs { Here, Connection, Programs };
    struct About
    {
        QString id;
        QString title; // the programs operators know it by: "mtr, traceroute"
        QString what;  // in words: "path and loss"; empty when the title says it
        QString hint;
        QString words; // more to find it by
        Runs runs = Runs::Here;
        bool text = false; // a text tool: a file and a kind instead of a port and an IP version
    };
    // How the tool stands; the status panel's sign and colour (statuspanel.h).
    enum class Mood { Ready, Running, Good, Doubtful, Bad, Question };
    // A button beside a status.
    struct Action
    {
        QString text;
        std::function<void()> run;
    };
    // Whether the tool works where it runs now.
    struct Fitness
    {
        bool works = true;
        QString headline; // does not work: why
        QString detail;   // what it needs
        QString command;  // that installs it
        QString instead;  // works, with another program than the best one
    };

    ToolPage(const About &about, ToolPlace *place, QWidget *parent);

    const About &about() const { return m_about; }
    // Into the main field, in the tools that ask about a host.
    virtual void setHost(const QString &host);
    virtual Fitness fitness() const { return {}; }
    // All tables and texts, for tests.
    virtual QString report() const;
    virtual bool running() const { return m_run != nullptr; }
    // OpsRemote's own word on the tool, not the tool's results.
    QString status() const { return (m_status + QLatin1Char(' ') + limitNote()).trimmed(); }
    // For the name of a saved file: the tool, what it was about, and the
    // server it ran from.
    QStringList nameParts() const;
    bool statusIsProblem() const { return m_mood == Mood::Bad; }
    Mood mood() const { return m_question ? Mood::Question : m_mood; }
    QString headline() const;
    QString detail() const;
    QList<Action> actions();
    void toggle();
    virtual void stop(); // by the user, or with the window
    // The place changed or its programs became known.
    void placeChanged();
    // All fields are there: what they hold now is their default.
    void ready();

signals:
    void statusChanged();
    void runningChanged();
    void lookUpWanted(const QString &name); // in the DNS lookup

protected:
    virtual void start() = 0;
    // The run ended (also before its time): last words, if any.
    virtual void ended(bool stopped) { Q_UNUSED(stopped); }
    virtual void updatePlace() {}

    // Everything a run needs is a child of what this returns; stopping
    // deletes it. Ends a run under way first.
    QObject *begin(const QString &status);
    void finish(const QString &status, bool problem = false) { finish(status, problem ? Mood::Bad : Mood::Good); }
    void finish(const QString &status, Mood mood);
    // The first sentence is the headline. problem: Bad; else Running or Good.
    void setStatus(const QString &status, bool problem = false);
    // again: with a button to start once more.
    void setStatus(const QString &status, Mood mood, bool again = false);
    // Asks in the status panel; the answer comes once, "no" also when the
    // run ends without one.
    void ask(const QString &headline, const QString &detail, const QString &yes, const std::function<void(bool)> &answer);

    // The top part, the same in every tool; what a tool does not use is there
    // in grey. key: the field's name (object name).
    //   Host:    [main field          ] Port: [    ] [IP version] [Start]
    //   File:    [main field          ] [Browse…]    [kind      ] [Start]
    //            options …                                        [More…]
    // A click on More… opens its rows below; it is marked while one of their
    // fields is not at its default.
    QLineEdit *mainEdit(const char *key, const QString &label, const QString &placeholder, const QString &text = {});
    QLineEdit *mainHost(const char *key = "host", const QString &label = QStringLiteral("Host:"), const QString &placeholder = QStringLiteral("host name or IP address"));
    QComboBox *mainList(const char *key, const QString &label); // can be typed in
    QHBoxLayout *mainPlace(const QString &label);
    // usual: what it holds until the user says otherwise; 0: must be typed.
    QSpinBox *usePort(int usual, const QString &tip = {});
    void setUsualPort(int usual); // the user's own port stays
    int usualPort() const { return m_usualPort; }
    // The port of the URL in the main field, both ways.
    void usePortOfUrl();
    QComboBox *useFamily();
    // Its file goes into the main field and is read.
    void useBrowse(const QString &title);
    QComboBox *useKind(const char *key, const QList<QPair<QString, QVariant>> &entries);
    QHBoxLayout *options();
    QHBoxLayout *moreRow();
    // A label before the options, and a row of its own below them, always
    // there; both labels stand under that of the main field.
    QLabel *optionsLabel();
    QHBoxLayout *secondOptions(QLabel **label);
    // The main button says what the tool does, and "Stop" while it runs.
    void setStartText(const QString &text);
    void startsAtOnce() { m_stops = false; } // nothing to stop

    // Form pieces, for the options and for rows below the top part.
    QHBoxLayout *addRow();
    QLabel *addLabel(QHBoxLayout *row, const QString &text, QWidget *buddy = nullptr);
    QLineEdit *addEdit(QHBoxLayout *row, const char *key, const QString &label, const QString &placeholder, const QString &text = {});
    QComboBox *addCombo(QHBoxLayout *row, const char *key, const QString &label, const QList<QPair<QString, QVariant>> &entries);
    QSpinBox *addSpin(QHBoxLayout *row, const char *key, const QString &label, int from, int to, int value, const QString &suffix = {});
    QCheckBox *addCheck(QHBoxLayout *row, const char *key, const QString &text, bool on, const QString &tip = {});
    // At the end of a row, as wide as the main button above it.
    QPushButton *addSideButton(QHBoxLayout *row, const char *key, const QString &text);
    QPushButton *addButton(QHBoxLayout *row, const char *key, const QString &text, const QString &tip = {});
    ToolTable *addTable(const QStringList &columns, const QList<int> &widths, int stretch = 1);
    QPlainTextEdit *addText(const char *key, bool readOnly, int stretch = 1);
    QVBoxLayout *body() const { return m_layout; }
    ToolPlace *place() const { return m_place; }
    // The host in the main field, cleaned; empty with the status set when it
    // is none.
    QString host();
    // The same with the port. "host:port" and "https://host/" are understood:
    // the port goes into its own field.
    bool hostAndPort(QString *host, quint16 *port);
    // What a text tool works on: the file in the main field, else the box.
    bool content(const QPlainTextEdit *box, QByteArray *data);

    // Works with one of these programs, the first being the best.
    Fitness needs(const QStringList &programs, const QString &instead) const;

    void updateStart();
    void changeEvent(QEvent *event) override;

private:
    void answer(bool yes);
    // What is not all there, and why; empty when all is.
    QString limitNote() const;
    void makeTop();
    void sizeTop();
    void use(QWidget *widget, const char *key);
    void updateMore();

    About m_about;
    ToolPlace *m_place;
    QVBoxLayout *m_layout;   // of the results' card
    QVBoxLayout *m_controls; // of the top part's card
    QList<QPushButton *> m_sideButtons;
    QLabel *m_mainLabel, *m_portLabel = nullptr;
    QHBoxLayout *m_mainPlace, *m_optionsRow, *m_options;
    QLabel *m_optionsLabel = nullptr, *m_secondLabel = nullptr;
    QWidget *m_second = nullptr;
    QLineEdit *m_main = nullptr;
    QSpinBox *m_port = nullptr;
    QComboBox *m_choice;             // the IP version or the kind
    QPushButton *m_browse = nullptr, *m_start, *m_more;
    QWidget *m_moreRows;
    QHash<QWidget *, QVariant> m_defaults; // of the fields under More…
    int m_usualPort = 0;
    bool m_takesHost = false;
    bool m_stops = true;
    QString m_startText;
    QObject *m_run = nullptr;
    QString m_status;
    bool m_cut = false; // the server's program said more than is read
    Mood m_mood = Mood::Ready;
    bool m_again = false; // the status is about a try that can be made again
    std::function<void(bool)> m_question;
    QString m_questionText, m_questionDetail, m_questionYes;
    QList<QWidget *> m_outputs;
    QString m_ranFrom; // where the results come from
};

QString millisecondsText(double milliseconds);

// The pages, by the file they are in.
namespace ToolPages {
ToolPage *ping(ToolPlace *place, QWidget *parent);          // reachpages.cpp
ToolPage *path(ToolPlace *place, QWidget *parent);
ToolPage *portScan(ToolPlace *place, QWidget *parent);
ToolPage *largestPacket(ToolPlace *place, QWidget *parent);
ToolPage *devices(ToolPlace *place, QWidget *parent);
ToolPage *wakeOnLan(ToolPlace *place, QWidget *parent);
ToolPage *dnsLookup(ToolPlace *place, QWidget *parent);     // namepages.cpp
ToolPage *whois(ToolPlace *place, QWidget *parent);
ToolPage *myAddresses(ToolPlace *place, QWidget *parent);
ToolPage *subnet(ToolPlace *place, QWidget *parent);
ToolPage *certificate(ToolPlace *place, QWidget *parent);   // servicepages.cpp
ToolPage *sshServer(ToolPlace *place, QWidget *parent);
ToolPage *mailDomain(ToolPlace *place, QWidget *parent);
ToolPage *timeServer(ToolPlace *place, QWidget *parent);
ToolPage *snmp(ToolPlace *place, QWidget *parent);
ToolPage *httpRequest(ToolPlace *place, QWidget *parent);   // transferpages.cpp
ToolPage *rawConnection(ToolPlace *place, QWidget *parent);
ToolPage *download(ToolPlace *place, QWidget *parent);
ToolPage *bandwidth(ToolPlace *place, QWidget *parent);
ToolPage *openPorts(ToolPlace *place, QWidget *parent);     // computerpages.cpp
ToolPage *routes(ToolPlace *place, QWidget *parent);
ToolPage *passwords(ToolPlace *place, QWidget *parent);     // textpages.cpp
ToolPage *hashes(ToolPlace *place, QWidget *parent);
ToolPage *encodings(ToolPlace *place, QWidget *parent);
ToolPage *tokens(ToolPlace *place, QWidget *parent);
ToolPage *timeStamps(ToolPlace *place, QWidget *parent);
}
