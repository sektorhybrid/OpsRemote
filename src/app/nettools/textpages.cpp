// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Network Tools, "Passwords and text": all worked out on this computer,
// nothing stored or sent.

#include "filedialogs.h"
#include "lineicons.h"
#include "panelmenu.h"
#include "toollogic.h"
#include "toolpage.h"
#include "toolpreferences.h"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageAuthenticationCode>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPromise>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QSlider>
#include <QSpinBox>
#include <QThreadPool>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>

#include <zlib.h>

#include <memory>

namespace {

using Mark = ToolTable::Mark;

// A password on the clipboard: clipboard managers are asked not to keep it,
// and it leaves after the time in Preferences, or when OpsRemote ends.
void copySecret(const QString &text)
{
    auto *data = new QMimeData;
    data->setText(text);
    data->setData(QStringLiteral("x-kde-passwordManagerHint"), "secret");
#ifdef Q_OS_WIN
    data->setData(QStringLiteral("application/x-qt-windows-mime;value=\"ExcludeClipboardContentFromMonitorProcessing\""), QByteArray(4, '\0'));
#elif defined(Q_OS_MACOS)
    data->setData(QStringLiteral("application/x-nspasteboard-concealed-type"), QByteArray());
#endif
    auto *clipboard = QGuiApplication::clipboard();
    clipboard->setMimeData(data);
    static QTimer *timer = nullptr;
    static QString last;
    last = text;
    if (!timer) {
        timer = new QTimer(qApp);
        timer->setSingleShot(true);
        const auto clear = [clipboard] {
            // Not what another program or a later copy put there.
            if (!last.isEmpty() && clipboard->text() == last)
                clipboard->clear();
            last.fill(QChar(0));
            last.clear();
        };
        QObject::connect(timer, &QTimer::timeout, timer, clear);
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, timer, clear);
    }
    const int seconds = ToolPreferences::load().clipboardSeconds;
    timer->stop();
    if (seconds > 0)
        timer->start(seconds * 1000);
    else
        last.clear();
}

QStringList wordList()
{
    static const QStringList words = [] {
        QFile file(QStringLiteral(":/words.txt"));
        return file.open(QIODevice::ReadOnly) ? QString::fromLatin1(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts) : QStringList();
    }();
    return words;
}

// ---- Passwords and UUIDs ----

class PasswordsPage final : public ToolPage
{
public:
    PasswordsPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("passwords"), QStringLiteral("pwgen, uuidgen"), QStringLiteral("passwords"), QStringLiteral("Made on this computer from the system's random numbers. Nothing is stored or sent."),
                    QStringLiteral("generate generator passphrase random pin guid key secret"), Runs::Here, true}, place, parent)
    {
        setStartText(QStringLiteral("Generate"));
        using K = ToolLogic::PasswordRules::Kind;
        auto *row = mainPlace(QStringLiteral("Length:"));
        m_slider = new QSlider(Qt::Horizontal, this);
        m_slider->setObjectName(QStringLiteral("slider"));
        m_slider->setMinimumWidth(60);
        row->addWidget(m_slider, 1);
        m_length = addSpin(row, "length", {}, 4, 128, 20);
        m_kind = useKind("kind", {{QStringLiteral("Password"), int(K::Password)}, {QStringLiteral("Words (passphrase)"), int(K::Words)}, {QStringLiteral("PIN"), int(K::Pin)},
                                  {QStringLiteral("UUID, random (version 4)"), int(K::Uuid4)}, {QStringLiteral("UUID, in order of time (version 7)"), int(K::Uuid7)},
                                  {QStringLiteral("Hexadecimal key"), int(K::Hex)}});
        startsAtOnce();
        m_lettersLabel = optionsLabel();
        row = options();
        m_upper = addCheck(row, "upper", QStringLiteral("A-Z"), true);
        m_lower = addCheck(row, "lower", QStringLiteral("a-z"), true);
        m_digits = addCheck(row, "digits", QStringLiteral("0-9"), true);
        m_plain = addCheck(row, "plain", QStringLiteral("No look-alikes"), true, QStringLiteral("Leaves out 0 O, 1 l I"));
        m_separator = addCombo(row, "separator", {}, {{QStringLiteral("-"), QStringLiteral("-")}, {QStringLiteral("space"), QStringLiteral(" ")},
                                                                                    {QStringLiteral("."), QStringLiteral(".")}, {QStringLiteral("nothing"), QString()}});
        row = secondOptions(&m_signsLabel);
        m_signs = addCombo(row, "signs", {}, {{QStringLiteral("Safe everywhere"), ToolLogic::SafeSigns}, {QStringLiteral("Many signs"), ToolLogic::ManySigns},
                                              {QStringLiteral("All signs"), ToolLogic::AllSigns}, {QStringLiteral("My own"), QVariant()}, {QStringLiteral("None"), QString()}});
        m_signs->setToolTip(QStringLiteral("Safe everywhere: signs that need no quotes in shells, YAML, TOML, .env and INI files, connection strings and web addresses.\n"
                                           "The others can break there: $ & ! in a shell, # : in a configuration file, @ / ? in a web address."));
        m_signSet = addEdit(row, "signSet", {}, QStringLiteral("none"), ToolLogic::SafeSigns);
        m_signSet->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        m_signSet->setToolTip(QStringLiteral("The signs used. Type here to choose your own."));
        m_signSet->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[!-/:-@\\[-`{-~]*")), m_signSet));
        row = addRow();
        m_strength = addLabel(row, {});
        m_strength->setObjectName(QStringLiteral("strength"));
        row->addStretch();
        auto *copyAll = addSideButton(row, "copyAll", QStringLiteral("Copy All"));
        copyAll->setIcon(lineIcon(LineIcon::Copy));
        connect(copyAll, &QPushButton::clicked, this, [this] { copyTimed(report()); });
        for (int i = 0; i < 5; ++i) {
            row = addRow();
            auto *line = new QLineEdit(this);
            line->setReadOnly(true);
            line->setObjectName(QStringLiteral("made%1").arg(i + 1));
            line->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
            row->addWidget(line, 1);
            auto *copy = new IconButton(LineIcon::Copy, QStringLiteral("Copy"), this);
            copy->setObjectName(QStringLiteral("copy%1").arg(i + 1));
            row->addWidget(copy);
            connect(copy, &QPushButton::clicked, this, [this, line] { copyTimed(line->text()); });
            m_lines << line;
        }
        body()->addStretch();
        connect(m_length, &QSpinBox::valueChanged, m_slider, &QSlider::setValue);
        connect(m_slider, &QSlider::valueChanged, m_length, &QSpinBox::setValue);
        connect(m_length, &QSpinBox::valueChanged, this, [this] { start(); });
        connect(m_kind, &QComboBox::currentIndexChanged, this, [this] { showKind(); });
        connect(m_separator, &QComboBox::currentIndexChanged, this, [this] { start(); });
        connect(m_signs, &QComboBox::currentIndexChanged, this, [this] {
            if (const auto set = m_signs->currentData(); set.isValid())
                m_signSet->setText(set.toString());
            else
                m_signSet->setFocus();
        });
        connect(m_signSet, &QLineEdit::textEdited, this, [this] { m_signs->setCurrentIndex(m_signs->findText(QStringLiteral("My own"))); });
        connect(m_signSet, &QLineEdit::textChanged, this, [this] { start(); });
        for (auto *check : {m_upper, m_lower, m_digits, m_plain})
            connect(check, &QCheckBox::toggled, this, [this] { start(); });
        showKind();
    }
    QString report() const override
    {
        QStringList made;
        for (const auto *line : m_lines)
            made << line->text();
        return made.join(QLatin1Char('\n'));
    }

protected:
    void start() override
    {
        using K = ToolLogic::PasswordRules::Kind;
        ToolLogic::PasswordRules rules;
        rules.kind = K(m_kind->currentData().toInt());
        rules.length = m_length->value();
        rules.upper = m_upper->isChecked();
        rules.lower = m_lower->isChecked();
        rules.digits = m_digits->isChecked();
        rules.signs = m_signSet->text();
        rules.noLookalikes = m_plain->isChecked();
        rules.separator = m_separator->currentData().toString();
        for (auto *line : std::as_const(m_lines)) {
            line->setText(ToolLogic::password(rules, wordList()));
            line->setCursorPosition(0);
        }
        const bool uuid = rules.kind == K::Uuid4 || rules.kind == K::Uuid7;
        const bool none = m_lines.constFirst()->text().isEmpty();
        m_strength->setText(none ? QStringLiteral("Choose at least one kind of characters.") : uuid ? QStringLiteral("Unique, but not a secret: do not use one as a password.")
                                                                                                   : QStringLiteral("Strength: %1").arg(ToolLogic::strengthText(ToolLogic::passwordBits(rules, wordList().size()))));
        const int seconds = ToolPreferences::load().clipboardSeconds;
        setStatus(seconds > 0 ? QStringLiteral("Copied passwords leave the clipboard after %1 s.").arg(seconds) : QString(), Mood::Ready);
    }

private:
    void copyTimed(const QString &text)
    {
        if (text.isEmpty())
            return;
        copySecret(text);
        const int seconds = ToolPreferences::load().clipboardSeconds;
        setStatus(seconds > 0 ? QStringLiteral("Copied. It leaves the clipboard in %1 s.").arg(seconds) : QStringLiteral("Copied."));
    }
    void showKind()
    {
        using K = ToolLogic::PasswordRules::Kind;
        const auto kind = K(m_kind->currentData().toInt());
        struct Range
        {
            int from, to, value;
            const char *label;
        };
        const Range range = kind == K::Words ? Range{3, 20, 7, "Words:"} : kind == K::Pin ? Range{4, 32, 6, "Digits:"} : kind == K::Hex ? Range{8, 128, 32, "Bytes:"} : Range{4, 128, 20, "Length:"};
        mainPlace(QString::fromLatin1(range.label));
        {
            const QSignalBlocker one(m_length), two(m_slider);
            m_length->setRange(range.from, range.to);
            m_slider->setRange(range.from, range.to);
            m_length->setValue(range.value);
            m_slider->setValue(range.value);
        }
        const bool uuid = kind == K::Uuid4 || kind == K::Uuid7;
        m_length->setEnabled(!uuid);
        m_slider->setEnabled(!uuid);
        // Each kind shows its own options only; the rows stay, so nothing moves.
        const bool plain = kind == K::Password;
        m_lettersLabel->setText(plain ? QStringLiteral("Letters:") : kind == K::Words ? QStringLiteral("Between:") : QString());
        m_signsLabel->setText(plain ? QStringLiteral("Signs:") : QString());
        m_separator->setVisible(kind == K::Words);
        for (auto *field : std::initializer_list<QWidget *>{m_upper, m_lower, m_digits, m_plain, m_signs, m_signSet})
            field->setVisible(plain);
        start();
    }

    QComboBox *m_kind, *m_separator, *m_signs;
    QLineEdit *m_signSet;
    QLabel *m_lettersLabel, *m_signsLabel;
    QLabel *m_strength;
    QSlider *m_slider;
    QSpinBox *m_length;
    QCheckBox *m_upper, *m_lower, *m_digits, *m_plain;
    QList<QLineEdit *> m_lines;
};

// ---- Hashes ----

const std::pair<const char *, QCryptographicHash::Algorithm> Methods[] = {
    {"MD5", QCryptographicHash::Md5}, {"SHA-1", QCryptographicHash::Sha1}, {"SHA-256", QCryptographicHash::Sha256}, {"SHA-384", QCryptographicHash::Sha384},
    {"SHA-512", QCryptographicHash::Sha512}, {"SHA3-256", QCryptographicHash::Sha3_256}, {"SHA3-512", QCryptographicHash::Sha3_512}, {"BLAKE2b-512", QCryptographicHash::Blake2b_512}};

class HashPage final : public ToolPage
{
public:
    HashPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("hashes"), QStringLiteral("sha256sum, md5sum"), QStringLiteral("hashes"), QStringLiteral("Checksums of a text or a file, and whether they are the ones expected."),
                    QStringLiteral("md5 sha1 sha256 sha512 checksum hmac crc32 verify"), Runs::Here, true}, place, parent)
    {
        setStartText(QStringLiteral("Calculate"));
        m_file = mainEdit("file", QStringLiteral("File:"), QStringLiteral("empty: the text below"));
        useBrowse(QStringLiteral("File to Check"));
        QList<QPair<QString, QVariant>> kinds{{QStringLiteral("All methods"), QString()}, {QStringLiteral("CRC-32"), QStringLiteral("CRC-32")}};
        for (const auto &[name, method] : Methods)
            kinds << qMakePair(QString::fromLatin1(name), QVariant(QString::fromLatin1(name)));
        m_kind = useKind("kind", kinds);
        auto *row = options();
        m_key = addEdit(row, "key", QStringLiteral("key"), QStringLiteral("only for HMAC"));
        m_expected = addEdit(row, "expected", QStringLiteral("expected"), QStringLiteral("paste a checksum to compare"));
        m_text = addText("text", false, 1);
        m_text->setPlaceholderText(QStringLiteral("text"));
        m_table = addTable({QStringLiteral("Method"), QStringLiteral("Hash")}, {120, 600}, 3);
        connect(m_kind, &QComboBox::currentIndexChanged, this, [this] {
            if (!m_hashes.isEmpty() && !running())
                show(m_hashes);
        });
        connect(m_text, &QPlainTextEdit::textChanged, this, [this] { if (m_file->text().isEmpty()) start(); });
        connect(m_key, &QLineEdit::textChanged, this, [this] { if (m_file->text().isEmpty()) start(); });
        connect(m_expected, &QLineEdit::textChanged, this, [this] { compare(); });
        connect(m_file, &QLineEdit::textChanged, this, [this](const QString &path) { m_text->setEnabled(path.isEmpty()); });
    }

protected:
    void start() override
    {
        const QByteArray key = m_key->text().toUtf8();
        const QString path = m_file->text().trimmed();
        if (path.isEmpty()) {
            const QByteArray data = m_text->toPlainText().toUtf8();
            QStringList hashes{QString::number(crc32(0, reinterpret_cast<const Bytef *>(data.constData()), uInt(data.size())), 16).rightJustified(8, QLatin1Char('0'))};
            for (const auto &[name, method] : Methods)
                hashes << QString::fromLatin1((key.isEmpty() ? QCryptographicHash::hash(data, method) : QMessageAuthenticationCode::hash(data, key, method)).toHex());
            m_what = QStringLiteral("%1 bytes of text").arg(data.size());
            show(hashes);
            return;
        }
        auto file = std::make_shared<QFile>(path);
        if (!file->open(QIODevice::ReadOnly)) {
            setStatus(QStringLiteral("%1 cannot be read: %2").arg(path, file->errorString()), true);
            return;
        }
        auto *run = begin(QStringLiteral("Reading %1…").arg(QFileInfo(path).fileName()));
        auto *watcher = new QFutureWatcher<QStringList>(run);
        auto promise = std::make_shared<QPromise<QStringList>>();
        connect(watcher, &QFutureWatcherBase::progressValueChanged, run, [this](int percent) { setStatus(QStringLiteral("Reading… %1 %").arg(percent)); });
        connect(watcher, &QFutureWatcherBase::finished, run, [this, watcher, size = file->size()] {
            const auto result = watcher->future().resultCount() > 0 ? watcher->result() : QStringList();
            if (result.isEmpty()) {
                finish(QStringLiteral("The file could not be read to its end."), true);
                return;
            }
            m_what = QStringLiteral("%1 bytes of the file").arg(size);
            finish({});
            show(result);
        });
        watcher->setFuture(promise->future());
        // Stopping only leaves the thread to notice it.
        connect(run, &QObject::destroyed, qApp, [future = promise->future()]() mutable { future.cancel(); });
        QThreadPool::globalInstance()->start([promise, file, key] {
            promise->start();
            promise->setProgressRange(0, 100);
            std::vector<std::unique_ptr<QCryptographicHash>> plain;
            std::vector<std::unique_ptr<QMessageAuthenticationCode>> keyed;
            for (const auto &[name, method] : Methods) {
                if (key.isEmpty())
                    plain.push_back(std::make_unique<QCryptographicHash>(method));
                else
                    keyed.push_back(std::make_unique<QMessageAuthenticationCode>(method, key));
            }
            uLong crc = 0;
            qint64 done = 0;
            const qint64 size = qMax<qint64>(1, file->size());
            QByteArray block(1024 * 1024, '\0');
            for (;;) {
                if (promise->isCanceled())
                    break;
                const qint64 count = file->read(block.data(), block.size());
                if (count < 0) {
                    promise->finish();
                    return;
                }
                if (count == 0)
                    break;
                const QByteArrayView part(block.constData(), count);
                crc = crc32(crc, reinterpret_cast<const Bytef *>(block.constData()), uInt(count));
                for (auto &hash : plain)
                    hash->addData(part);
                for (auto &hash : keyed)
                    hash->addData(part);
                done += count;
                promise->setProgressValue(int(qMin<qint64>(99, 100 * done / size)));
            }
            QStringList hashes{QString::number(crc, 16).rightJustified(8, QLatin1Char('0'))};
            for (auto &hash : plain)
                hashes << QString::fromLatin1(hash->result().toHex());
            for (auto &hash : keyed)
                hashes << QString::fromLatin1(hash->result().toHex());
            promise->addResult(hashes);
            promise->finish();
        });
    }

private:
    void show(const QStringList &hashes)
    {
        m_hashes = hashes;
        m_table->clear();
        const QString only = m_kind->currentData().toString();
        if (only.isEmpty() || only == QStringLiteral("CRC-32"))
            m_table->add({QStringLiteral("CRC-32"), hashes.value(0)});
        int index = 1;
        const bool keyed = !m_key->text().isEmpty();
        for (const auto &[name, method] : Methods) {
            const QString hash = hashes.value(index++);
            if (only.isEmpty() || only == QLatin1String(name))
                m_table->add({(keyed ? QStringLiteral("HMAC-%1") : QStringLiteral("%1")).arg(QLatin1String(name)), hash});
        }
        compare();
    }
    void compare()
    {
        // "hash  file" lines, as sha256sum writes them, and "sha256:hash".
        QString expected = m_expected->text().trimmed().section(QLatin1Char(' '), 0, 0).section(QLatin1Char(':'), -1).toLower();
        QString found;
        for (int row = 0; row < m_table->topLevelItemCount(); ++row) {
            auto *item = m_table->topLevelItem(row);
            const bool same = !expected.isEmpty() && item->text(1) == expected;
            if (same)
                found = item->text(0);
            for (int column = 0; column < 2; ++column)
                ToolTable::mark(item, column, same ? Mark::Good : Mark::None);
        }
        if (m_table->topLevelItemCount() == 0)
            return;
        setStatus(expected.isEmpty() ? m_what + QLatin1Char('.') : found.isEmpty() ? QStringLiteral("NOT the expected checksum (%1).").arg(m_what) : QStringLiteral("As expected: %1 fits (%2).").arg(found, m_what),
                  !expected.isEmpty() && found.isEmpty());
    }

    QLineEdit *m_file, *m_key, *m_expected;
    QPlainTextEdit *m_text;
    ToolTable *m_table;
    QString m_what;
    QStringList m_hashes; // the last ones, of every method
    QComboBox *m_kind;
};

// What a status adds when a box shows only the start (PanelMenu::showStart).
QString partText(const QString &part)
{
    return part.isEmpty() ? QString() : QStringLiteral(" Shown: %1; Copy All and Save… in the box's menu give all of it.").arg(part);
}

// ---- Encode and decode ----

class EncodingPage final : public ToolPage
{
public:
    EncodingPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("encode"), QStringLiteral("base64, xxd"), QStringLiteral("encode and decode"), QStringLiteral("Base64, hexadecimal, web addresses, HTML and JSON, both ways."),
                    QStringLiteral("base64 url percent html hex json format pretty"), Runs::Here, true}, place, parent)
    {
        setStartText(QStringLiteral("Encode"));
        using E = ToolLogic::Encoding;
        m_file = mainEdit("file", QStringLiteral("File:"), QStringLiteral("empty: the text below"));
        useBrowse(QStringLiteral("File to Encode or Decode"));
        m_kind = useKind("kind", {{QStringLiteral("Base64"), int(E::Base64)}, {QStringLiteral("Base64 for web addresses"), int(E::Base64Url)}, {QStringLiteral("Hexadecimal"), int(E::Hex)},
                                  {QStringLiteral("Web address (%20)"), int(E::Url)}, {QStringLiteral("HTML (&amp;)"), int(E::Html)}, {QStringLiteral("JSON"), int(E::Json)}});
        startsAtOnce();
        auto *row = options();
        m_action = addCombo(row, "action", {}, {{QStringLiteral("Encode"), true}, {QStringLiteral("Decode"), false}});
        m_action->setMinimumContentsLength(9);
        m_swap = addButton(row, "swap", QStringLiteral("Result back up"), SwapHelp);
        m_input = addText("input", false);
        m_input->setPlaceholderText(QStringLiteral("text to encode or decode"));
        m_output = addText("output", true);
        connect(m_swap, &QPushButton::clicked, this, [this] {
            m_file->clear();
            m_input->setPlainText(m_output->toPlainText());
        });
        connect(m_file, &QLineEdit::textChanged, this, [this](const QString &path) { m_input->setEnabled(path.isEmpty()); });
        connect(m_kind, &QComboBox::currentIndexChanged, this, [this] {
            const bool json = m_kind->currentData().toInt() == int(E::Json);
            m_action->setItemText(0, json ? QStringLiteral("In one line") : QStringLiteral("Encode"));
            m_action->setItemText(1, json ? QStringLiteral("Lay out") : QStringLiteral("Decode"));
        });
        connect(m_action, &QComboBox::currentTextChanged, this, [this] {
            setStartText(m_kind->currentData().toInt() == int(ToolLogic::Encoding::Json) ? QStringLiteral("Convert") : m_action->currentText());
        });
    }

protected:
    void start() override
    {
        const auto kind = ToolLogic::Encoding(m_kind->currentData().toInt());
        const bool encode = m_action->currentData().toBool();
        QByteArray input, result;
        if (!content(m_input, &input))
            return;
        QString problem;
        if (!encode || kind == ToolLogic::Encoding::Json)
            result = ToolLogic::decode(kind, input, &problem);
        if (encode && problem.isEmpty())
            result = ToolLogic::encode(kind, input);
        const QString text = QString::fromUtf8(result);
        // Not text: as hexadecimal, so nothing is lost or misread.
        const bool binary = !encode && (text.toUtf8() != result || result.contains('\0'));
        const QString part = PanelMenu::showStart(m_output, binary ? QString::fromLatin1(result.toHex(' ')) : text);
        m_swap->setEnabled(part.isEmpty());
        m_swap->setToolTip(part.isEmpty() ? SwapHelp : QStringLiteral("Too long to write in: save the result and choose it as the file"));
        setStatus(!problem.isEmpty() ? problem : QStringLiteral("%1 bytes became %2%3.").arg(input.size()).arg(result.size()).arg(binary ? QStringLiteral(" that are not text, shown as hexadecimal") : QString()) + partText(part),
                  !problem.isEmpty());
    }

private:
    static inline const QString SwapHelp = QStringLiteral("Takes the result as the next text");
    QLineEdit *m_file;
    QPushButton *m_swap;
    QComboBox *m_action;
    QComboBox *m_kind;
    QPlainTextEdit *m_input, *m_output;
};

// ---- JWT ----

class TokenPage final : public ToolPage
{
public:
    TokenPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("jwt"), QStringLiteral("jwt"), QStringLiteral("log-on tokens"), QStringLiteral("What a log-on token of a web service (JSON Web Token) says, and whether its signature is right. It stays on this computer."),
                    QStringLiteral("json web token bearer oauth oidc claims signature"), Runs::Here, true}, place, parent)
    {
        setStartText(QStringLiteral("Check"));
        m_file = mainEdit("file", QStringLiteral("File:"), QStringLiteral("empty: the token below"));
        useBrowse(QStringLiteral("File with a Token"));
        startsAtOnce();
        auto *row = options();
        m_key = addEdit(row, "key", QStringLiteral("key"), QStringLiteral("to check the signature: the shared secret, or the public key"));
        m_key->setToolTip(QStringLiteral("For HS… the shared secret; else the issuer's public key or certificate, pasted whole (-----BEGIN …)"));
        m_base64 = addCheck(row, "base64", QStringLiteral("in Base64"), false, QStringLiteral("The shared secret is written in Base64"));
        m_text = addText("token", false, 2);
        m_text->setPlaceholderText(QStringLiteral("paste the token: eyJ…"));
        m_table = addTable({QStringLiteral("What"), QStringLiteral("Says")}, {150, 500}, 3);
        m_content = addText("content", true, 3);
        connect(m_text, &QPlainTextEdit::textChanged, this, [this] { start(); });
        connect(m_key, &QLineEdit::textChanged, this, [this] { start(); });
        connect(m_file, &QLineEdit::textChanged, this, [this](const QString &path) {
            m_text->setEnabled(path.isEmpty());
            if (path.isEmpty())
                start();
        });
        connect(m_base64, &QCheckBox::toggled, this, [this] { start(); });
    }

protected:
    void start() override
    {
        m_table->clear();
        m_content->clear();
        QByteArray data;
        if (!content(m_text, &data))
            return;
        const QString text = QString::fromUtf8(data).trimmed();
        if (text.isEmpty()) {
            setStatus(QStringLiteral("Enter a token, or choose a file with one."), Mood::Ready);
            return;
        }
        const auto token = ToolLogic::readToken(text, QDateTime::currentSecsSinceEpoch());
        if (!token.valid) {
            setStatus(token.problem, true);
            return;
        }
        bool bad = false;
        for (const auto &[name, value] : token.claims) {
            const bool wrong = value.contains(QStringLiteral("EXPIRED")) || value.contains(QStringLiteral("NOT VALID"));
            bad = bad || wrong;
            m_table->add({name, value}, wrong ? Mark::Bad : Mark::None, 1);
        }
        const QString part = PanelMenu::showStart(m_content, token.header + QStringLiteral("\n\n") + token.payload);
        const QByteArray key = m_key->text().toUtf8();
        const bool unsignedToken = token.algorithm.isEmpty() || token.algorithm.compare(QStringLiteral("none"), Qt::CaseInsensitive) == 0;
        if (key.trimmed().isEmpty() && !unsignedToken) {
            setStatus(QStringLiteral("The signature was not checked: enter the key.") + partText(part), bad ? Mood::Bad : Mood::Doubtful);
            return;
        }
        bool good = false;
        const QString result = ToolLogic::checkToken(token, key, m_base64->isChecked(), &good);
        m_table->add({QStringLiteral("Signature"), result}, good ? Mark::Good : Mark::Bad, 1);
        setStatus((good && bad ? result + QStringLiteral(" But see its times.") : result) + partText(part), !good || bad);
    }

private:
    QLineEdit *m_file, *m_key;
    QPlainTextEdit *m_text, *m_content;
    QCheckBox *m_base64;
    ToolTable *m_table;
};

// ---- Time stamps ----

class StampPage final : public ToolPage
{
public:
    StampPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("stamps"), QStringLiteral("date"), QStringLiteral("time stamps"), QStringLiteral("One moment in all the ways computers write it. Understands them all."),
                    QStringLiteral("unix epoch iso 8601 date timezone filetime convert"), Runs::Here, true}, place, parent)
    {
        setStartText(QStringLiteral("Convert"));
        m_time = mainEdit("time", QStringLiteral("Time:"), QStringLiteral("1766841000, 2026-12-27T14:30:00Z, Sun, 27 Dec 2026 14:30:00 +0000, a Windows file time…"));
        QList<QPair<QString, QVariant>> zones{{QStringLiteral("Zone: here"), QString()}};
        for (const auto &zone : QTimeZone::availableTimeZoneIds())
            zones << qMakePair(QString::fromLatin1(zone), QVariant(QString::fromLatin1(zone)));
        m_zone = useKind("zone", zones);
        m_zone->setEditable(true);
        startsAtOnce();
        auto *row = options();
        m_other = addEdit(row, "other", QStringLiteral("compare with"), QStringLiteral("another time, for how long it is between them"));
        connect(addButton(row, "now", QStringLiteral("Now"), QStringLiteral("Takes this moment")), &QPushButton::clicked, this, [this] { now(); });
        m_table = addTable({QStringLiteral("Form"), QStringLiteral("Time")}, {180, 500});
        connect(m_time, &QLineEdit::textChanged, this, [this] { show(); });
        connect(m_other, &QLineEdit::textChanged, this, [this] { show(); });
        connect(m_zone, &QComboBox::currentTextChanged, this, [this] { show(); });
        now();
    }

protected:
    void start() override
    {
        if (m_time->text().trimmed().isEmpty())
            now();
        else
            show();
    }

private:
    void now() { m_time->setText(QString::number(QDateTime::currentSecsSinceEpoch())); }
    void show()
    {
        m_table->clear();
        qint64 time = 0, other = 0;
        QString kind, otherKind;
        if (m_time->text().trimmed().isEmpty()) {
            setStatus({});
            return;
        }
        if (!ToolLogic::readTime(m_time->text(), &time, &kind)) {
            setStatus(QStringLiteral("This is not a time OpsRemote understands."), true);
            return;
        }
        const QByteArray zone = m_zone->currentText().trimmed().toLatin1();
        const bool known = QTimeZone::isTimeZoneIdAvailable(zone);
        for (const auto &[name, value] : ToolLogic::timeForms(time, known ? zone : QByteArray(), QDateTime::currentMSecsSinceEpoch()))
            m_table->add({name, value});
        QString status = QStringLiteral("Read as %1.").arg(kind);
        if (!known && zone != "here" && !zone.isEmpty())
            status += QStringLiteral(" \"%1\" is not a time zone.").arg(QString::fromLatin1(zone));
        if (!m_other->text().trimmed().isEmpty()) {
            if (ToolLogic::readTime(m_other->text(), &other, &otherKind)) {
                const qint64 seconds = std::abs(other - time) / 1000;
                m_table->add({QStringLiteral("Between the two"), QStringLiteral("%1 days, %2 h, %3 min, %4 s (%5 s)").arg(seconds / 86400).arg(seconds / 3600 % 24).arg(seconds / 60 % 60).arg(seconds % 60).arg(seconds)}, Mark::Good, 1);
            } else {
                status += QStringLiteral(" The second one is not a time.");
            }
        }
        setStatus(status);
    }

    QLineEdit *m_time, *m_other;
    QComboBox *m_zone;
    ToolTable *m_table;
};

}

namespace ToolPages {
ToolPage *passwords(ToolPlace *place, QWidget *parent) { return new PasswordsPage(place, parent); }
ToolPage *hashes(ToolPlace *place, QWidget *parent) { return new HashPage(place, parent); }
ToolPage *encodings(ToolPlace *place, QWidget *parent) { return new EncodingPage(place, parent); }
ToolPage *tokens(ToolPlace *place, QWidget *parent) { return new TokenPage(place, parent); }
ToolPage *timeStamps(ToolPlace *place, QWidget *parent) { return new StampPage(place, parent); }
}
