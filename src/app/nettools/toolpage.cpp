// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "toolpage.h"
#include "tabactivity.h"
#include "../seethrough.h"

#include "growthlimits.h"

#include "accentbutton.h"
#include "elidedcombobox.h"
#include "filedialogs.h"
#include "lookchange.h"
#include "panelmenu.h"
#include "tablebox.h"

#include "toollogic.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QAbstractItemView>
#include <QComboBox>
#include <QEvent>
#include <QFile>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QMetaProperty>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace {

constexpr int MarkRole = Qt::UserRole + 40;
constexpr int GraphPoints = 120;
constexpr int CardMargin = 8;

// A grey area with round corners, as the status bar below it.
QFrame *newCard(QWidget *parent)
{
    auto *card = new QFrame(parent);
    SeeThrough::card(card, {.ground = QPalette::AlternateBase});
    return card;
}

QColor colourOf(ToolTable::Mark mark, const QPalette &palette)
{
    const bool dark = palette.color(QPalette::Base).lightness() < 128;
    switch (mark) {
    case ToolTable::Mark::Good: return QColor(dark ? 0x7ec87e : 0x1f7a2e);
    case ToolTable::Mark::Doubtful: return QColor(dark ? 0xf0b354 : 0x9a5b00);
    case ToolTable::Mark::Bad: return QColor(dark ? 0xff8a80 : 0xb3261e);
    case ToolTable::Mark::Quiet: return palette.color(QPalette::PlaceholderText);
    case ToolTable::Mark::None: break;
    }
    return {};
}

}

QString millisecondsText(double milliseconds)
{
    if (milliseconds < 0)
        return {};
    return QStringLiteral("%1 ms").arg(milliseconds, 0, 'f', milliseconds < 1 ? 2 : milliseconds < 10 ? 1 : 0);
}

// ---- ToolTable ----

ToolTable::ToolTable(const QStringList &columns, const QList<int> &widths, QWidget *parent) : QTreeWidget(parent), m_limit(Limits::load().tableRows)
{
    setHeaderLabels(columns);
    setRootIsDecorated(false);
    setAlternatingRowColors(true);
    setUniformRowHeights(true);
    for (int i = 0; i < widths.size(); ++i)
        setColumnWidth(i, widths[i]);
}

void ToolTable::reset()
{
    m_leftOut = 0;
    QTreeWidget::reset();
}

// A tooltip or a status longer than this helps nobody, and a long word in it
// holds up the window (longwords.h; labels cannot break elsewhere).
static QString shortened(const QString &text)
{
    constexpr qsizetype Most = 2000;
    return text.size() > Most ? text.left(Most) + QChar(0x2026) : text;
}

QTreeWidgetItem *ToolTable::add(const QStringList &cells, Mark which, int markedColumn)
{
    auto *item = new ToolItem(cells);
    if (full()) {
        ++m_leftOut;
        if (!m_newest) { // never seen: nothing more is done for it
            m_spare.reset(item);
            return item;
        }
        delete takeTopLevelItem(0);
    }
    for (int i = 0; i < cells.size(); ++i)
        item->setToolTip(i, shortened(cells[i]));
    addTopLevelItem(item);
    if (which != Mark::None) {
        for (int i = 0; i < columnCount(); ++i)
            if (markedColumn < 0 || i == markedColumn)
                mark(item, i, which);
    }
    return item;
}

void ToolTable::addInOrder(QList<int> &orders, int order, const QStringList &cells, Mark mark)
{
    const auto row = std::upper_bound(orders.cbegin(), orders.cend(), order) - orders.cbegin();
    orders.insert(row, order);
    auto *item = new ToolItem(cells);
    item->setToolTip(int(cells.size()) - 1, cells.constLast());
    insertTopLevelItem(int(row), item);
    ToolTable::mark(item, 1, mark);
}

void ToolTable::mark(QTreeWidgetItem *item, int column, Mark which)
{
    item->setData(column, MarkRole, int(which));
    if (item->treeWidget())
        paint(item, column, item->treeWidget());
}

void ToolTable::paint(QTreeWidgetItem *item, int column, const QWidget *widget)
{
    const auto colour = colourOf(Mark(item->data(column, MarkRole).toInt()), widget->palette());
    item->setData(column, Qt::ForegroundRole, colour.isValid() ? QVariant(QBrush(colour)) : QVariant());
}

void ToolTable::changeEvent(QEvent *event)
{
    QTreeWidget::changeEvent(event);
    if (event->type() != QEvent::PaletteChange)
        return;
    for (int row = 0; row < topLevelItemCount(); ++row)
        for (int column = 0; column < columnCount(); ++column)
            if (topLevelItem(row)->data(column, MarkRole).toInt() != 0)
                paint(topLevelItem(row), column, this);
}

bool ToolItem::operator<(const QTreeWidgetItem &other) const
{
    const int column = treeWidget() ? treeWidget()->sortColumn() : 0;
    const QString mine = text(column), theirs = other.text(column);
    const QHostAddress a(mine), b(theirs);
    if (a.protocol() == QAbstractSocket::IPv4Protocol && b.protocol() == QAbstractSocket::IPv4Protocol)
        return a.toIPv4Address() < b.toIPv4Address();
    static const QRegularExpression number(QStringLiteral("^\\d+(\\.\\d+)?"));
    const auto first = number.match(mine), second = number.match(theirs);
    if (first.hasMatch() && second.hasMatch() && first.captured().toDouble() != second.captured().toDouble())
        return first.captured().toDouble() < second.captured().toDouble();
    return QString::localeAwareCompare(mine, theirs) < 0;
}

// ---- ToolGraph ----

ToolGraph::ToolGraph(QWidget *parent) : QWidget(parent)
{
    setFixedHeight(110);
}

void ToolGraph::add(double value)
{
    m_values << value;
    if (m_values.size() > GraphPoints)
        m_values.removeFirst();
    update();
}

void ToolGraph::clear()
{
    m_values.clear();
    update();
}

void ToolGraph::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), palette().base());
    painter.setRenderHint(QPainter::Antialiasing);
    QColor faint = palette().color(QPalette::Text);
    faint.setAlphaF(0.12f);
    painter.setPen(faint);
    for (int i = 1; i < 4; ++i)
        painter.drawLine(0, height() * i / 4, width(), height() * i / 4);
    double top = 0;
    for (const double value : std::as_const(m_values))
        top = qMax(top, value);
    top = qMax(1.0, top * 1.15);
    const auto x = [this](qsizetype i) { return (double(i) + 0.5) * width() / GraphPoints; };
    const auto y = [this, top](double value) { return height() - 4 - value / top * (height() - 22); };
    const QColor lost = colourOf(ToolTable::Mark::Bad, palette());
    QPointF before;
    bool joined = false;
    for (qsizetype i = 0; i < m_values.size(); ++i) {
        if (m_values[i] < 0) {
            painter.setPen(QPen(lost, 2));
            painter.drawLine(QPointF(x(i), height() - 10), QPointF(x(i), height() - 2));
            joined = false;
            continue;
        }
        const QPointF point(x(i), y(m_values[i]));
        painter.setPen(QPen(markColour(palette(), palette().color(QPalette::Base)), 2));
        if (joined)
            painter.drawLine(before, point);
        else
            painter.drawPoint(point);
        before = point;
        joined = true;
    }
    painter.setPen(palette().color(QPalette::PlaceholderText));
    painter.drawText(rect().adjusted(6, 2, -6, -2), Qt::AlignTop | Qt::AlignLeft, millisecondsText(top));
}

// ---- ToolPage ----

ToolPage::ToolPage(const About &about, ToolPlace *place, QWidget *parent)
    : QWidget(parent), m_about(about), m_place(place)
{
    // Two cards, the same in every tool: what is asked, and what came of it.
    auto *cards = new QVBoxLayout(this);
    cards->setContentsMargins(0, 0, 0, 0);
    cards->setSpacing(7); // as between the window's other parts
    auto *controls = newCard(this), *results = newCard(this);
    m_controls = new QVBoxLayout(controls);
    m_layout = new QVBoxLayout(results);
    for (auto *inside : {m_controls, m_layout})
        inside->setContentsMargins(CardMargin, CardMargin, CardMargin, CardMargin);
    cards->addWidget(controls);
    cards->addWidget(results, 1);
    setObjectName(QStringLiteral("tool-") + about.id);
    makeTop();
}

QString ToolPage::report() const
{
    QStringList parts;
    for (const auto *output : m_outputs) {
        QString text;
        if (const auto *table = qobject_cast<const ToolTable *>(output))
            text = PanelMenu::text(table);
        else if (const auto *edit = qobject_cast<const QPlainTextEdit *>(output))
            text = edit->isReadOnly() ? PanelMenu::text(edit) : QString();
        if (!text.isEmpty())
            parts << text;
    }
    return parts.join(QStringLiteral("\n\n"));
}

QStringList ToolPage::nameParts() const
{
    // The first field that says it. Never what was typed into the text tools:
    // it can be a secret.
    QString about;
    for (const auto *field : findChildren<QWidget *>()) {
        static const QStringList names{QStringLiteral("host"), QStringLiteral("server"), QStringLiteral("domain"), QStringLiteral("query"),
                                       QStringLiteral("name"), QStringLiteral("network"), QStringLiteral("address"), QStringLiteral("mac")};
        if (!names.contains(field->objectName()))
            continue;
        if (const auto *edit = qobject_cast<const QLineEdit *>(field))
            about = edit->text().trimmed();
        else if (const auto *combo = qobject_cast<const QComboBox *>(field))
            about = combo->currentText().trimmed();
        if (!about.isEmpty())
            break;
    }
    return {m_about.id, about, m_ranFrom.isEmpty() || m_ranFrom == QStringLiteral("This computer") ? QString() : QStringLiteral("from-") + m_ranFrom};
}

void ToolPage::toggle()
{
    if (running() && m_stops)
        stop();
    else if (fitness().works)
        start();
}

void ToolPage::stop()
{
    if (!m_run)
        return;
    delete std::exchange(m_run, nullptr);
    setStatus(QStringLiteral("Stopped."), Mood::Ready);
    ended(true);
    answer(false);
    updateStart();
    emit runningChanged();
}

void ToolPage::placeChanged()
{
    // A run belongs to the place it was started from.
    if (m_run && m_about.runs != Runs::Here && !m_place->checking())
        updateStart();
    updatePlace();
    updateStart();
    // Results stay, but say where they come from.
    if (m_run || m_about.runs == Runs::Here || m_ranFrom.isEmpty() || m_ranFrom == m_place->name())
        return;
    const QString from = std::exchange(m_ranFrom, QString());
    if (report().isEmpty())
        setStatus({}, Mood::Ready);
    else
        setStatus(QStringLiteral("From %1: %2").arg(from, m_status), m_mood);
}

QObject *ToolPage::begin(const QString &status)
{
    answer(false); // one left standing from the run before
    delete std::exchange(m_run, nullptr);
    m_run = new QObject(this);
    m_ranFrom = m_place->name();
    m_cut = false;
    const auto limits = Limits::load();
    for (auto *output : std::as_const(m_outputs)) {
        if (auto *table = qobject_cast<ToolTable *>(output))
            table->setLimit(limits.tableRows);
        else if (auto *edit = qobject_cast<QPlainTextEdit *>(output); edit && edit->isReadOnly())
            edit->setMaximumBlockCount(limits.textLines);
    }
    setStatus(status);
    updateStart();
    emit runningChanged();
    return m_run;
}

void ToolPage::finish(const QString &status, Mood mood)
{
    if (!m_run)
        return;
    // Later: we may be called from something that is part of the run.
    m_run->disconnect(this);
    for (const auto *program : m_run->findChildren<ServerProgram *>())
        m_cut = m_cut || program->cut();
    for (auto *child : m_run->children())
        child->disconnect(this);
    std::exchange(m_run, nullptr)->deleteLater();
    setStatus(status, mood, mood == Mood::Bad);
    ended(false);
    answer(false);
    updateStart();
    emit runningChanged();
}

void ToolPage::setStatus(const QString &status, bool problem)
{
    setStatus(status, problem ? Mood::Bad : m_run ? Mood::Running : status.isEmpty() ? Mood::Ready : Mood::Good);
}

void ToolPage::setStatus(const QString &status, Mood mood, bool again)
{
    m_status = shortened(status);
    m_mood = mood;
    m_again = again;
    emit statusChanged();
}

// Where the headline ends: after the first sentence; in a long status without
// one, at its first colon ("NOT trusted: …", "server could not be found: …").
static qsizetype headlineEnd(const QString &status)
{
    static const QRegularExpression sentence(QStringLiteral("[.?!…)] (?=[\\p{Lu}\\d])"));
    if (const auto found = sentence.match(status); found.hasMatch())
        return found.capturedStart() + 1;
    if (const auto colon = status.indexOf(QStringLiteral(": ")); colon > 0 && (status.size() > 60 || status.left(colon).endsWith(QStringLiteral("could not be found"))))
        return colon;
    return status.size();
}

QString ToolPage::headline() const
{
    if (m_question)
        return m_questionText;
    if (m_status.isEmpty())
        return QStringLiteral("Ready");
    QString text = m_status.left(headlineEnd(m_status));
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

QString ToolPage::detail() const
{
    if (m_question)
        return m_questionDetail;
    if (m_status.isEmpty())
        return QStringLiteral("Fill in the fields and press %1.").arg(m_startText);
    QString text = m_status.mid(headlineEnd(m_status));
    if (text.startsWith(QLatin1Char(':')))
        text.remove(0, 1);
    return (text.trimmed() + QLatin1Char(' ') + limitNote()).trimmed();
}

QString ToolPage::limitNote() const
{
    QStringList notes;
    if (m_cut)
        notes << QStringLiteral("The server's program said more than 8 MB; the rest is left out.");
    for (const auto *output : m_outputs) {
        if (const auto *table = qobject_cast<const ToolTable *>(output); table && table->leftOut() > 0)
            notes << QStringLiteral("Only the %1 %2 lines are shown, %3 are left out (Preferences → Tools → Limits).")
                         .arg(table->keepsNewest() ? QStringLiteral("last") : QStringLiteral("first"), Limits::number(table->topLevelItemCount()), Limits::number(table->leftOut()));
        else if (const auto *edit = qobject_cast<const QPlainTextEdit *>(output); edit && edit->isReadOnly() && edit->maximumBlockCount() > 0 && edit->blockCount() >= edit->maximumBlockCount())
            notes << QStringLiteral("Only the last %1 lines are kept (Preferences → Tools → Limits).").arg(Limits::number(edit->maximumBlockCount()));
    }
    return notes.join(QLatin1Char(' '));
}

QList<ToolPage::Action> ToolPage::actions()
{
    if (m_question)
        return {{m_questionYes, [this] { answer(true); }}, {QStringLiteral("Cancel"), [this] { answer(false); }}};
    if (!m_again)
        return {};
    QList<Action> actions;
    static const QRegularExpression unknown(QStringLiteral("^(?:From [^:]+: )?(\\S+) could not be found"));
    if (const auto found = unknown.match(m_status); found.hasMatch())
        actions << Action{QStringLiteral("Look it up with dig"), [this, name = found.captured(1)] { emit lookUpWanted(name); }};
    actions << Action{QStringLiteral("Try again"), [this] {
        if (!running())
            toggle();
    }};
    return actions;
}

void ToolPage::ask(const QString &headline, const QString &detail, const QString &yes, const std::function<void(bool)> &then)
{
    answer(false); // one at a time
    m_questionText = headline;
    m_questionDetail = detail;
    m_questionYes = yes;
    m_question = then;
    emit statusChanged();
}

void ToolPage::answer(bool yes)
{
    if (!m_question)
        return;
    const auto then = std::exchange(m_question, nullptr);
    emit statusChanged();
    then(yes);
}

void ToolPage::setStartText(const QString &text)
{
    m_startText = text;
    updateStart();
    if (m_status.isEmpty())
        emit statusChanged(); // it names the button
}

void ToolPage::updateStart()
{
    m_start->setText(running() && m_stops ? QStringLiteral("Stop") : m_startText);
    m_start->setEnabled(running() ? m_stops : fitness().works && !(m_about.runs == Runs::Programs && m_place->checking()));
}

QHBoxLayout *ToolPage::addRow()
{
    auto *row = new QHBoxLayout;
    m_layout->addLayout(row);
    return row;
}

QLabel *ToolPage::addLabel(QHBoxLayout *row, const QString &text, QWidget *buddy)
{
    auto *label = new QLabel(text, this);
    label->setBuddy(buddy);
    row->addWidget(label);
    return label;
}

QLineEdit *ToolPage::addEdit(QHBoxLayout *row, const char *key, const QString &label, const QString &placeholder, const QString &text)
{
    auto *edit = new QLineEdit(text, this);
    edit->setObjectName(QString::fromLatin1(key));
    edit->setPlaceholderText(placeholder);
    if (!label.isEmpty())
        addLabel(row, label, edit);
    row->addWidget(edit, 1);
    connect(edit, &QLineEdit::returnPressed, this, [this] {
        if (m_start->isEnabled() && !running())
            toggle();
    });
    return edit;
}

QComboBox *ToolPage::addCombo(QHBoxLayout *row, const char *key, const QString &label, const QList<QPair<QString, QVariant>> &entries)
{
    auto *combo = new QComboBox(this);
    combo->setObjectName(QString::fromLatin1(key));
    for (const auto &[text, value] : entries)
        combo->addItem(text, value);
    if (!label.isEmpty())
        addLabel(row, label, combo);
    row->addWidget(combo);
    return combo;
}

QSpinBox *ToolPage::addSpin(QHBoxLayout *row, const char *key, const QString &label, int from, int to, int value, const QString &suffix)
{
    auto *spin = new QSpinBox(this);
    spin->setObjectName(QString::fromLatin1(key));
    spin->setRange(from, to);
    spin->setValue(value);
    spin->setSuffix(suffix);
    if (!label.isEmpty())
        addLabel(row, label, spin);
    row->addWidget(spin);
    return spin;
}

QCheckBox *ToolPage::addCheck(QHBoxLayout *row, const char *key, const QString &text, bool on, const QString &tip)
{
    auto *check = new QCheckBox(text, this);
    check->setObjectName(QString::fromLatin1(key));
    check->setChecked(on);
    check->setToolTip(tip);
    row->addWidget(check);
    return check;
}

QPushButton *ToolPage::addSideButton(QHBoxLayout *row, const char *key, const QString &text)
{
    auto *button = addButton(row, key, text);
    m_sideButtons << button;
    sizeTop();
    return button;
}

QPushButton *ToolPage::addButton(QHBoxLayout *row, const char *key, const QString &text, const QString &tip)
{
    auto *button = new QPushButton(text, this);
    button->setObjectName(QString::fromLatin1(key));
    button->setToolTip(tip);
    row->addWidget(button);
    return button;
}

ToolTable *ToolPage::addTable(const QStringList &columns, const QList<int> &widths, int stretch)
{
    auto *table = new ToolTable(columns, widths, this);
    m_layout->addWidget(new TableBox(table), stretch);
    m_outputs << table;
    table->setObjectName(QStringLiteral("box%1").arg(m_outputs.size()));
    new PanelMenu(table, [this] { return nameParts(); });
    return table;
}

QPlainTextEdit *ToolPage::addText(const char *key, bool readOnly, int stretch)
{
    auto *edit = new QPlainTextEdit(this);
    edit->setObjectName(QString::fromLatin1(key));
    edit->setReadOnly(readOnly);
    edit->setMaximumBlockCount(readOnly ? Limits::load().textLines : 0);
    edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_layout->addWidget(edit, stretch);
    m_outputs << edit;
    new PanelMenu(edit, [this] { return nameParts(); });
    return edit;
}

// ---- The top part ----

namespace {

// Of a field not used by the tool: never listed, never filled by tests.
constexpr char Unused[] = "unused";

int widest(const QFontMetrics &metrics, const QStringList &texts)
{
    int width = 0;
    for (const QString &text : texts)
        width = qMax(width, metrics.horizontalAdvance(text));
    return width;
}

// A URL's parts around its port, as typed.
struct UrlParts
{
    QString scheme, host, port, rest;

    explicit UrlParts(const QString &text)
    {
        static const QRegularExpression form(QStringLiteral("^\\s*(?:([A-Za-z][A-Za-z0-9+.-]*)://)?((?:[^/?#@]*@)?(?:\\[[^\\]]*\\]|[^/:?#]*))(?::(\\d*))?(.*)$"));
        const auto match = form.match(text);
        scheme = match.captured(1);
        host = match.captured(2);
        port = match.captured(3);
        rest = match.captured(4);
    }
    int usualPort() const
    {
        const QString name = scheme.toLower();
        return name == QStringLiteral("https") ? 443 : name == QStringLiteral("ftps") ? 990 : name.startsWith(QStringLiteral("ftp")) ? 21 : 80;
    }
    QString with(int newPort) const
    {
        return (scheme.isEmpty() ? QString() : scheme + QStringLiteral("://")) + host + (newPort == usualPort() ? QString() : QStringLiteral(":%1").arg(newPort)) + rest;
    }
};

}

void ToolPage::makeTop()
{
    const auto quiet = [](QWidget *widget) {
        widget->setEnabled(false);
        widget->setProperty(Unused, true);
    };
    auto *first = new QHBoxLayout;
    m_controls->addLayout(first);
    m_mainLabel = addLabel(first, {});
    m_mainPlace = new QHBoxLayout;
    first->addLayout(m_mainPlace, 1);
    if (m_about.text) {
        m_browse = new QPushButton(QStringLiteral("Browse…"), this);
        quiet(m_browse);
        first->addWidget(m_browse);
    } else {
        m_port = new QSpinBox(this);
        m_port->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_port->setRange(0, 65535);
        m_port->setSpecialValueText(QStringLiteral("–"));
        m_portLabel = addLabel(first, QStringLiteral("Port:"), m_port);
        m_portLabel->setEnabled(false);
        quiet(m_port);
        first->addWidget(m_port);
        connect(m_port->findChild<QLineEdit *>(), &QLineEdit::returnPressed, this, [this] {
            if (m_start->isEnabled() && !running())
                toggle();
        });
    }
    m_choice = new ElidedComboBox(this);
    m_choice->addItem(m_about.text ? QStringLiteral("–") : QStringLiteral("IPv4 or IPv6"), 0);
    quiet(m_choice);
    first->addWidget(m_choice);
    m_start = new AccentButton(this);
    m_start->setObjectName(QStringLiteral("start"));
    first->addWidget(m_start);
    m_start->setDefault(true);
    // Pressed as "Stop" just when it ended by itself: nothing is left to stop,
    // and it must not start again (a request would be sent twice).
    connect(m_start, &QPushButton::clicked, this, [this] {
        if (!running() && m_stops && m_start->text() == QStringLiteral("Stop"))
            updateStart();
        else
            toggle();
    });

    m_optionsRow = new QHBoxLayout;
    m_controls->addLayout(m_optionsRow);
    m_options = new QHBoxLayout;
    m_optionsRow->addLayout(m_options, 1);
    m_more = addButton(m_optionsRow, "more", QStringLiteral("More…"));
    m_more->setEnabled(false);
    m_moreRows = new QWidget(this);
    auto *rows = new QVBoxLayout(m_moreRows);
    rows->setContentsMargins(0, 0, 0, 0);
    m_moreRows->hide();
    m_controls->addWidget(m_moreRows);
    connect(m_more, &QPushButton::clicked, this, [this] {
        m_moreRows->setVisible(m_moreRows->isHidden());
        updateMore();
    });
    LookChange::follow(this, "top", [this] { sizeTop(); });
}

// The same widths and heights in every tool, so nothing moves from one to the
// next. size: followed.
void ToolPage::sizeTop()
{
    const QFontMetrics metrics(font());
    const int label = widest(metrics, {QStringLiteral("Network:"), QStringLiteral("Address:"), QStringLiteral("Service:"), QStringLiteral("Domain:")}) + 4;
    m_mainLabel->setFixedWidth(label);
    const int space = m_controls->spacing() < 0 ? 6 : m_controls->spacing();
    const int port = metrics.horizontalAdvance(QStringLiteral("65535")) + 24;
    const int portLabel = metrics.horizontalAdvance(QStringLiteral("Port:")) + 2;
    if (m_port) {
        m_portLabel->setFixedWidth(portLabel);
        m_port->setFixedWidth(port);
    } else {
        m_browse->setFixedWidth(portLabel + space + port);
    }
    // The options and the rows under More start where the main field does.
    m_optionsRow->setContentsMargins(m_optionsLabel ? 0 : label + space, 0, 0, 0);
    for (auto *one : {m_optionsLabel, m_secondLabel})
        if (one)
            one->setFixedWidth(label);
    m_moreRows->layout()->setContentsMargins(label + space, 0, 0, 0);
    m_choice->setFixedWidth(metrics.horizontalAdvance(QStringLiteral("IPv4 or IPv6")) + 44);
    const int button = widest(metrics, {QStringLiteral("Calculate"), QStringLiteral("Download"), QStringLiteral("Generate"), QStringLiteral("Look up"), QStringLiteral("More… •")}) + 36;
    // Of a plain drop-down: one tool makes its own editable later, which some looks
    // draw higher, and the tools would differ (no. 230).
    const QComboBox plain(this);
    int height = qMax(m_start->sizeHint().height(), plain.sizeHint().height());
    height = qMax(height, m_port ? m_port->sizeHint().height() : m_browse->sizeHint().height());
    for (auto *one : {m_start, m_more}) {
        one->setFixedWidth(button);
        one->setMinimumHeight(height);
    }
    if (m_second) // as high with nothing in it
        m_second->setFixedHeight(height);
    for (auto *one : std::as_const(m_sideButtons))
        one->setFixedWidth(button);
}

void ToolPage::use(QWidget *widget, const char *key)
{
    widget->setEnabled(true);
    widget->setProperty(Unused, QVariant());
    widget->setObjectName(QString::fromLatin1(key));
}

QHBoxLayout *ToolPage::mainPlace(const QString &label)
{
    m_mainLabel->setText(label);
    return m_mainPlace;
}

QLineEdit *ToolPage::mainEdit(const char *key, const QString &label, const QString &placeholder, const QString &text)
{
    m_main = addEdit(mainPlace(label), key, {}, placeholder, text);
    m_main->setMinimumWidth(120);
    m_mainLabel->setBuddy(m_main);
    return m_main;
}

QLineEdit *ToolPage::mainHost(const char *key, const QString &label, const QString &placeholder)
{
    m_takesHost = true;
    return mainEdit(key, label, placeholder);
}

QComboBox *ToolPage::mainList(const char *key, const QString &label)
{
    auto *list = addCombo(mainPlace(label), key, {}, {});
    list->setEditable(true);
    list->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    list->setMinimumWidth(120);
    m_mainLabel->setBuddy(list);
    return list;
}

QSpinBox *ToolPage::usePort(int usual, const QString &tip)
{
    use(m_port, "port");
    m_portLabel->setEnabled(true);
    m_port->setSpecialValueText(QStringLiteral(" ")); // empty until typed
    m_port->setToolTip(tip);
    m_usualPort = usual;
    m_port->setValue(usual);
    return m_port;
}

void ToolPage::setUsualPort(int usual)
{
    if (m_port->value() == m_usualPort)
        m_port->setValue(usual);
    m_usualPort = usual;
}

void ToolPage::usePortOfUrl()
{
    usePort(0, QStringLiteral("The port in the URL"));
    const auto read = [this] {
        const UrlParts url(m_main->text());
        const QSignalBlocker quiet(m_port);
        m_port->setValue(url.host.isEmpty() ? 0 : url.port.isEmpty() ? url.usualPort() : url.port.toInt());
        m_port->setEnabled(!url.host.isEmpty());
        m_portLabel->setEnabled(m_port->isEnabled());
    };
    connect(m_main, &QLineEdit::textChanged, this, read);
    connect(m_port, &QSpinBox::valueChanged, this, [this](int port) {
        const QSignalBlocker quiet(m_main);
        if (port > 0)
            m_main->setText(UrlParts(m_main->text()).with(port));
    });
    read();
}

QComboBox *ToolPage::useFamily()
{
    use(m_choice, "family");
    m_choice->addItem(QStringLiteral("IPv4"), 4);
    m_choice->addItem(QStringLiteral("IPv6"), 6);
    return m_choice;
}

void ToolPage::useBrowse(const QString &title)
{
    use(m_browse, "browse");
    connect(m_browse, &QPushButton::clicked, this, [this, title] {
        const QString path = FileDialogs::openFileName(this, title, m_main->text());
        if (path.isEmpty())
            return;
        m_main->setText(path);
        start();
    });
}

QComboBox *ToolPage::useKind(const char *key, const QList<QPair<QString, QVariant>> &entries)
{
    use(m_choice, key);
    m_choice->clear();
    for (const auto &[text, value] : entries)
        m_choice->addItem(text, value);
    // The open list shows its entries whole.
    LookChange::follow(m_choice, "list", [this] { m_choice->view()->setMinimumWidth(qMin(360, m_choice->view()->sizeHintForColumn(0) + 30)); });
    return m_choice;
}

QHBoxLayout *ToolPage::options()
{
    return m_options;
}

QHBoxLayout *ToolPage::moreRow()
{
    m_more->setEnabled(true);
    auto *row = new QHBoxLayout;
    static_cast<QVBoxLayout *>(m_moreRows->layout())->addLayout(row);
    return row;
}

QLabel *ToolPage::optionsLabel()
{
    m_optionsLabel = new QLabel(this);
    m_optionsRow->insertWidget(0, m_optionsLabel);
    sizeTop();
    return m_optionsLabel;
}

QHBoxLayout *ToolPage::secondOptions(QLabel **label)
{
    m_second = new QWidget(this);
    auto *row = new QHBoxLayout(m_second);
    row->setContentsMargins(0, 0, 0, 0);
    m_controls->insertWidget(m_controls->indexOf(m_moreRows), m_second);
    *label = m_secondLabel = addLabel(row, {});
    sizeTop();
    return row;
}

void ToolPage::ready()
{
    m_options->addStretch();
    for (auto *field : m_moreRows->findChildren<QWidget *>()) {
        // Not the editors inside lists and number fields.
        if (qobject_cast<QComboBox *>(field->parent()) || qobject_cast<QAbstractSpinBox *>(field->parent()))
            continue;
        if (auto *edit = qobject_cast<QLineEdit *>(field))
            connect(edit, &QLineEdit::textChanged, this, &ToolPage::updateMore);
        else if (auto *combo = qobject_cast<QComboBox *>(field))
            connect(combo, &QComboBox::currentTextChanged, this, &ToolPage::updateMore);
        else if (auto *spin = qobject_cast<QSpinBox *>(field))
            connect(spin, &QSpinBox::valueChanged, this, &ToolPage::updateMore);
        else if (auto *check = qobject_cast<QCheckBox *>(field))
            connect(check, &QCheckBox::toggled, this, &ToolPage::updateMore);
        else
            continue;
        m_defaults.insert(field, field->metaObject()->userProperty().read(field));
    }
}

void ToolPage::updateMore()
{
    bool changed = false;
    for (auto field = m_defaults.cbegin(); field != m_defaults.cend(); ++field)
        changed = changed || field.key()->metaObject()->userProperty().read(field.key()) != field.value();
    m_more->setText((m_moreRows->isHidden() ? QStringLiteral("More…") : QStringLiteral("Less…")) + (changed ? QStringLiteral(" •") : QString()));
    m_more->setToolTip(changed ? QStringLiteral("An option in here is not at its default.") : QString());
}

void ToolPage::setHost(const QString &host)
{
    if (m_takesHost && !running())
        m_main->setText(host);
}

QString ToolPage::host()
{
    QString problem;
    const QString host = ToolLogic::cleanHost(m_main->text(), &problem);
    if (host.isEmpty())
        setStatus(problem, true);
    return host;
}

bool ToolPage::hostAndPort(QString *host, quint16 *port)
{
    QString text = m_main->text().trimmed(), problem;
    static const QRegularExpression scheme(QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*://")), path(QStringLiteral("/.*$"));
    text.remove(scheme).remove(path);
    quint16 typed = 0;
    if (!ToolLogic::splitHostPort(text, 0, host, &typed, &problem)) {
        setStatus(problem, true);
        return false;
    }
    if (typed != 0) {
        m_port->setValue(typed);
        text.truncate(text.lastIndexOf(QLatin1Char(':')));
        m_main->setText(text);
    }
    *port = quint16(m_port->value());
    if (*port == 0)
        setStatus(QStringLiteral("Enter the port too."), true);
    return *port != 0;
}

bool ToolPage::content(const QPlainTextEdit *box, QByteArray *data)
{
    constexpr qint64 MostMb = 16; // it is shown, not only read
    const QString path = m_main->text().trimmed();
    if (path.isEmpty()) {
        *data = box->toPlainText().toUtf8();
        return true;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setStatus(QStringLiteral("%1 cannot be read: %2").arg(path, file.errorString()), true);
        return false;
    }
    *data = file.read(MostMb * 1024 * 1024 + 1);
    if (data->size() > MostMb * 1024 * 1024) {
        setStatus(QStringLiteral("The file is larger than %1 MB.").arg(MostMb), true);
        return false;
    }
    return true;
}

ToolPage::Fitness ToolPage::needs(const QStringList &programs, const QString &instead) const
{
    Fitness fitness;
    if (!m_place->remote() || m_place->checking())
        return fitness;
    const QString server = m_place->name();
    if (!m_place->problem().isEmpty()) {
        fitness.works = false;
        fitness.headline = QStringLiteral("%1 cannot run this.").arg(server);
        fitness.detail = m_place->problem();
        return fitness;
    }
    for (const QString &program : programs) {
        if (!m_place->has(program))
            continue;
        if (program != programs.constFirst())
            fitness.instead = instead.arg(server, program);
        return fitness;
    }
    fitness.works = false;
    fitness.headline = QStringLiteral("%1 has no program for this.").arg(server);
    fitness.detail = QStringLiteral("Needed: %1.").arg(programs.size() == 1 ? programs.constFirst()
                                                                             : programs.mid(0, programs.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" or ") + programs.constLast());
    fitness.command = m_place->installCommand(programs.constFirst());
    return fitness;
}
