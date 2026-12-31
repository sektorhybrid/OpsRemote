// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "passworddialogs.h"

#include "accentbutton.h"
#include "checktitle.h"
#include "lineicons.h"
#include "lookchange.h"
#include "picturecolours.h"
#include "readable.h"
#include "seethrough.h"
#include "tablebox.h"

#include <QAction>
#include <QButtonGroup>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

enum NameRole { StateRole = Qt::UserRole, NoteRole };
enum class State { Open, Now, Keeps, Left };

QLabel *quiet(QWidget *parent, bool wraps = false)
{
    auto *label = new QLabel(parent);
    label->setForegroundRole(QPalette::PlaceholderText);
    label->setWordWrap(wraps);
    return label;
}

QLabel *heading(QWidget *parent)
{
    auto *label = new QLabel(parent);
    QFont font = label->font();
    font.setPointSizeF(font.pointSizeF() * 1.25);
    font.setBold(true);
    label->setFont(font);
    return label;
}

// The part at the left: a ground of its own and a line beside it.
class Side final : public QFrame
{
public:
    explicit Side(QWidget *parent) : QFrame(parent)
    {
        setFixedWidth(215);
        setAutoFillBackground(true);
        setBackgroundRole(QPalette::Base);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QFrame::paintEvent(event);
        QPainter(this).fillRect(QRect(width() - 1, 0, 1, height()), mixed(palette().color(QPalette::Base), palette().color(QPalette::Text), 0.2));
    }
};

// The two parts of both windows; what comes below the right one is its buttons.
QVBoxLayout *split(QDialog *dialog, Side **side)
{
    auto *whole = new QHBoxLayout(dialog);
    whole->setContentsMargins(0, 0, 0, 0);
    whole->setSpacing(0);
    *side = new Side(dialog);
    whole->addWidget(*side);
    auto *right = new QVBoxLayout;
    right->setContentsMargins(18, 16, 18, 14);
    right->setSpacing(8);
    whole->addLayout(right, 1);
    return right;
}

// A name with its sign: done, left, now, or still to come.
class NameCells final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override { return {100, 2 * option.fontMetrics.height() + 10}; }
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto state = State(index.data(StateRole).toInt());
        const QColor base = option.palette.color(QPalette::Base), text = option.palette.color(QPalette::Active, QPalette::Text), accent = accentColour(option.palette);
        QColor ground = base;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (state == State::Now) {
            ground = mixed(base, accent, 0.24);
            painter->setPen(Qt::NoPen);
            painter->setBrush(ground);
            painter->drawRoundedRect(QRectF(option.rect).adjusted(0, 1, -1, -1), 5, 5);
        }
        const int line = option.fontMetrics.height();
        const QRectF sign(option.rect.left() + 8, option.rect.top() + 5 + (line - 15) / 2.0, 15, 15);
        const QColor green = readableShade(QColor(0x1e, 0x7b, 0x34), {ground}, 3), grey = readableShade(QColor(0x90, 0x90, 0x90), {ground}, 3);
        if (state == State::Keeps || state == State::Left) {
            const QColor full = state == State::Keeps ? green : grey;
            painter->setPen(Qt::NoPen);
            painter->setBrush(full);
            painter->drawEllipse(sign);
            painter->setPen(QPen(Readable::on(full), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            if (state == State::Keeps)
                painter->drawPolyline(QPolygonF{sign.topLeft() + QPointF(4, 7.8), sign.topLeft() + QPointF(6.6, 10.4), sign.topLeft() + QPointF(11, 5)});
            else
                painter->drawLine(sign.center() - QPointF(3.2, 0), sign.center() + QPointF(3.2, 0));
        } else {
            const QColor ring = state == State::Now ? readableShade(accent, {ground}, 3) : grey;
            painter->setBrush(Qt::NoBrush);
            painter->setPen(QPen(ring, 1.5));
            painter->drawEllipse(sign.adjusted(0.75, 0.75, -0.75, -0.75));
            if (state == State::Now) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(ring);
                painter->drawEllipse(sign.center(), 3, 3);
            }
        }
        const QString note = index.data(NoteRole).toString();
        QRect place(int(sign.right()) + 8, option.rect.top() + 4, 0, line);
        place.setRight(option.rect.right() - 6);
        painter->setPen(text);
        painter->drawText(place, Qt::AlignLeft | Qt::AlignVCenter, option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, place.width()));
        painter->setPen(Readable::quieter(text, ground, 0.65, Readable::Texts));
        painter->drawText(place.translated(0, line), Qt::AlignLeft | Qt::AlignVCenter, option.fontMetrics.elidedText(note, Qt::ElideRight, place.width()));
        painter->restore();
    }
};

// A choice with a frame, chosen by a click anywhere on it.
class Card final : public QFrame
{
public:
    Card(const QString &text, QWidget *parent) : QFrame(parent), choice(new QRadioButton(text, this)), row(new QHBoxLayout(this))
    {
        row->setContentsMargins(12, 9, 8, 9);
        row->setSpacing(10);
        row->addWidget(choice);
        connect(choice, &QRadioButton::toggled, this, qOverload<>(&QWidget::update));
    }
    QRadioButton *choice;
    QHBoxLayout *row;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
            choice->click();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor base = palette().color(QPalette::Base), accent = accentColour(palette());
        painter.setPen(choice->isChecked() ? accent : mixed(base, palette().color(QPalette::Text), 0.28));
        painter.setBrush(choice->isChecked() ? mixed(base, accent, 0.08) : base);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
    }
};

QString count(qsizetype number, const QString &one, const QString &more)
{
    return QStringLiteral("%1 %2").arg(number).arg(number == 1 ? one : more);
}

}

QString hiddenPassword()
{
    return QString(8, QChar(0x2022));
}

// ---- Merge Different Passwords ----

MergePasswordsDialog::MergePasswordsDialog(const PasswordList &list, const std::function<int(const QString &key)> &used, QWidget *parent)
    : QDialog(parent), m_list(list), m_used(used), m_keys(list.different())
{
    setWindowTitle(QStringLiteral("Merge Different Passwords"));
    resize(760, 440);
    Side *side = nullptr;
    auto *right = split(this, &side);

    auto *left = new QVBoxLayout(side);
    left->setContentsMargins(10, 14, 11, 10);
    left->setSpacing(8);
    m_progressText = new QLabel(side);
    QFont bold = m_progressText->font();
    bold.setBold(true);
    m_progressText->setFont(bold);
    m_progressText->setIndent(8);
    m_progress = new QProgressBar(side);
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(6);
    m_progress->setRange(0, int(m_keys.size()));
    m_names = new QListWidget(side);
    m_names->setFrameShape(QFrame::NoFrame);
    m_names->setItemDelegate(new NameCells(m_names));
    m_names->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_names->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_names->setAccessibleName(QStringLiteral("Names with different passwords"));
    for (const auto &key : std::as_const(m_keys))
        new QListWidgetItem(m_list.find(key)->what.name, m_names);
    left->addWidget(m_progressText);
    left->addWidget(m_progress);
    left->addWidget(m_names, 1);

    m_steps = new QStackedWidget(this);
    auto *one = new QWidget(m_steps);
    auto *oneLayout = new QVBoxLayout(one);
    oneLayout->setContentsMargins(0, 0, 0, 0);
    auto *titles = new QHBoxLayout;
    m_name = heading(one);
    m_what = quiet(one);
    titles->addWidget(m_name);
    titles->addWidget(m_what, 1);
    m_question = quiet(one);
    m_cards = new QVBoxLayout;
    m_cards->setSpacing(8);
    oneLayout->addLayout(titles);
    oneLayout->addWidget(m_question);
    oneLayout->addLayout(m_cards);
    oneLayout->addStretch();
    m_steps->addWidget(one);

    auto *last = new QWidget(m_steps);
    auto *lastLayout = new QVBoxLayout(last);
    lastLayout->setContentsMargins(0, 0, 0, 0);
    auto *title = heading(last);
    title->setText(QStringLiteral("What will change"));
    auto *nothingYet = quiet(last);
    nothingYet->setText(QStringLiteral("Nothing has changed yet. Click a name at the left to choose again."));
    m_changes = new QTreeWidget(last);
    m_changes->setRootIsDecorated(false);
    m_changes->setHeaderLabels({QStringLiteral("Name"), QStringLiteral("Change")});
    m_changes->setAccessibleName(QStringLiteral("What will change"));
    m_changes->setColumnWidth(0, 180);
    m_left = quiet(last, true);
    lastLayout->addWidget(title);
    lastLayout->addWidget(nothingYet);
    lastLayout->addWidget(new TableBox(m_changes, TableBox::Rows::Settings), 1);
    lastLayout->addWidget(m_left);
    m_steps->addWidget(last);
    right->addWidget(m_steps, 1);

    auto *buttons = new QHBoxLayout;
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), this);
    cancel->setAutoDefault(false);
    m_back = new QPushButton(QStringLiteral("Back"), this);
    m_back->setAutoDefault(false);
    m_next = new QPushButton(this);
    m_next->setDefault(true);
    buttons->addWidget(cancel);
    buttons->addStretch();
    buttons->addWidget(m_back);
    buttons->addWidget(m_next);
    right->addLayout(buttons);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_back, &QPushButton::clicked, this, [this] { show(m_step - 1); });
    connect(m_next, &QPushButton::clicked, this, [this] {
        if (m_step == m_keys.size())
            accept();
        else
            show(m_step + 1);
    });
    connect(m_names, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row != m_step)
            show(row);
    });
    show(0);
}

void MergePasswordsDialog::show(int step)
{
    m_step = qBound(0, step, int(m_keys.size()));
    const bool last = m_step == m_keys.size();
    m_steps->setCurrentIndex(last ? 1 : 0);
    if (last)
        showChanges();
    else
        showName(m_keys[m_step]);
    m_names->setCurrentRow(last ? -1 : m_step);
    m_back->setEnabled(m_step > 0);
    updateSide();
}

void MergePasswordsDialog::showName(const QString &key)
{
    const auto &entry = *m_list.find(key);
    m_name->setText(entry.what.name);
    m_what->setText(entry.what.user.isEmpty() ? entry.what.kind : QStringLiteral("%1 · %2").arg(entry.what.kind, entry.what.user));
    m_question->setText(entry.passwords.size() == 2 ? QStringLiteral("Which password to keep in both places?") : QStringLiteral("Which password to keep in all places?"));
    delete m_cardArea;
    m_cardArea = new QWidget(this);
    auto *layout = new QVBoxLayout(m_cardArea);
    layout->setContentsMargins(0, 4, 0, 0);
    layout->setSpacing(8);
    auto *group = new QButtonGroup(m_cardArea);
    const int used = m_used(key);
    QList<Card *> cards;
    for (auto at = entry.passwords.cbegin(); at != entry.passwords.cend(); ++at) {
        auto *card = new Card(m_list.places()[at.key()].name, m_cardArea);
        cards << card;
        auto *shown = new QLineEdit(card);
        shown->setReadOnly(true);
        shown->setFrame(false);
        shown->setFocusPolicy(Qt::NoFocus);
        shown->setAttribute(Qt::WA_TransparentForMouseEvents);
        shown->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        shown->setText(hiddenPassword());
        shown->setAccessibleName(QStringLiteral("Password"));
        card->row->addWidget(shown, 1);
        auto *note = new QLabel(card); // not grey: the chosen card has a colour
        note->setText(at.key() == used ? QStringLiteral("currently used for the connection") : QString());
        card->row->addWidget(note);
        auto *eye = new QPushButton(card);
        eye->setFlat(true);
        eye->setAutoDefault(false);
        eye->setFixedSize(26, 24);
        eye->setIcon(lineIcon(LineIcon::Show));
        eye->setToolTip(QStringLiteral("Show the password"));
        eye->setAccessibleName(QStringLiteral("Show the password"));
        card->row->addWidget(eye);
        connect(eye, &QPushButton::clicked, shown, [this, key, place = at.key(), shown, eye, open = false]() mutable {
            const auto *now = m_list.find(key);
            if (!now)
                return;
            open = !open;
            shown->setText(open ? now->passwords.value(place).simplified() : hiddenPassword());
            shown->setFont(open ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : font());
            shown->setCursorPosition(0);
            eye->setIcon(lineIcon(open ? LineIcon::Hide : LineIcon::Show));
            eye->setToolTip(open ? QStringLiteral("Hide the password") : QStringLiteral("Show the password"));
        });
        group->addButton(card->choice, at.key());
        layout->addWidget(card);
    }
    auto *leave = new Card(QStringLiteral("Leave as they are"), m_cardArea);
    leave->row->addStretch();
    // The names equally wide; the last one as high as the ones with an eye.
    LookChange::follow(m_cardArea, "cards", [cards, leave] {
        int wide = 0;
        for (const auto *card : cards)
            wide = qMax(wide, card->choice->sizeHint().width());
        for (auto *card : cards)
            card->choice->setMinimumWidth(wide);
        leave->setMinimumHeight(cards.constFirst()->sizeHint().height());
    });
    group->addButton(leave->choice, m_list.places().size());
    layout->addWidget(leave);
    if (m_choices.contains(key))
        group->button(m_choices[key] == Leave ? int(m_list.places().size()) : m_choices[key])->setChecked(true);
    connect(group, &QButtonGroup::idClicked, this, [this](int id) { choose(id == m_list.places().size() ? Leave : id); });
    m_cards->addWidget(m_cardArea);
}

void MergePasswordsDialog::choose(int place)
{
    m_choices[m_keys[m_step]] = place;
    updateSide();
}

QList<PasswordList::Change> MergePasswordsDialog::changes() const
{
    QList<PasswordList::Change> all;
    for (const auto &key : m_keys)
        if (const int keep = m_choices.value(key, Leave); keep != Leave)
            all += m_list.merge(key, keep);
    return all;
}

void MergePasswordsDialog::showChanges()
{
    m_changes->clear();
    QStringList left;
    int names = 0;
    for (const auto &key : std::as_const(m_keys)) {
        const auto &entry = *m_list.find(key);
        QStringList places;
        if (const int keep = m_choices.value(key, Leave); keep != Leave)
            for (const auto &change : m_list.merge(key, keep))
                places << m_list.places()[change.to].inText;
        if (places.isEmpty()) {
            left << entry.what.name;
            continue;
        }
        ++names;
        new QTreeWidgetItem(m_changes, {entry.what.name, QStringLiteral("replaced in %1").arg(places.join(QStringLiteral(" and ")))});
    }
    m_left->setText(left.isEmpty() ? QString()
                                   : QStringLiteral("%1 as %2: %3.").arg(count(left.size(), QStringLiteral("name stays"), QStringLiteral("names stay")), left.size() == 1 ? QStringLiteral("it is") : QStringLiteral("they are"), left.join(QStringLiteral(", "))));
    m_next->setText(QStringLiteral("Merge %1").arg(count(names, QStringLiteral("Password"), QStringLiteral("Passwords"))));
    m_next->setEnabled(names > 0);
}

void MergePasswordsDialog::updateSide()
{
    const qsizetype done = m_choices.size();
    m_progressText->setText(done == m_keys.size() ? QStringLiteral("%1 of %1 done").arg(done) : QStringLiteral("%1 of %2 done, %3 left").arg(done).arg(m_keys.size()).arg(m_keys.size() - done));
    m_progress->setValue(int(done));
    for (int row = 0; row < m_keys.size(); ++row) {
        auto *item = m_names->item(row);
        const bool now = row == m_step, chosen = m_choices.contains(m_keys[row]);
        const int keep = m_choices.value(m_keys[row], Leave);
        const QString note = !chosen ? QString() : keep == Leave ? QStringLiteral("left as it is") : QStringLiteral("keeps: %1").arg(m_list.places()[keep].name);
        item->setData(StateRole, int(now ? State::Now : !chosen ? State::Open : keep == Leave ? State::Left : State::Keeps));
        item->setData(NoteRole, now && !chosen ? QStringLiteral("choose now") : note);
        item->setData(Qt::AccessibleDescriptionRole, item->data(NoteRole));
    }
    if (m_step < m_keys.size()) {
        m_next->setText(QStringLiteral("Next"));
        m_next->setEnabled(m_choices.contains(m_keys[m_step]));
    }
}

// ---- Copy Missing Passwords ----

CopyMissingDialog::CopyMissingDialog(const PasswordList &list, QWidget *parent) : QDialog(parent), m_list(list)
{
    setWindowTitle(QStringLiteral("Copy Missing Passwords"));
    resize(760, 440);
    Side *side = nullptr;
    auto *right = split(this, &side);

    auto *left = new QVBoxLayout(side);
    left->setContentsMargins(16, 16, 17, 12);
    m_from = new QComboBox(side);
    m_to = new QComboBox(side);
    for (auto *box : {m_from, m_to}) {
        box->addItem(QStringLiteral("All places"), -1);
        for (int place = 0; place < list.places().size(); ++place)
            box->addItem(list.places()[place].name, place);
        auto *label = new QLabel(box == m_from ? QStringLiteral("From:") : QStringLiteral("To:"), side);
        label->setBuddy(box);
        left->addWidget(label);
        left->addWidget(box);
        left->addSpacing(8);
        connect(box, &QComboBox::currentIndexChanged, this, &CopyMissingDialog::placesChanged);
    }
    m_note = quiet(side, true);
    m_note->setText(QStringLiteral("The system store asks for no master password: who uses this computer account can use what is in it."));
    left->addWidget(m_note);
    left->addStretch();

    m_heading = heading(this);
    auto *untick = quiet(this);
    untick->setText(QStringLiteral("Untick what you do not want to copy."));
    m_table = new QTreeWidget(this);
    m_table->setRootIsDecorated(false);
    m_table->setUniformRowHeights(true);
    m_table->setAccessibleName(QStringLiteral("Missing passwords"));
    m_table->setHeaderLabels({QStringLiteral("Name"), QStringLiteral("Kind"), QStringLiteral("From"), QStringLiteral("To")});
    addCheckTitle(m_table);
    m_table->setColumnWidth(0, 170);
    m_table->setColumnWidth(1, 90);
    m_table->setColumnWidth(2, 120);
    m_table->setColumnWidth(3, 120);
    m_different = quiet(this);
    const auto different = list.different().size();
    m_different->setText(different == 0 ? QString() : QStringLiteral("%1 different passwords: not copied, see Merge Different.").arg(count(different, QStringLiteral("name has"), QStringLiteral("names have"))));
    right->addWidget(m_heading);
    right->addWidget(untick);
    right->addWidget(new TableBox(m_table, TableBox::Rows::Settings), 1);
    right->addWidget(m_different);
    right->addSpacing(8);

    auto *buttons = new QHBoxLayout;
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), this);
    cancel->setAutoDefault(false);
    m_copy = new QPushButton(this);
    m_copy->setDefault(true);
    buttons->addWidget(cancel);
    buttons->addStretch();
    buttons->addWidget(m_copy);
    right->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_copy, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_table, &QTreeWidget::itemChanged, this, &CopyMissingDialog::updateButton);
    placesChanged();
}

void CopyMissingDialog::placesChanged()
{
    const int from = m_from->currentData().toInt(), to = m_to->currentData().toInt();
    // A place is not copied to itself, and one that cannot be read not at all.
    for (auto [box, other] : {std::pair{m_from, to}, std::pair{m_to, from}})
        for (int row = 1; row < box->count(); ++row)
            static_cast<QStandardItemModel *>(box->model())->item(row)->setEnabled(row - 1 != other && m_list.usable(row - 1));
    m_missing = m_list.missing(from, to);
    bool open = false;
    {
        const QSignalBlocker quietly(m_table);
        m_table->clear();
        for (const auto &change : std::as_const(m_missing)) {
            const auto &what = m_list.find(change.key)->what;
            auto *item = new QTreeWidgetItem(m_table, {what.name, what.kind, m_list.places()[change.from].name, m_list.places()[change.to].name});
            item->setCheckState(0, Qt::Checked);
            open = open || m_list.places()[change.to].open;
        }
    }
    // Its place stays, so nothing moves.
    m_note->setVisible(true);
    m_note->setText(open ? QStringLiteral("The system store asks for no master password: who uses this computer account can use what is in it.") : QString());
    const auto number = m_missing.size();
    m_heading->setText(QStringLiteral("%1 missing %2").arg(count(number, QStringLiteral("password is"), QStringLiteral("passwords are")), to < 0 ? QStringLiteral("somewhere") : QStringLiteral("in %1").arg(m_list.places()[to].inText)));
    updateButton();
}

QList<PasswordList::Change> CopyMissingDialog::changes() const
{
    QList<PasswordList::Change> ticked;
    for (int row = 0; row < m_table->topLevelItemCount(); ++row)
        if (m_table->topLevelItem(row)->checkState(0) == Qt::Checked)
            ticked << m_missing[row];
    return ticked;
}

void CopyMissingDialog::updateButton()
{
    const auto number = changes().size();
    m_copy->setText(QStringLiteral("Copy %1").arg(count(number, QStringLiteral("Password"), QStringLiteral("Passwords"))));
    m_copy->setEnabled(number > 0);
}

// ---- One password ----

EditPasswordDialog::EditPasswordDialog(const QString &title, const QString &question, const QString &text, bool lines, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(title);
    auto *layout = new QVBoxLayout(this);
    auto *label = new QLabel(question, this);
    label->setWordWrap(true);
    layout->addWidget(label);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    auto *save = buttons->button(QDialogButtonBox::Save);
    save->setEnabled(false);
    if (lines) {
        m_lines = new QPlainTextEdit(text, this);
        m_lines->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        m_lines->setLineWrapMode(QPlainTextEdit::NoWrap);
        layout->addWidget(m_lines, 1);
        connect(m_lines, &QPlainTextEdit::textChanged, save, [this, save] { save->setEnabled(!m_lines->toPlainText().trimmed().isEmpty()); });
        resize(620, 440);
    } else {
        m_line = new QLineEdit(this);
        m_line->setEchoMode(QLineEdit::Password);
        m_line->setMinimumWidth(320);
        m_line->setAccessibleName(QStringLiteral("New password"));
        auto *eye = m_line->addAction(lineIcon(LineIcon::Show), QLineEdit::TrailingPosition);
        eye->setToolTip(QStringLiteral("Show the password"));
        connect(eye, &QAction::triggered, m_line, [this, eye] {
            const bool hidden = m_line->echoMode() == QLineEdit::Password;
            m_line->setEchoMode(hidden ? QLineEdit::Normal : QLineEdit::Password);
            eye->setIcon(lineIcon(hidden ? LineIcon::Hide : LineIcon::Show));
            eye->setToolTip(hidden ? QStringLiteral("Hide the password") : QStringLiteral("Show the password"));
        });
        connect(m_line, &QLineEdit::textChanged, save, [save](const QString &now) { save->setEnabled(!now.isEmpty()); });
        layout->addWidget(m_line);
    }
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

EditPasswordDialog::~EditPasswordDialog()
{
    if (m_line)
        m_line->clear();
}

QString EditPasswordDialog::password() const
{
    return m_line ? m_line->text() : m_lines->toPlainText();
}
