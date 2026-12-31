// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "layoutcheck.h"
#include "testhooks.h"
#include "looks.h"
#include "mainwindow_p.h"
#include "nettoolstest.h"
#include "seethroughtest.h"
#include "passwordstest.h"
#include "tabletest.h"
#include "themetest.h"
#include "networktools.h"
#include "appdirs.h"
#include "mainwindow.h"
#include "sessionendedpanel.h"
#include "sftppanel.h"
#include "windowfit.h"
#include "rdppage.h"
#include <qtermwidget.h>
#include "filetransfertest.h"
#include "statusindicators.h"
#include "panebars.h"
#include "picturecolours.h"
#include "preferences.h"
#include "filespage.h"
#include "systemcredentials.h"
#include "terminalpage.h"
#include <QHostAddress>
#include <QTcpServer>
#include <QAbstractButton>
#include <QApplication>
#include <csignal>
#include <cstdlib>
#include <functional>
#include <QUrlQuery>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QTabWidget>
#include <QPushButton>
#include <QDir>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QPointer>
#include <QFile>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QClipboard>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QBuffer>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QSet>
#include <QMessageBox>
#include <QCheckBox>
#include <QSpinBox>
#include <QFrame>
#include <QLabel>
#include <QFormLayout>
#include <QAbstractSpinBox>
#include <QUrl>
#include <QHeaderView>
#include <QToolTip>
#include <QHelpEvent>
#include <QScrollBar>
#include <QThread>
#include <QTimer>
#include <QTreeView>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QTabBar>
#include <QStyleOptionComboBox>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <openssl/provider.h>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <thread>

int runHeadlessTest()
{
    // OPSREMOTE_TEST_SETTINGS_SNAPSHOT=file (tests): every setting with its
    // defaults (tests/settings-migration/schema.yaml), without reading or
    // writing the real settings.
    if (const auto snapshot = qEnvironmentVariable("OPSREMOTE_TEST_SETTINGS_SNAPSHOT"); !snapshot.isEmpty()) {
        QFile file(snapshot);
        return file.open(QIODevice::WriteOnly) && file.write(settingsSnapshot()) > 0 ? 0 : 1;
    }
    // For automated tests: a write, read, and remove in the system credential
    // store, reported to the file OPSREMOTE_TEST_CREDENTIALS names.
    if (const auto report = qEnvironmentVariable("OPSREMOTE_TEST_CREDENTIALS"); !report.isEmpty()) {
        QString error;
        QStringList lines;
        lines << QStringLiteral("available: %1").arg(SystemCredentials::isAvailable(&error)) + QLatin1Char(' ') + error;
        lines << QStringLiteral("write: %1 %2").arg(SystemCredentials::write(QStringLiteral("opsremote-selftest"), QStringLiteral("pässwörd 123"), &error)).arg(error);
        lines << QStringLiteral("read: '%1' %2").arg(SystemCredentials::read(QStringLiteral("opsremote-selftest"), &error), error);
        lines << QStringLiteral("remove: %1 %2").arg(SystemCredentials::remove(QStringLiteral("opsremote-selftest"), &error)).arg(error);
        lines << QStringLiteral("gone: %1").arg(SystemCredentials::read(QStringLiteral("opsremote-selftest")).isNull());
        QFile file(report);
        if (file.open(QIODevice::WriteOnly))
            file.write(lines.join(QLatin1Char('\n')).toUtf8() + '\n');
        return 0;
    }
    // OPSREMOTE_TEST_KUBECONFIG=token|certificate: prints the kubeconfig made
    // for https://192.0.2.9:6443 (token "secret-token", namespace "web").
    if (const auto kind = qEnvironmentVariable("OPSREMOTE_TEST_KUBECONFIG"); !kind.isEmpty()) {
        LocalSessionOptions options;
        options.kubeAuth = kind;
        options.server = QStringLiteral("https://192.0.2.9:6443");
        options.caFile = QStringLiteral("/tmp/ca.pem");
        options.clientCertificate = QStringLiteral("/tmp/client.pem");
        options.clientKey = QStringLiteral("/tmp/client-key.pem");
        options.kubeNamespace = QStringLiteral("web");
        std::fprintf(stdout, "%s\n", qUtf8Printable(generatedKubeconfig(options, QStringLiteral("secret-token"))));
        return 0;
    }
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_FILES"); !spec.isEmpty())
        return runFileTransferTest(spec);
    if (const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_SERVERS"); !folder.isEmpty())
        return runLocalServersTest(folder);
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_TUNNEL"); !spec.isEmpty())
        return runTunnelTest(spec);
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_TUNNEL_RUNNER"); !spec.isEmpty())
        return runTunnelRunnerTest(spec);
    if (const auto path = qEnvironmentVariable("OPSREMOTE_TEST_SSHCONFIG"); !path.isEmpty())
        return runSshConfigTest(path);
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_RUNCOMMAND"); !spec.isEmpty())
        return runRunCommandTest(spec);
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_STREAM"); !spec.isEmpty())
        return runStreamTest(spec);
    if (const auto host = qEnvironmentVariable("OPSREMOTE_TEST_XDMCP"); !host.isEmpty())
        return runXdmcpTest(host);
    if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_HTTP") > 0)
        return runHttpTest();
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_FOLLOW"); !spec.isEmpty())
        return runFollowTest(spec);
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_SSHDROP"); !spec.isEmpty())
        return runSshDropTest(spec);
    // OPSREMOTE_TEST_LINKS=1: what a Ctrl+click does with links of each kind,
    // from a remote and a local session (TerminalPage::linkAction).
    if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_LINKS") > 0) {
        static const char *names[] = {"open", "ask", "refuse"};
        for (const char *link : {"https://example.com/a", "http://example.com", "ftp://example.com/f", "mailto:a@b.c",
                                 "file:///etc/passwd", "file://host/share/x.exe", "smb://host/share/x.exe",
                                 "search-ms:query=x", "ms-msdt:/id", "ssh://host"}) {
            const QUrl url(QString::fromLatin1(link));
            std::printf("link %s: remote %s, local %s\n", link,
                        names[int(TerminalPage::linkAction(url, false))], names[int(TerminalPage::linkAction(url, true))]);
        }
        // OPSREMOTE_TEST_LINKS_PICTURE=file: the question for an smb link.
        if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_LINKS_PICTURE"); !file.isEmpty()) {
            std::unique_ptr<QMessageBox> box(TerminalPage::openLinkQuestion(QUrl(QStringLiteral("smb://fileserver/share/setup.exe")), nullptr));
            box->show();
            QCoreApplication::processEvents();
            box->grab().save(file);
        }
        return 0;
    }
    // OPSREMOTE_TEST_PRIVATE_FILES=folder: a private folder with a file in
    // it, a private file, and a backup, each with who may use it
    // (ownerOnlyReport: Linux 600/700; Windows protected, no other accounts).
    if (const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_PRIVATE_FILES"); !folder.isEmpty()) {
        const QString keys = QDir(folder).filePath(QStringLiteral("keys"));
        makePrivateFolder(keys);
        QFile key(QDir(keys).filePath(QStringLiteral("made-by-other-code")));
        if (key.open(QIODevice::WriteOnly))
            key.write("secret");
        key.close();
        const QString file = QDir(folder).filePath(QStringLiteral("vault"));
        savePrivateFile(file, "secret");
        for (const auto &[name, path] : {std::pair{"folder", keys}, {"file in folder", key.fileName()}, {"file", file}})
            std::printf("private %s: %s\n", name, qPrintable(ownerOnlyReport(path)));
        // A vault in settings/, backed up and restored (code-security S12):
        // the backup's copy and the restored file stay owner-only.
        const QString vault = portableFilePath(QStringLiteral("settings/credentials.vault"));
        savePrivateFile(vault, "secret vault");
        QString error;
        const QString backup = createBackup(&error);
        if (backup.isEmpty()) {
            std::printf("private backup: failed %s\n", qPrintable(error));
            return 1;
        }
        std::printf("private backup copy: %s\n",
                    qPrintable(ownerOnlyReport(QDir(backup).filePath(QStringLiteral("credentials.vault")))));
        QFile::remove(vault);
        if (!restoreBackup(QFileInfo(backup).fileName(), &error)) {
            std::printf("private restore: failed %s\n", qPrintable(error));
            return 1;
        }
        std::printf("private restored file: %s\n", qPrintable(ownerOnlyReport(vault)));
        return 0;
    }
    // OPSREMOTE_TEST_SETTINGS_CACHE=1: settings.yaml read through the cache:
    // a value, the same after another program rewrote the file, after a save
    // here, and how long 1000 reads take (an own settings folder only).
    if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_SETTINGS_CACHE") > 0) {
        const QString path = portableFilePath(QStringLiteral("settings/settings.yaml"));
        const auto timeout = [] { return loadSshPreferences().connectTimeout; };
        QDir().mkpath(QFileInfo(path).absolutePath());
        const auto writeOutside = [&path](int seconds) {
            QFile file(path);
            if (file.open(QIODevice::WriteOnly))
                file.write(QStringLiteral("ssh:\n  connect_timeout: %1\n").arg(seconds).toUtf8());
        };
        writeOutside(21);
        std::printf("cache: first %d\n", timeout());
        // A file's time has milliseconds here (on FAT sticks two seconds),
        // so another program's write shows only after that much.
        QThread::msleep(20);
        writeOutside(42);
        std::printf("cache: after another program wrote %d\n", timeout());
        auto ssh = loadSshPreferences();
        ssh.connectTimeout = 63;
        saveSshPreferences(ssh);
        std::printf("cache: after a save here %d\n", timeout());
        QElapsedTimer clock;
        clock.start();
        int sum = 0;
        for (int index = 0; index < 1000; ++index)
            sum += timeout();
        std::printf("cache: 1000 reads in %lld ms (%d)\n", qlonglong(clock.elapsed()), sum / 1000);
        return 0;
    }
    // OPSREMOTE_TEST_REMOTE_FILE: private files sent to the server (filetransfertest.h).
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_REMOTE_FILE"); !spec.isEmpty())
        return runRemoteFileTest(spec);
    return -1;
}

namespace {

// A status with the line below it ("status | more"), whole even when cut;
// any other label's text.
QString tunnelStatus(const QLabel *label)
{
    const auto whole = [](const QLabel *line) {
        return (line->toolTip().isEmpty() ? line->text() : line->toolTip()).simplified();
    };
    if (label->parentWidget()->objectName() == QStringLiteral("tunnelStatus"))
        for (const auto *line : label->parentWidget()->findChildren<QLabel *>())
            if (line != label && !line->text().isEmpty())
                return QStringLiteral("%1 | %2").arg(whole(label), whole(line));
    return whole(label);
}

// The mouse as a user moves it: pressed at from, moved to to, released.
void dragMouse(QWidget *widget, QPointF from, QPointF to)
{
    const auto send = [widget](QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::MouseButtons held) {
        QMouseEvent event(type, at, widget->mapToGlobal(at), button, held, Qt::NoModifier);
        QApplication::sendEvent(widget, &event);
    };
    send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, (from + to) / 2, Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
}

void judgeLook(int *faults, const QString &what, const QString &seen, bool good)
{
    *faults += good ? 0 : 1;
    std::printf("look %s: %s, %s\n", qPrintable(what), qPrintable(seen), good ? "good" : "FAULT");
}

// The second part of checkLook(): the window's picture, its bars and what
// stands on them. Closes the window when done.
void showAndMeasureWindow(MainWindow &window, TerminalPage *page, QTermWidget *terminal, QWidget *display,
                          const QString &file, int *faults)
{
    // The window's picture, with ordinary output, and its bars.
    page->setAppearance({});
    QTimer::singleShot(1000, &window, [=] {
        const QByteArray shown = "\x1b[0m\x1b[2J\x1b[H\x1b[?25h"
            "PS C:\\> \x1b[93mGet-ChildItem\x1b[0m \x1b[90m-Force\x1b[0m \x1b[36m'C:\\Temp'\x1b[0m\r\n"
            "\x1b[93mWARNING: bright yellow\x1b[0m  \x1b[33myellow\x1b[0m  \x1b[92mbright green\x1b[0m  "
            "\x1b[96mbright cyan\x1b[0m  \x1b[97mbright white\x1b[0m  \x1b[37mwhite\x1b[0m\r\n"
            "\x1b[30mblack\x1b[0m  \x1b[34mblue\x1b[0m  \x1b[94mbright blue\x1b[0m  \x1b[91mbright red\x1b[0m  "
            "\x1b[95mbright magenta\x1b[0m\r\n"
            "\x1b[7;93m selected look \x1b[0m  \x1b[93;44m on blue \x1b[0m  \x1b[30;43m on yellow \x1b[0m\r\n"
            "\x1b[93m\xe2\x94\x8c\xe2\x94\x80\xe2\x94\x80\xe2\x94\x90 \xe2\x96\x88\xe2\x96\x88 lines and blocks keep their colour\x1b[0m\r\n";
        terminal->receiveData(shown.constData(), int(shown.size()));
    });
    QTimer::singleShot(1500, &window, [=, &window] {
        const QImage shot = window.grab().toImage().convertToFormat(QImage::Format_ARGB32);
        shot.save(file);
        const double ratio = window.devicePixelRatioF();
        const auto part = [&](QWidget *widget) {
            const QRect where(widget->mapTo(&window, QPoint()), widget->size());
            return shot.copy(QRect(where.topLeft() * ratio, where.size() * ratio));
        };
        const QColor behind = QApplication::palette().color(QPalette::Window);
        const auto bar = [&](const QString &name, QWidget *widget) {
            if (!widget || !widget->isVisible() || widget->size().isEmpty())
                return;
            const QColor colour = mainColour(part(widget));
            judgeLook(faults, name, QStringLiteral("%1 in a window of %2").arg(colour.name(QColor::HexArgb), behind.name()),
                  colour.alpha() == 255 && qAbs(colour.lightness() - behind.lightness()) < 70);
        };
        for (auto *toolBar : window.findChildren<QToolBar *>())
            bar(QStringLiteral("toolbar"), toolBar);
        for (auto *tabs : window.findChildren<QTabWidget *>())
            bar(QStringLiteral("tab bar"), tabs->tabBar());
        bar(QStringLiteral("status bar"), window.findChild<QStatusBar *>());
        for (auto *scroll : display->findChildren<QScrollBar *>())
            // Drawn over the text where the style hides it (macOS).
            if (!scroll->style()->styleHint(QStyle::SH_ScrollBar_Transient, nullptr, scroll))
                bar(QStringLiteral("scroll bar"), scroll);
        // What stands on the bars: the style draws it, light or dark by itself.
        const QImage plain = shot.convertToFormat(QImage::Format_RGB32);
        const auto text = [&](const QString &name, QWidget *widget, QRect where, double atLeast) {
            where = QRect(widget->mapTo(&window, where.topLeft()), where.size());
            const QImage words = plain.copy(QRect(where.topLeft() * ratio, where.size() * ratio));
            const QColor under = mainColour(words), clearest = clearestColour(words, under);
            const double contrast = contrastOf(clearest, under);
            judgeLook(faults, name, QStringLiteral("%1 on %2, contrast %3").arg(clearest.name(), under.name()).arg(contrast, 0, 'f', 1),
                      contrast >= atLeast);
        };
        // The middle of a place, as large as its text: without its frame.
        const auto middle = [](const QWidget *widget, const QRect &where, const QString &words) {
            QRect inner(QPoint(), widget->fontMetrics().size(Qt::TextShowMnemonic, words));
            inner.moveCenter(where.center());
            return inner & where;
        };
        if (auto *menus = window.menuBar(); menus->isVisible() && !menus->isNativeMenuBar())
            for (auto *action : menus->actions())
                if (action->isVisible() && !action->text().isEmpty())
                    text(QStringLiteral("menu %1").arg(action->text().remove(QLatin1Char('&'))), menus,
                         middle(menus, menus->actionGeometry(action), action->text()), 3);
        for (auto *tabs : window.findChildren<QTabBar *>())
            for (int index = 0; index < tabs->count(); ++index)
                if (tabs->isVisible() && tabs->isTabVisible(index) && tabs->isTabEnabled(index) && tabs->tabIcon(index).isNull()
                    && !tabs->tabButton(index, QTabBar::RightSide) && !tabs->tabButton(index, QTabBar::LeftSide)
                    && !tabs->tabText(index).isEmpty())
                    text(QStringLiteral("tab %1").arg(tabs->tabText(index).remove(QLatin1Char('&'))), tabs,
                         middle(tabs, tabs->tabRect(index), tabs->tabText(index)), 3);
        if (auto *box = window.findChild<QComboBox *>(QStringLiteral("quickConnect")); box && box->isVisible()) {
            QStyleOptionComboBox option;
            option.initFrom(box);
            option.editable = true;
            option.subControls = QStyle::SC_All;
            QRect arrow = box->style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxArrow, box);
            text(QStringLiteral("arrow of Quick connect"), box, arrow.adjusted(3, 5, -3, -5), 2);
        }
        std::printf("look check: %d faults\n", *faults);
        std::fflush(stdout);
        delete faults;
        QTimer::singleShot(500, &window, &QWidget::close);
    });
}

// OPSREMOTE_TEST_LOOK_CHECK, below.
void checkLook(MainWindow &window, const QString &file)
{
    auto *page = window.findChild<TerminalPage *>();
    auto *terminal = page ? page->findChild<QTermWidget *>() : nullptr;
    QWidget *display = nullptr;
    for (auto *widget : terminal ? terminal->findChildren<QWidget *>() : QList<QWidget *>())
        if (widget->inherits("Konsole::TerminalDisplay"))
            display = widget;
    if (!display) {
        std::printf("look check: no terminal\n");
        std::fflush(stdout);
        return;
    }
    // Each sample fills the terminal: colours, then what is written. In this
    // order the picture of one is never good for the next: an old one still on
    // the screen does not count.
    struct Sample { const char *name; QColor text; QColor behind; const char *written; bool terminalsOwn = false; };
    static const QList<Sample> samples{
        {"yellow on white", QColor(255, 255, 84), Qt::white, "M"},
        {"blue on black", QColor(0, 0, 139), Qt::black, "M"},
        {"blocks", QColor(255, 255, 84), Qt::white, "\xe2\x96\x88"},
        {"red on white", QColor(178, 24, 24), Qt::white, "M"},
        {"hidden", Qt::white, Qt::white, "M"},
        // Only the text's colour chosen, and it is the (white) terminal's own.
        {"white on the terminal's white", Qt::white, Qt::white, "M", true},
    };
    auto *faults = new int(0);
    const bool readable = loadTerminalBehaviour().readableText;
    // What the terminal shows now of a sample: as text, and whether it is right.
    const auto measure = [display](const Sample &sample, bool on) {
        const QImage all = display->grab().toImage().convertToFormat(QImage::Format_RGB32);
        const QImage part = all.copy(all.width() / 4, all.height() / 4, all.width() / 4, all.height() / 4);
        const QColor furthest = clearestColour(part, sample.behind);
        const double seen = contrastOf(furthest, sample.behind), sent = contrastOf(sample.text, sample.behind);
        const bool changes = on && sample.written[0] == 'M' && sent < 3 && (sample.text != sample.behind || sample.terminalsOwn);
        // Letters are smoothed: their clearest pixel may be a little weaker.
        return std::pair(QStringLiteral("%1, contrast %2 of %3").arg(furthest.name()).arg(seen, 0, 'f', 1).arg(sent, 0, 'f', 1),
                         changes ? seen > 2.5 && seen < 4 : seen < sent + 0.1 && seen > qMin(sent, 1 + (sent - 1) * 0.6) - 0.01);
    };
    const auto write = [terminal](const Sample &sample) {
        const auto colour = [](const QColor &c) { return QByteArray::number(c.red()) + ';' + QByteArray::number(c.green()) + ';' + QByteArray::number(c.blue()); };
        QByteArray data = "\x1b[?25l\x1b[H\x1b[0;38;2;" + colour(sample.text) + (sample.terminalsOwn ? QByteArray(";49") : ";48;2;" + colour(sample.behind)) + "m\x1b[2J";
        for (int cell = 0; cell < terminal->screenColumnsCount() * (terminal->screenLinesCount() - 1); ++cell)
            data += sample.written;
        terminal->receiveData(data.constData(), int(data.size()));
    };
    // Large letters: small ones are all smoothed edges, paler than their colour.
    TerminalAppearance large;
    large.fontSize = 36;
    page->setAppearance(large);
    // Written again and looked at until it is right, at most Tries times: a
    // shell may draw its own screen over it (Windows, after a new font size),
    // and a busy machine draws late. The number of tries is printed.
    constexpr int Tries = 10;
    const auto finish = [=, &window] { showAndMeasureWindow(window, page, terminal, display, file, faults); };
    static std::function<void(int, int)> steps; // it calls itself: kept, never freed by itself
    auto *step = &steps;
    *step = [=, &window](int index, int tried) {
        if (index > samples.size()) {
            finish();
            return;
        }
        // After the samples, the session's own choice: the other one than in
        // Preferences.
        const bool own = index == samples.size();
        const Sample &sample = own ? samples.first() : samples.at(index);
        if (own && tried == 0) {
            TerminalAppearance other = large;
            other.readableText = readable ? 0 : 1;
            page->setAppearance(other);
        }
        write(sample);
        QTimer::singleShot(300, &window, [=] {
            const auto [seen, good] = measure(sample, own ? !readable : readable);
            if (!good && tried + 1 < Tries) {
                (*step)(index, tried + 1);
                return;
            }
            judgeLook(faults, QStringLiteral("%1%2").arg(QLatin1String(sample.name), own ? QStringLiteral(" (session's own)") : QString()),
                      QStringLiteral("%1, try %2").arg(seen).arg(tried + 1), good);
            (*step)(index + 1, 0);
        });
    };
    QTimer::singleShot(300, &window, [step] { (*step)(0, 0); });
}

// How far a drawn icon stands out from what is behind it: the contrast its
// clearest tenth reaches (1: not at all).
double iconContrast(const QPixmap &pixmap, const QColor &behind)
{
    QImage image(pixmap.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(behind);
    QPixmap plain = pixmap;
    plain.setDevicePixelRatio(1);
    QPainter(&image).drawPixmap(0, 0, plain);
    const QImage shape = plain.toImage();
    const double under = lightOf(behind);
    QList<double> found;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (shape.pixelColor(x, y).alpha() > 40) {
                const double here = lightOf(image.pixelColor(x, y));
                found << (qMax(here, under) + 0.05) / (qMin(here, under) + 0.05);
            }
    std::sort(found.begin(), found.end());
    return found.isEmpty() ? 1 : found.at(found.size() * 9 / 10);
}

void pictureIconStates(MainWindow &window, const QString &file)
{
    for (auto *tabs : window.findChildren<QTabWidget *>())
        for (int index = 0; index < tabs->count(); ++index)
            if (tabs->tabText(index).remove(QLatin1Char('&')) == QStringLiteral("Files"))
                tabs->setCurrentIndex(index);
    QMenu *menu = nullptr;
    for (auto *action : window.menuBar()->actions())
        if (action->text().remove(QLatin1Char('&')) == QStringLiteral("Sessions"))
            menu = action->menu();
    if (!menu)
        return;
    menu->popup(window.mapToGlobal(QPoint(420, 120)));
    QTimer::singleShot(600, &window, [&window, menu, file] {
        int icons = 0, greyed = 0, faults = 0;
        QAction *highlighted = nullptr;
        const qreal ratio = window.devicePixelRatioF();
        for (auto *action : menu->actions()) {
            if (action->icon().isNull())
                continue;
            ++icons;
            if (!highlighted && action->isEnabled())
                highlighted = action;
            if (iconContrast(action->icon().pixmap(QSize(16, 16), ratio), menu->palette().color(QPalette::Base)) < 2) {
                ++faults;
                std::printf("icon FAINT %s\n", qPrintable(action->text().remove(QLatin1Char('&'))));
            }
        }
        const QColor behind = window.palette().color(QPalette::Window);
        for (auto *button : window.findChildren<QAbstractButton *>()) {
            if (!button->isVisible() || button->isEnabled() || button->icon().isNull())
                continue;
            ++greyed;
            const auto strength = [&](QIcon::Mode mode) {
                return iconContrast(button->icon().pixmap(button->iconSize(), ratio, mode), behind);
            };
            if (strength(QIcon::Disabled) >= strength(QIcon::Normal)) {
                ++faults;
                std::printf("icon NOT GREYED %s\n", qPrintable(button->toolTip()));
            }
        }
        menu->setActiveAction(highlighted);
        QTimer::singleShot(300, &window, [&window, menu, file, icons, greyed, faults] {
            const QPixmap main = window.grab(QRect(0, 0, 420, 420));
            const QPixmap open = menu->grab();
            QImage both(main.width() + open.width(), qMax(main.height(), open.height()), QImage::Format_ARGB32);
            both.fill(Qt::gray);
            QPainter painter(&both);
            for (const auto &[picture, left] : {std::pair(main, 0), std::pair(open, main.width())}) {
                QPixmap plain = picture;
                plain.setDevicePixelRatio(1);
                painter.drawPixmap(left, 0, plain);
            }
            painter.end();
            both.save(file);
            menu->close();
            std::printf("icon states: %d menu icons, %d greyed-out buttons, %d faults\n", icons, greyed, faults);
            std::fflush(stdout);
        });
    });
}

// A server of the test's own that accepts connections and says nothing. Not an
// address nobody has: without a route to it (2026-12-24) the connection fails
// at once, and an ended session handles keys differently.
RdpConnectionSettings silentServer(QObject *parent)
{
    auto *server = new QTcpServer(parent);
    RdpConnectionSettings settings;
    if (server->listen(QHostAddress::LocalHost)) {
        settings.host = QStringLiteral("127.0.0.1");
        settings.port = server->serverPort();
    }
    return settings;
}

// The last two lines of every terminal shown.
static void printTerminals(MainWindow &window, const QString &label)
{
    for (auto *page : window.findChildren<TerminalPage *>()) {
        auto *terminal = page->findChild<QTermWidget *>();
        if (!terminal || !page->isVisible())
            continue;
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        terminal->saveHistory(&buffer);
        QStringList lines;
        for (const auto &line : QString::fromUtf8(buffer.data()).split(QLatin1Char('\n')))
            if (const auto text = line.trimmed(); !text.isEmpty())
                lines << text;
        std::printf("%s: %s\n", qPrintable(label),
                    lines.isEmpty() ? "EMPTY"
                                    : qPrintable(lines.mid(qMax(0, int(lines.size()) - 2)).join(QStringLiteral(" | "))));
    }
}

// Whether a button's text is drawn in its whole height: the rows of its
// picture that hold more than the button's own surface, against the text's.
bool textDrawnWhole(QAbstractButton *button)
{
    const QImage image = button->grab().toImage().convertToFormat(QImage::Format_RGB32);
    const int margin = qRound(6 * image.devicePixelRatio());
    int rows = 0;
    for (int y = 0; y < image.height(); ++y) {
        const QColor surface = image.pixelColor(margin, y);
        for (int x = margin; x < image.width() - margin; ++x) {
            if (qAbs(image.pixelColor(x, y).lightness() - surface.lightness()) > 60) {
                ++rows;
                break;
            }
        }
    }
    const int needed = QFontMetrics(button->font()).tightBoundingRect(button->text()).height();
    return rows >= 0.85 * needed * image.devicePixelRatio();
}

// What the select checks below saw, for one line at the end.
QString selectionReport;

// OPSREMOTE_TEST_PATH_PASTE_SELECT: a double-click on the word at the top left
// of the first terminal, then the whole path selected by dragging over it.
void selectWordAndPath(QWidget &window, QLineEdit *path)
{
    const auto clipboard = [] { return QApplication::clipboard()->text(); };
    QWidget *display = nullptr;
    for (auto *child : window.findChildren<QWidget *>())
        if (!display && child->isVisible()
            && QString::fromLatin1(child->metaObject()->className()).endsWith(QStringLiteral("TerminalDisplay")))
            display = child;
    if (!display) {
        std::printf("select: no terminal\n");
        return;
    }
    QApplication::clipboard()->setText(QStringLiteral("clipboard-before"));
    const QPointF word(30, 10);
    dragMouse(display, word, word); // the first click
    QMouseEvent second(QEvent::MouseButtonDblClick, word, display->mapToGlobal(word), Qt::LeftButton, Qt::LeftButton,
                       Qt::NoModifier);
    QApplication::sendEvent(display, &second);
    QMouseEvent up(QEvent::MouseButtonRelease, word, display->mapToGlobal(word), Qt::LeftButton, Qt::NoButton,
                   Qt::NoModifier);
    QApplication::sendEvent(display, &up);
    selectionReport = QStringLiteral("terminal %1").arg(clipboard());
    const qreal middle = path->height() / 2.0;
    dragMouse(path, QPointF(path->width() - 2, middle), QPointF(1, middle));
    selectionReport += QStringLiteral(", path %1 selected, clipboard %2").arg(path->selectedText(), clipboard());
}

// Selects the text of every field in the open windows by dragging over it and
// reports the fields that changed the clipboard: only terminals may.
void selectInEveryField()
{
    QApplication::clipboard()->setText(QStringLiteral("clipboard-before"));
    int fields = 0, selected = 0, copied = 0;
    const auto judge = [&](QWidget *field, const QString &selection) {
        ++fields;
        selected += selection.isEmpty() ? 0 : 1;
        if (QApplication::clipboard()->text() == QStringLiteral("clipboard-before"))
            return;
        ++copied;
        std::printf("select FIELD COPIED: %s in '%s'\n", field->metaObject()->className(),
                    qPrintable(field->window()->windowTitle()));
        QApplication::clipboard()->setText(QStringLiteral("clipboard-before"));
    };
    for (auto *widget : QApplication::allWidgets()) {
        if (!widget->isVisible() || !widget->isEnabled())
            continue;
        if (auto *line = qobject_cast<QLineEdit *>(widget); line && line->echoMode() == QLineEdit::Normal) {
            const QSignalBlocker quiet(line); // a filter keeps its list
            const QString text = line->text();
            if (text.isEmpty())
                line->setText(QStringLiteral("some text"));
            dragMouse(line, QPointF(line->width() - 2, line->height() / 2.0), QPointF(1, line->height() / 2.0));
            judge(line, line->selectedText());
            if (text.isEmpty())
                line->clear();
        } else if (auto *area = qobject_cast<QPlainTextEdit *>(widget)) {
            const QSignalBlocker quiet(area);
            const QString text = area->toPlainText();
            if (text.isEmpty())
                area->setPlainText(QStringLiteral("some text"));
            const auto *view = area->viewport();
            dragMouse(area->viewport(), QPointF(view->width() - 2, view->height() - 2), QPointF(1, 1));
            judge(area, area->textCursor().selectedText());
            if (text.isEmpty())
                area->clear();
        }
    }
    selectionReport += QStringLiteral(", %1, %2 copied").arg(fields >= 10 && fields == selected
                                                                    ? QStringLiteral("every field selected")
                                                                    : QStringLiteral("only %1 of %2 fields selected")
                                                                          .arg(selected).arg(fields))
                           .arg(copied);
}

// Where a window opened, for OPSREMOTE_TEST_WINDOW_FIT_SWEEP.
void printPlace(const QWidget *top)
{
    const QWidget *parent = top->parentWidget() ? top->parentWidget()->window() : nullptr;
    if (!parent)
        return;
    const QRect frame = top->frameGeometry();
    const QRect area = WindowFit::freeArea(parent->screen()); // on the same screen as its parent
    const QPoint off = frame.center() - parent->frameGeometry().center();
    const auto good = [](int distance, bool heldAtStart, bool heldAtEnd) {
        return qAbs(distance) <= 12 || (distance > 0 && heldAtStart) || (distance < 0 && heldAtEnd);
    };
    const bool right = good(off.x(), frame.left() - area.left() <= 12, area.right() - frame.right() <= 12)
        && area.contains(frame.center()) && good(off.y(), frame.top() - area.top() <= 12, area.bottom() - frame.bottom() <= 12);
    std::printf("window place: \"%s\" off %d,%d, at %d,%d %dx%d, %s\n", qPrintable(top->windowTitle()), off.x(), off.y(),
                frame.x(), frame.y(), frame.width(), frame.height(), right ? "good" : "FAULT");
    std::fflush(stdout);
}

} // namespace

void installWindowTestHooks(MainWindow &window)
{
    startLayoutCheck(window);
    // OPSREMOTE_TEST_LOOK=id: a built-in look (e.g. nord, kvantum-whitesur-dark)
    // applied at start, for pictures (it is saved like a choice of the user's,
    // so use a scratch settings folder).
    if (const auto id = qEnvironmentVariable("OPSREMOTE_TEST_LOOK"); !id.isEmpty()) {
        for (const auto &look : builtInLooks())
            if (look.id == QStringLiteral("builtin:") + id)
                window.applyLook(look);
    }
    // For automated tests: open Preferences on a page and save a picture
    // of it (OPSREMOTE_TEST_PREFERENCES=page, OPSREMOTE_TEST_SCREENSHOT=file,
    // OPSREMOTE_TEST_DELAY_MS=wait before the picture, 700 by default,
    // OPSREMOTE_TEST_SEARCH=text typed into the session search first,
    // OPSREMOTE_TEST_SPLIT=1 a local terminal split right, then down,
    // OPSREMOTE_TEST_ADMIN=1 an administrator terminal, on Windows,
    // OPSREMOTE_TEST_TYPE=command typed into the first terminal after 3 s,
    // OPSREMOTE_TEST_MULTIEXEC=1 with SPLIT: all of them chosen for multi-exec).
    // OPSREMOTE_TEST_DROP=path[;path]: opens a local terminal, cds it to
    // OPSREMOTE_TEST_DROP_FOLDER (if set) and drops these files on it after 2 s.
    // OPSREMOTE_TEST_MESSAGES=new|open: sample messages (one already read,
    // one warning); "open" also opens their list.
    if (const auto messages = qEnvironmentVariable("OPSREMOTE_TEST_MESSAGES"); !messages.isEmpty()) {
        QTimer::singleShot(200, &window, [&window, messages] {
            auto *log = window.findChild<MessageLog *>();
            if (!log)
                return;
            log->add(QStringLiteral("Theme \"OpsRemote Orange\" could not load its icons; the built-in ones are used."));
            log->markAllRead();
            log->add(QStringLiteral("Could not reach the update server; OpsRemote checks again tomorrow."),
                     MessageLog::Level::Warning);
            log->add(QStringLiteral("Credential vault locked after 15 minutes without use"));
            log->add(QStringLiteral("3 sessions were imported from PuTTY; 1 was skipped because its host name is "
                                    "empty (\"Old web server\")."));
            if (messages == QStringLiteral("open")) {
                for (auto *button : window.findChildren<StatusIndicator *>())
                    if (button->stateText().startsWith(QStringLiteral("Messages"))) {
                        QTimer::singleShot(300, button, &QAbstractButton::click);
                        break;
                    }
            }
        });
    }
    // OPSREMOTE_TEST_TAB_MESSAGES=new|open|ended: a local terminal with sample tab
    // messages; "open" also opens the tab's list, "ended" adds the session-ended prompt. "split" splits it first.
    if (const auto tab = qEnvironmentVariable("OPSREMOTE_TEST_TAB_MESSAGES"); !tab.isEmpty()) {
        QTimer::singleShot(300, &window, [&window, tab] {
            window.openLocalTerminal();
            QTimer::singleShot(900, &window, [&window, tab] {
                auto *page = window.findChild<TerminalPage *>();
                if (!page)
                    return;
                window.tabMessage(page, QStringLiteral("Recording to ~/opsremote-logs/2026-11-17 web01.cast"));
                window.tabMessage(page, QStringLiteral("Could not send the script deploy-web to the server: "
                                                       "permission denied for /var/tmp/opsremote-scripts"),
                                  true);
                window.tabMessage(page, QStringLiteral("Scripts run in connected SSH tabs (and local terminals). "
                                                       "Connect this tab first, then run the script again."));
                if (tab == QStringLiteral("ended")) {
                    // The session-ended prompt, as after a logout.
                    if (auto *ended = page->findChild<SessionEndedPanel *>()) {
                        ended->setMessage(QStringLiteral("Disconnected from 192.0.2.10"),
                                          QStringLiteral("Session closed (exit status 0)."), false);
                        ended->show();
                    }
                }
                if (tab == QStringLiteral("open"))
                    for (auto *strip : window.findChildren<TabMessageStrip *>())
                        QTimer::singleShot(300, strip, [strip] { emit strip->historyRequested(); });
            });
        });
    }
    // OPSREMOTE_TEST_TRANSFERS=strip|tab|all|none: a local terminal with sample
    // transfers (two running, one done); "tab" opens the tab's transfer
    // list, "all" the Transfers list.
    if (const auto mode = qEnvironmentVariable("OPSREMOTE_TEST_TRANSFERS"); !mode.isEmpty()) {
        QTimer::singleShot(300, &window, [&window, mode] {
            window.openLocalTerminal();
            QTimer::singleShot(900, &window, [&window, mode] {
                auto *page = window.findChild<TerminalPage *>();
                auto *list = TransferList::instance();
                if (mode == QStringLiteral("none")) { // the list with no transfers at all
                    for (auto *button : window.findChildren<StatusIndicator *>())
                        if (button->stateText().startsWith(QStringLiteral("Transfers")))
                            QTimer::singleShot(300, button, &QAbstractButton::click);
                    return;
                }
                const int done = list->start(page, QStringLiteral("notes.txt"), false);
                list->update(done, {}, 4096, 4096);
                list->finish(done, TransferList::State::Done);
                const auto cancelled = [] {};
                const int down = list->start(page, QStringLiteral("report-2026-q3.pdf"), false, cancelled,
                                             QStringLiteral("Cancel this transfer and any queued after it"));
                list->update(down, {}, 2900000, 10400000, QStringLiteral("2.8 MB of 9.9 MB · 0.9 MB/s"));
                const int up = list->start(page, QStringLiteral("backup-2026-11-17.tar.gz"), true, cancelled,
                                           QStringLiteral("Cancel this transfer and any queued after it"));
                list->update(up, {}, 62000000, 100000000, QStringLiteral("59.1 MB of 95.4 MB · 1.4 MB/s"));
                // The file transfers' buttons: pause / continue, and retry once cancelled.
                list->setPause(up, [](bool) {});
                list->setPause(down, [](bool) {});
                list->pause(down, true);
                const int stopped = list->start(page, QStringLiteral("archlinux-2026.10.01-x86_64.iso"), false, cancelled,
                                                QStringLiteral("Cancel this transfer and any queued after it"));
                list->setRetry(stopped, [] {});
                list->update(stopped, {}, 247000000, 1640000000);
                list->finish(stopped, TransferList::State::Cancelled);
                window.tabMessage(page, QStringLiteral("Recording to ~/opsremote-logs/2026-11-17 web01.cast"));
                // OPSREMOTE_TEST_TRANSFER_END=1: both running ones are cancelled once the list is open.
                if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_TRANSFER_END") > 0) {
                    QTimer::singleShot(1000, &window, [list, up, down] {
                        list->finish(up, TransferList::State::Cancelled);
                        list->finish(down, TransferList::State::Cancelled);
                    });
                }
                if (mode == QStringLiteral("tab")) {
                    for (auto *strip : window.findChildren<TabMessageStrip *>())
                        QTimer::singleShot(300, strip, [strip] { emit strip->transfersRequested(); });
                } else if (mode == QStringLiteral("all")) {
                    for (auto *button : window.findChildren<StatusIndicator *>())
                        if (button->stateText().startsWith(QStringLiteral("Transfers")))
                            QTimer::singleShot(300, button, &QAbstractButton::click);
                }
                // OPSREMOTE_TEST_OVERLAY_BLOCK=1 (with "all"): while the list is
                // open, pointer moves and keys sent to the terminal must not
                // reach it; a click on it closes the list, then they do again.
                if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_OVERLAY_BLOCK") > 0) {
                    QTimer::singleShot(1000, &window, [&window] {
                        auto *terminal = window.findChild<TerminalPage *>()->findChild<QTermWidget *>();
                        auto *target = terminal ? terminal->findChild<QWidget *>() : nullptr;
                        if (!target) {
                            std::fprintf(stderr, "test overlay: no terminal\n");
                            return;
                        }
                        struct Counter : QObject
                        {
                            int moves = 0, keys = 0;
                            bool eventFilter(QObject *, QEvent *event) override
                            {
                                moves += event->type() == QEvent::MouseMove;
                                keys += event->type() == QEvent::KeyPress;
                                return false;
                            }
                        };
                        auto *counter = new Counter;
                        target->installEventFilter(counter);
                        const auto send = [target](QEvent::Type type) {
                            const QPointF at(20, 20);
                            QMouseEvent event(type, at, target->mapToGlobal(at), Qt::LeftButton,
                                              type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
                            QApplication::sendEvent(target, &event);
                        };
                        const auto lists = [&window] {
                            int open = 0;
                            for (auto *child : window.findChildren<QFrame *>(QStringLiteral("messageList")))
                                open += child->isVisible();
                            return open;
                        };
                        send(QEvent::MouseMove);
                        QKeyEvent key(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
                        QApplication::sendEvent(target, &key);
                        std::fprintf(stderr, "test overlay: list open %d, moves reached %d, keys reached %d\n",
                                     lists(), counter->moves, counter->keys);
                        send(QEvent::MouseButtonPress);
                        send(QEvent::MouseButtonRelease);
                        QTimer::singleShot(200, &window, [&window, send, counter, lists] {
                            send(QEvent::MouseMove);
                            std::fprintf(stderr, "test overlay: after a click: list open %d, moves reached %d\n",
                                         lists(), counter->moves);
                        });
                    });
                }
            });
        });
    }
    // OPSREMOTE_TEST_FILES_HOVER=text: hovers over the first file whose name
    // contains text once the file browser of the first tab shows it, and
    // prints how its tooltip is shown: "file hover: plain, 40 px: …".
    if (const auto part = qEnvironmentVariable("OPSREMOTE_TEST_FILES_HOVER"); !part.isEmpty()) {
        auto *poll = new QTimer(&window);
        poll->start(200);
        QObject::connect(poll, &QTimer::timeout, &window, [&window, poll, part] {
            for (auto *panel : window.findChildren<SftpPanel *>()) {
                auto *view = panel->findChild<QTreeWidget *>();
                for (int row = 0; view && row < view->topLevelItemCount(); ++row) {
                    auto *item = view->topLevelItem(row);
                    if (!item->text(0).contains(part))
                        continue;
                    poll->stop();
                    view->scrollToItem(item);
                    const QPoint at = view->visualItemRect(item).center();
                    QHelpEvent help(QEvent::ToolTip, at, view->viewport()->mapToGlobal(at));
                    QApplication::sendEvent(view->viewport(), &help);
                    for (auto *top : QApplication::topLevelWidgets())
                        if (auto *tip = qobject_cast<QLabel *>(top); tip && tip->inherits("QTipLabel") && tip->isVisible())
                            std::printf("file hover: %s, %d px: %s\n",
                                        tip->textFormat() == Qt::PlainText ? "plain" : "formatted", tip->height(),
                                        qPrintable(tip->text().simplified()));
                    std::fflush(stdout);
                    return;
                }
            }
        });
    }
    // OPSREMOTE_TEST_FILES_TAB=ftp://user:password@host:port?upload=file&download=path[&cancel=ms][&same=…]
    // opens an FTP file tab, uploads the file to the home folder and
    // downloads path to a temporary folder at the same time (cancelling
    // the download through the transfer list after ms), then prints the
    // transfers' states after OPSREMOTE_TEST_SECONDS (20).
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_FILES_TAB"); !spec.isEmpty()) {
        QTimer::singleShot(300, &window, [&window, spec] {
            const QUrl url(spec);
            const QUrlQuery query(url);
            FtpConnectionSettings settings;
            settings.host = url.host();
            settings.port = quint16(url.port(21));
            settings.username = url.userName();
            settings.password = url.password();
            settings.security = QStringLiteral("none");
            auto *page = new FilesPage(settings, false);
            window.openTestTab(page, QStringLiteral("FTP test"));
            const auto upload = query.queryItemValue(QStringLiteral("upload"));
            const auto download = query.queryItemValue(QStringLiteral("download"));
            const int cancelAfter = query.queryItemValue(QStringLiteral("cancel")).toInt();
            const int pauseAfter = query.queryItemValue(QStringLiteral("pause")).toInt();
            const bool retry = query.queryItemValue(QStringLiteral("retry")) == QStringLiteral("1");
            // The page makes its session when it starts connecting.
            auto *wait = new QTimer(page);
            wait->start(50);
            QObject::connect(wait, &QTimer::timeout, page, [=] {
            auto *session = page->findChild<RemoteFileSession *>();
            if (!session)
                return;
            wait->stop();
            // same=wait|newname|stop|dont: the upload goes through the panel, and
            // a second FTP tab uploads the same file 1 s later through its panel,
            // answering "Same File in Transfer" so (its picture: OPSREMOTE_TEST_SAME_PICTURE).
            const auto same = query.queryItemValue(QStringLiteral("same"));
            if (!same.isEmpty()) {
                QObject::connect(session, &RemoteFileSession::sftpReady, page, [=](const QString &home) {
                    page->findChild<SftpPanel *>()->uploadInto({upload}, home);
                    auto *mainWindow = qobject_cast<MainWindow *>(page->window());
                    QTimer::singleShot(1000, mainWindow, [=] {
                        auto *second = new FilesPage(settings, false);
                        mainWindow->openTestTab(second, QStringLiteral("FTP test 2"));
                        auto *poll = new QTimer(second);
                        poll->start(50);
                        QObject::connect(poll, &QTimer::timeout, second, [=] {
                            auto *other = second->findChild<RemoteFileSession *>();
                            if (!other)
                                return;
                            poll->stop();
                            QObject::connect(other, &RemoteFileSession::sftpReady, second, [=](const QString &home) {
                                // Answers each question as it comes (then "Overwrite" when
                                // the file the other wrote is there).
                                auto *answer = new QTimer(second);
                                answer->start(200);
                                QObject::connect(answer, &QTimer::timeout, second, [same] {
                                    for (auto *widget : QApplication::topLevelWidgets()) {
                                        auto *box = qobject_cast<QMessageBox *>(widget);
                                        if (!box || !box->isVisible())
                                            continue;
                                        const bool sameFile = box->windowTitle() == QStringLiteral("Same File in Transfer");
                                        if (const auto picture = qEnvironmentVariable("OPSREMOTE_TEST_SAME_PICTURE"); sameFile && !picture.isEmpty())
                                            box->grab().save(picture);
                                        const QString text = !sameFile ? QStringLiteral("Overwrite")
                                            : same == QStringLiteral("wait") ? QStringLiteral("Wait for It")
                                            : same == QStringLiteral("newname") ? QStringLiteral("Save Under a New Name")
                                            : same == QStringLiteral("stop") ? QStringLiteral("Stop It, Start This")
                                                                             : QStringLiteral("Don't Start");
                                        for (auto *button : box->buttons()) {
                                            if (button->text() == text) {
                                                std::fprintf(stderr, "test same: %s: %s (enabled %d)\n", qPrintable(box->windowTitle()),
                                                             qPrintable(text), button->isEnabled());
                                                button->click();
                                            }
                                        }
                                    }
                                });
                                second->findChild<SftpPanel *>()->uploadInto({upload}, home);
                            });
                        });
                    });
                });
                return;
            }
            QObject::connect(session, &RemoteFileSession::sftpReady, page, [=](const QString &home) {
                if (!upload.isEmpty())
                    session->upload({upload}, home, SftpConflictResolution::Overwrite);
                if (!download.isEmpty())
                    session->download({download}, QDir::tempPath(), SftpConflictResolution::Overwrite);
                if (cancelAfter > 0) {
                    QTimer::singleShot(cancelAfter, page, [retry] {
                        const auto running = TransferList::instance()->running();
                        if (!running.isEmpty())
                            TransferList::instance()->cancel(running.first().id);
                        // retry=1: that cancelled transfer again, from the beginning.
                        if (retry && !running.isEmpty())
                            QTimer::singleShot(500, [id = running.first().id] { TransferList::instance()->retry(id); });
                    });
                }
                // pause=ms: paused for 2 s after ms; the % before and after must match.
                if (pauseAfter > 0) {
                    QTimer::singleShot(pauseAfter, page, [page] {
                        const auto running = TransferList::instance()->running();
                        if (running.isEmpty())
                            return;
                        const int id = running.first().id;
                        TransferList::instance()->pause(id, true);
                        QTimer::singleShot(300, page, [id] { // what was already on its way
                            for (const auto &transfer : TransferList::instance()->transfers())
                                if (transfer.id == id)
                                    std::fprintf(stderr, "test pause: paused at %llu\n", transfer.done);
                        });
                        QTimer::singleShot(2300, page, [id] {
                            for (const auto &transfer : TransferList::instance()->transfers())
                                if (transfer.id == id)
                                    std::fprintf(stderr, "test pause: still at %llu, continuing\n", transfer.done);
                            TransferList::instance()->pause(id, false);
                        });
                    });
                }
            });
            });
            const int seconds = qEnvironmentVariableIntValue("OPSREMOTE_TEST_SECONDS") > 0
                                    ? qEnvironmentVariableIntValue("OPSREMOTE_TEST_SECONDS")
                                    : 20;
            QTimer::singleShot(seconds * 1000, &window, [] {
                static const char *names[] = {"running", "done", "failed", "cancelled"};
                for (const auto &transfer : TransferList::instance()->transfers())
                    std::printf("transfer %s %s %d%% %s\n", transfer.upload ? "up" : "down",
                                qUtf8Printable(transfer.name), transfer.percent(), names[int(transfer.state)]);
                std::fflush(stdout);
                QCoreApplication::exit(0);
            });
        });
    }
    // OPSREMOTE_TEST_LEFT_TAB=name: shows that side panel tab (Files, Commands…).
    if (const auto left = qEnvironmentVariable("OPSREMOTE_TEST_LEFT_TAB"); !left.isEmpty()) {
        QTimer::singleShot(1500, &window, [&window, left] {
            for (auto *tabs : window.findChildren<QTabWidget *>())
                for (int index = 0; index < tabs->count(); ++index)
                    if (tabs->tabText(index).remove(QLatin1Char('&')) == left)
                        tabs->setCurrentIndex(index);
        });
    }
    // OPSREMOTE_TEST_ICON_STATES=file: pictures the icons where they are hardest
    // to see: the Files tab without a connection (greyed-out buttons) and the
    // Sessions menu with a row highlighted, side by side. Prints each icon
    // hardly different from the menu behind it ("icon FAINT NAME") and each
    // greyed-out one as strong as an active one ("icon NOT GREYED NAME"), then
    // "icon states: N menu icons, M greyed-out buttons, K faults".
    if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_ICON_STATES"); !file.isEmpty())
        QTimer::singleShot(2500, &window, [&window, file] { pictureIconStates(window, file); });
    // OPSREMOTE_TEST_LOOK_CHECK=file: a local terminal, whose picture is
    // measured: text hard to read is made readable (Preferences → Terminal →
    // Readable text), hidden text and blocks are left alone, a session can
    // choose for itself; then toolbar, tabs, status bar and the terminal's
    // scroll bar fit the window, light or dark, and the text of menu and tabs
    // and the Quick connect arrow stand out from them. Prints "look …: …, good|FAULT"
    // for each and "look check: N faults"; the window's picture goes to file,
    // and the window closes.
    if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_LOOK_CHECK"); !file.isEmpty()) {
        QTimer::singleShot(300, &window, [&window] { window.openLocalTerminal(); });
        QTimer::singleShot(4000, &window, [&window, file] { checkLook(window, file); });
    }
    if (const auto drop = qEnvironmentVariable("OPSREMOTE_TEST_DROP"); !drop.isEmpty()) {
        QTimer::singleShot(300, &window, [&window, drop] {
            window.openLocalTerminal();
            const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_DROP_FOLDER");
            QTimer::singleShot(800, &window, [folder] {
                for (auto *widget : QApplication::allWidgets())
                    if (widget->inherits("Konsole::TerminalDisplay") && widget->isVisible() && !folder.isEmpty()) {
                        QKeyEvent key(QEvent::KeyPress, 0, Qt::NoModifier,
                                      QStringLiteral("cd '%1'\r").arg(folder));
                        QCoreApplication::sendEvent(widget, &key);
                        break;
                    }
            });
            QTimer::singleShot(2000, &window, [&window, drop] {
                // As a drop on the terminal does (real drag events are
                // delivered only during a real drag).
                if (auto *page = window.findChild<TerminalPage *>())
                    page->dropFiles(drop.split(QLatin1Char(';')), false);
                else
                    std::fprintf(stderr, "test drop: no terminal\n");
            });
        });
    }
    // OPSREMOTE_TEST_EDGE_DBLCLICK=ms: narrows the side panel after 1 s, then
    // double-clicks its edge after ms (the panel fits what it shows).
    // OPSREMOTE_TEST_EDGE_NARROW_ONLY=1: no double-click; prints where the
    // panel's rows start instead.
    if (const int at = qEnvironmentVariableIntValue("OPSREMOTE_TEST_EDGE_DBLCLICK"); at > 0) {
        QTimer::singleShot(1000, &window, [&window] {
            if (auto *splitter = qobject_cast<QSplitter *>(window.centralWidget()))
                splitter->setSizes({1, splitter->width()});
            if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_EDGE_NARROW_ONLY") > 0)
                return;
        });
        QTimer::singleShot(at, &window, [&window] {
            if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_EDGE_NARROW_ONLY") > 0) {
                // Where the side panel's rows start, in the window.
                const auto left = [&window](QWidget *widget) { return widget ? widget->mapTo(&window, QPoint()).x() : -1; };
                auto *search = window.findChild<QLineEdit *>(QStringLiteral("sessionSearch"));
                auto *tree = search ? search->parentWidget()->findChild<QTreeView *>() : nullptr;
                auto *tabs = search ? qobject_cast<QTabWidget *>(search->parentWidget()->parentWidget()->parentWidget()) : nullptr;
                std::fprintf(stderr, "test rows: tab bar %d, first tab %d, search %d, list %d, list frame %d, header %d\n",
                             tabs ? left(tabs->tabBar()) : -1,
                             tabs ? left(tabs->tabBar()) + tabs->tabBar()->tabRect(0).x() : -1, left(search),
                             left(tree), tree ? tree->frameWidth() : -1, tree ? left(tree->header()) : -1);
                return; // the panel stays narrow, for a picture
            }
            auto *splitter = qobject_cast<QSplitter *>(window.centralWidget());
            if (!splitter)
                return;
            auto *handle = splitter->handle(1);
            const QPointF at(handle->width() / 2.0, handle->height() / 2.0);
            QMouseEvent click(QEvent::MouseButtonDblClick, at, handle->mapToGlobal(at), Qt::LeftButton,
                              Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(handle, &click);
            std::fprintf(stderr, "test edge: panel %d\n", splitter->sizes().value(0));
            for (auto *files : window.findChildren<SftpPanel *>())
                std::fprintf(stderr, "test edge: files %d wide, fits in %d\n", files->width(), files->contentsWidth());
        });
    }
    // OPSREMOTE_TEST_CLICK=text[;text…]: clicks the shown button whose text
    // starts with each, one after the other (OPSREMOTE_TEST_CLICK_MS
    // apart, 800 by default; the first after that long too).
    if (const auto texts = qEnvironmentVariable("OPSREMOTE_TEST_CLICK"); !texts.isEmpty()) {
        const int gap = qEnvironmentVariableIntValue("OPSREMOTE_TEST_CLICK_MS") > 0
                            ? qEnvironmentVariableIntValue("OPSREMOTE_TEST_CLICK_MS")
                            : 800;
        int at = 0;
        for (const auto &text : texts.split(QLatin1Char(';'))) {
            at += gap;
            QTimer::singleShot(at, &window, [text] {
                for (auto *button : QApplication::allWidgets()) {
                    auto *push = qobject_cast<QAbstractButton *>(button);
                    if (push && push->isVisible() && push->text().remove(QLatin1Char('&')).startsWith(text)) {
                        push->click();
                        return;
                    }
                }
                std::fprintf(stderr, "test click: no button \"%s\"\n", qPrintable(text));
            });
        }
    }
    // OPSREMOTE_TEST_FONT_SIZE=pt: the interface font changes to it after 500 ms
    // (not saved), to picture how open windows follow.
    // OPSREMOTE_TEST_PANE_MOVE=hover|left|top|newtab|ontab|group, with
    // OPSREMOTE_TEST_SPLIT=1 (panes A left, B top right, C bottom right):
    // drags C as by its bar. hover: held over A's left part (for a
    // picture); left/top: let go there; newtab: on the tab strip past the
    // tabs; ontab: on the tab; group: a second split tab (D, E) dragged
    // whole onto A's right half. Prints the tabs after.
    if (const auto move = qEnvironmentVariable("OPSREMOTE_TEST_PANE_MOVE"); !move.isEmpty()) {
        if (move == QStringLiteral("menu-next"))
            QTimer::singleShot(1200, &window, [&window] { window.openLocalTerminal(); });
        if (move == QStringLiteral("group") || move == QStringLiteral("pull"))
            QTimer::singleShot(1200, &window, [&window] {
                window.openLocalTerminal();
                window.openInSplit(Qt::Horizontal, QStringLiteral("local"));
            });
        QTimer::singleShot(2500, &window, [&window, move] {
            auto *drag = window.findChild<PaneDrag *>();
            auto *tabs = drag ? qobject_cast<QTabWidget *>(drag->parent()) : nullptr;
            auto panes = window.findChildren<TerminalPage *>();
            if (!drag || !tabs || panes.size() < 3)
                return;
            const QString names = QStringLiteral("ABCDE");
            for (int index = 0; index < panes.size() && index < names.size(); ++index)
                panes[index]->setObjectName(names.at(index));
            auto *a = window.findChild<TerminalPage *>(QStringLiteral("A"));
            auto *c = window.findChild<TerminalPage *>(QStringLiteral("C"));
            const auto describe = [](QWidget *widget) {
                std::function<QString(QWidget *)> of = [&of](QWidget *at) -> QString {
                    if (auto *terminal = qobject_cast<TerminalPage *>(at))
                        return terminal->objectName();
                    if (auto *splitter = qobject_cast<QSplitter *>(at)) {
                        QStringList parts;
                        for (int index = 0; index < splitter->count(); ++index)
                            parts << of(splitter->widget(index));
                        return QStringLiteral("%1(%2)").arg(splitter->orientation() == Qt::Horizontal ? QStringLiteral("H")
                                                                                                     : QStringLiteral("V"),
                                                             parts.join(QLatin1Char(',')));
                    }
                    for (auto *child : at->findChildren<QWidget *>(Qt::FindDirectChildrenOnly))
                        if (qobject_cast<QSplitter *>(child) || qobject_cast<TerminalPage *>(child))
                            return of(child);
                    return QStringLiteral("?");
                };
                return of(widget);
            };
            const auto print = [tabs, describe] {
                int grips = 0;
                for (auto *widget : tabs->findChildren<QWidget *>())
                    grips += widget->isVisible() && widget->toolTip() == QStringLiteral("Drag to move this pane");
                std::fprintf(stderr, "test move: %d grips shown\n", grips);
                for (int index = 0; index < tabs->count(); ++index)
                    std::fprintf(stderr, "test move: tab %d%s %s\n", index, index == tabs->currentIndex() ? "*" : "",
                                 qPrintable(describe(tabs->widget(index))));
            };
            print();
            const auto inA = [a](double x, double y) {
                return a->mapToGlobal(QPoint(int(a->width() * x), int(a->height() * y)));
            };
            auto *bar = tabs->tabBar();
            if (move == QStringLiteral("group") || move == QStringLiteral("pull")) {
                QWidget *second = tabs->widget(tabs->count() - 1);
                if (move == QStringLiteral("pull")) {
                    // pull: as by the mouse, the second tab pressed and pulled down.
                    const QPoint on = bar->tabRect(tabs->count() - 1).center();
                    QMouseEvent press(QEvent::MouseButtonPress, QPointF(on), bar->mapToGlobal(QPointF(on)), Qt::LeftButton,
                                      Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(bar, &press);
                    const QPoint below = on + QPoint(0, bar->height() + 40);
                    QMouseEvent pull(QEvent::MouseMove, QPointF(below), bar->mapToGlobal(QPointF(below)), Qt::NoButton,
                                     Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(bar, &pull);
                    std::fprintf(stderr, "test move: dragging after the pull: %d\n", drag->dragging());
                } else {
                    drag->start(second);
                }
                drag->hover(bar->mapToGlobal(bar->tabRect(0).center())); // tab 1 opens after a moment
                QTimer::singleShot(800, drag, [drag, inA, print] {
                    drag->finish(inA(0.9, 0.5), true);
                    print();
                });
                return;
            }
            // pickup: C picked up (the Move menu's Pick Up and Move), then a
            // click on A's left part. menu-newtab / menu-next: the entries
            // of C's handle menu (menu-next: next to a second tab).
            if (move == QStringLiteral("pickup")) {
                drag->pickUp(c);
                QTimer::singleShot(300, &window, [&window, a, inA, print] {
                    const QPoint at = inA(0.1, 0.5);
                    QMouseEvent press(QEvent::MouseButtonPress, QPointF(a->mapFromGlobal(at)), QPointF(at),
                                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(a, &press);
                    QTimer::singleShot(300, &window, print);
                });
                return;
            }
            if (move.startsWith(QStringLiteral("menu-"))) {
                auto *bars = window.findChild<PaneBars *>();
                if (!bars)
                    return;
                QTimer::singleShot(400, &window, [move, print] {
                    for (auto *widget : QApplication::topLevelWidgets()) {
                        auto *menu = qobject_cast<QMenu *>(widget);
                        if (!menu || !menu->isVisible())
                            continue;
                        QAction *chosen = menu->actions().value(0);
                        if (move == QStringLiteral("menu-next"))
                            if (auto *next = menu->actions().value(1)->menu())
                                chosen = next->actions().value(0);
                        std::fprintf(stderr, "test move: menu entry \"%s\" enabled %d\n",
                                     qPrintable(chosen ? chosen->text() : QString()), chosen && chosen->isEnabled());
                        menu->close();
                        if (chosen)
                            chosen->trigger();
                        QTimer::singleShot(300, print);
                    }
                });
                emit bars->bar(c)->handleClicked(QCursor::pos());
                return;
            }
            drag->start(c);
            if (move == QStringLiteral("hover")) {
                drag->hover(inA(0.15, 0.5));
                return;
            }
            const QPoint at = move == QStringLiteral("left")     ? inA(0.1, 0.5)
                              : move == QStringLiteral("top")    ? inA(0.5, 0.1)
                              : move == QStringLiteral("ontab")  ? bar->mapToGlobal(bar->tabRect(0).center())
                                                                 : tabs->mapToGlobal(QPoint(tabs->width() - 20, bar->geometry().center().y()));
            drag->finish(at, true);
            QTimer::singleShot(300, &window, print);
        });
    }
    // OPSREMOTE_TEST_PANE_BAR=top|bottom|off[@ms]: the pane bar moves there
    // after ms (2000 by default), as from Preferences (saved), to picture how
    // open panes follow.
    if (const auto bar = qEnvironmentVariable("OPSREMOTE_TEST_PANE_BAR"); !bar.isEmpty()) {
        const auto place = bar.section(QLatin1Char('@'), 0, 0);
        const int delay = bar.contains(QLatin1Char('@')) ? bar.section(QLatin1Char('@'), 1).toInt() : 2000;
        QTimer::singleShot(delay, &window, [&window, place] {
            auto preferences = loadStartupPreferences();
            preferences.messageStrip = place;
            window.setStartupPreferences(preferences);
        });
    }
    // OPSREMOTE_TEST_PANE_PREVIEW=folder (OPSREMOTE_TEST_PANE_PREVIEW_WIDTH=px):
    // three panes (idle, a message, a message and a transfer), pictured as
    // bars.png, and the Move menu at a right-hand pane's handle (menu.png,
    // sub.png; where they go is printed).
    if (const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_PANE_PREVIEW"); !folder.isEmpty()) {
        QTimer::singleShot(300, &window, [&window] {
            if (const int width = qEnvironmentVariableIntValue("OPSREMOTE_TEST_PANE_PREVIEW_WIDTH"); width > 0)
                window.resize(width, 760);
            window.openLocalTerminal(); // another tab, to move next to
        });
        QTimer::singleShot(700, &window, [&window] { window.openLocalTerminal(); });
        QTimer::singleShot(1200, &window, [&window] { window.openInSplit(Qt::Horizontal, QStringLiteral("local")); });
        QTimer::singleShot(1800, &window, [&window] { window.openInSplit(Qt::Vertical, QStringLiteral("local")); });
        QTimer::singleShot(3000, &window, [&window] {
            QList<TerminalPage *> panes;
            for (auto *pane : window.findChildren<TerminalPage *>())
                if (pane->isVisible())
                    panes.append(pane);
            if (panes.size() < 3)
                return;
            window.tabMessage(panes[1], QStringLiteral("Recording to ~/opsremote-logs/2026-11-22 web01.cast"));
            window.tabMessage(panes[2], QStringLiteral("Could not send the script deploy-web to the server: "
                                                       "permission denied for /var/tmp/opsremote-scripts"), true);
            auto *list = TransferList::instance();
            const int up = list->start(panes[2], QStringLiteral("backup-2026-11-22.tar.gz"), true, [] {},
                                       QStringLiteral("Cancel this transfer"));
            list->update(up, {}, 62000000, 100000000, QStringLiteral("59.1 MB of 95.4 MB · 1.4 MB/s"));
        });
        QTimer::singleShot(4000, &window, [&window, folder] {
            window.grab().save(folder + QStringLiteral("/bars.png"));
            TabMessageStrip *strip = nullptr;
            for (auto *each : window.findChildren<TabMessageStrip *>())
                if (each->isVisible() && each->cursor().shape() == Qt::OpenHandCursor
                    && (!strip || each->mapTo(&window, QPoint()).x() > strip->mapTo(&window, QPoint()).x()))
                    strip = each; // a right-hand pane
            if (!strip)
                return;
            // The handle's Move menu (with "Move Next To" open), pictured
            // once it shows.
            const QPoint at = strip->mapTo(&window, QPoint(0, strip->height()));
            QTimer::singleShot(400, &window, [folder, at] {
                QMenu *menu = nullptr;
                for (auto *widget : QApplication::topLevelWidgets())
                    if (auto *each = qobject_cast<QMenu *>(widget); each && each->isVisible())
                        menu = each;
                if (!menu || menu->actions().size() < 2)
                    return;
                auto *next = menu->actions().at(1)->menu();
                menu->setActiveAction(menu->actions().at(1));
                const int top = menu->actionGeometry(menu->actions().at(1)).top();
                if (next)
                    next->popup(menu->mapToGlobal(QPoint(menu->width() - 4, top)));
                QTimer::singleShot(300, menu, [menu, next, folder, at, top] {
                    menu->grab().save(folder + QStringLiteral("/menu.png"));
                    if (next)
                        next->grab().save(folder + QStringLiteral("/sub.png"));
                    std::printf("preview menu %d %d sub %d %d\n", at.x(), at.y(), at.x() + menu->width() - 4,
                                at.y() + top);
                    std::fflush(stdout);
                    menu->close();
                });
            });
            emit strip->handleClicked(strip->mapToGlobal(QPoint(0, strip->height())));
        });
    }
    // OPSREMOTE_TEST_OPEN=target: opens a quick-connect target (e.g.
    // vnc://host:5900) after 500 ms.
    // OPSREMOTE_TEST_OPEN: a quick-connect target (scheme://…) or a saved
    // session's path in the list (Folder/Name).
    if (const auto target = qEnvironmentVariable("OPSREMOTE_TEST_OPEN"); !target.isEmpty())
        QTimer::singleShot(500, &window, [&window, target] {
            if (target.contains(QStringLiteral("://")))
                window.openTarget(target);
            else
                window.openSessionByPath(target);
        });
    // OPSREMOTE_TEST_SAVE_OFFER=file: accepts the offer to save a typed
    // password (printing its text), and answers the vault's Create and Unlock
    // windows with the master password read from file (never printed).
    if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_SAVE_OFFER"); !file.isEmpty()) {
        auto *answer = new QTimer(&window);
        answer->setInterval(300);
        QObject::connect(answer, &QTimer::timeout, &window, [&window, file] {
            for (auto *page : window.findChildren<TerminalPage *>()) {
                auto *prompt = TabPrompt::of(page);
                if (!prompt->isActive())
                    continue;
                if (prompt->text().startsWith(QStringLiteral("Save the password"))
                    || prompt->text().startsWith(QStringLiteral("The saved password"))) {
                    std::printf("save offer: %s\n", qPrintable(prompt->text()));
                    std::fflush(stdout);
                    // Not from inside this timer: Save may wait in the vault's
                    // window, which this timer answers.
                    QTimer::singleShot(0, prompt, [prompt] { prompt->run(0); });
                } else if (page->property("lastPromptShown").toString() != prompt->text()) {
                    // Other questions (a disconnect…): shown once, left unanswered.
                    page->setProperty("lastPromptShown", prompt->text());
                    std::printf("tab question: %s\n", qPrintable(prompt->text()));
                }
                std::fflush(stdout);
            }
            // The same offer without the bars above the panes: a question window.
            for (auto *box : window.findChildren<QMessageBox *>()) {
                if (box->isVisible() && box->windowTitle() == QStringLiteral("Save Password")) {
                    std::printf("save offer: %s\n", qPrintable(box->text()));
                    std::fflush(stdout);
                    QTimer::singleShot(0, box, [box] { box->button(QMessageBox::Save)->click(); });
                }
            }
            QFile secret(file);
            if (!secret.open(QIODevice::ReadOnly))
                return;
            const auto master = QString::fromUtf8(secret.readAll()).trimmed();
            for (auto *top : QApplication::topLevelWidgets()) {
                if (!top->isVisible())
                    continue;
                if (auto *dialog = qobject_cast<QInputDialog *>(top);
                    dialog && dialog->labelText().contains(QStringLiteral("Master password"))) {
                    dialog->setTextValue(master);
                    dialog->accept();
                } else if (top->metaObject()->className() == QByteArrayLiteral("MasterPasswordDialog")) {
                    for (auto *field : top->findChildren<QLineEdit *>())
                        field->setText(master);
                    QMetaObject::invokeMethod(top, "accept");
                }
            }
        });
        answer->start();
    }
    // OPSREMOTE_TEST_TYPE_PASSWORD=file: types the password read from file
    // (never printed) into every terminal's log-on prompt after 4 s, or
    // OPSREMOTE_TEST_TYPE_PASSWORD_MS (split panes each have their own).
    if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_TYPE_PASSWORD"); !file.isEmpty()) {
        const int typeAt = qEnvironmentVariableIntValue("OPSREMOTE_TEST_TYPE_PASSWORD_MS");
        QTimer::singleShot(typeAt > 0 ? typeAt : 4000, &window, [&window, file] {
            QFile secret(file);
            if (!secret.open(QIODevice::ReadOnly))
                return;
            const QString password = QString::fromUtf8(secret.readAll()).trimmed();
            for (auto *terminal : window.findChildren<TerminalPage *>())
                terminal->typeText(password + QLatin1Char('\r'));
        });
    }
    // OPSREMOTE_TEST_PASTE=file: pastes the file's text into the first
    // terminal after 7 s and accepts the window that asks.
    // OPSREMOTE_TEST_PASTE_LINES=1 or 0 sets its "Send line by line" first,
    // OPSREMOTE_TEST_PASTE_PICTURE=png pictures it.
    if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_PASTE"); !file.isEmpty()) {
        QTimer::singleShot(7000, &window, [&window, file] {
            QFile source(file);
            const auto terminals = window.findChildren<QTermWidget *>();
            if (terminals.isEmpty() || !source.open(QIODevice::ReadOnly))
                return;
            QTimer::singleShot(700, &window, [] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                for (auto *box : dialog->findChildren<QCheckBox *>()) {
                    if (box->text() != QStringLiteral("Send line by line"))
                        continue;
                    std::printf("paste window: line by line offered: %d on: %d\n", int(box->isVisible()),
                                int(box->isChecked()));
                    if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_PASTE_LINES"))
                        box->setChecked(qEnvironmentVariableIntValue("OPSREMOTE_TEST_PASTE_LINES") == 1);
                }
                std::fflush(stdout);
                QTimer::singleShot(300, dialog, [dialog] {
                    if (const auto picture = qEnvironmentVariable("OPSREMOTE_TEST_PASTE_PICTURE"); !picture.isEmpty())
                        dialog->grab().save(picture);
                    dialog->accept();
                });
            });
            terminals.first()->pasteText(QString::fromUtf8(source.readAll()));
        });
    }
    // OPSREMOTE_TEST_TUNNEL_START=1: SSH Tunnels as a person uses it: the
    // first tunnel, Start, then (once it runs) Run Checks. Prints its state
    // and the texts of the boxes whenever they change ("tunnel …: …").
    // OPSREMOTE_TEST_TUNNEL_START_PASSWORD=file: types the password read from
    // file (never printed) into its field first.
    // OPSREMOTE_TEST_TUNNEL_START_FORGET=1: presses its "Forget the password"
    // instead of Start.
    // OPSREMOTE_TEST_TUNNEL_START_PICTURE=png: the window at the end
    // (OPSREMOTE_TEST_TUNNEL_START_MS, 9 s).
    if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_TUNNEL_START") > 0) {
        QTimer::singleShot(700, &window, [&window] {
            window.showTunnels();
            QWidget *tunnels = nullptr;
            for (auto *widget : QApplication::topLevelWidgets())
                if (widget->windowTitle() == QStringLiteral("SSH Tunnels"))
                    tunnels = widget;
            if (!tunnels)
                return;
            const auto field = [tunnels](const QString &name) {
                QLineEdit *found = nullptr;
                for (auto *each : tunnels->findChildren<QLineEdit *>())
                    if (each->accessibleName() == name)
                        found = each;
                return found;
            };
            const auto button = [tunnels](const QString &text) {
                QPushButton *found = nullptr;
                for (auto *each : tunnels->findChildren<QPushButton *>())
                    if (each->text() == text)
                        found = each;
                return found;
            };
            auto *password = field(QStringLiteral("Password"));
            if (password)
                std::printf("tunnel password field: %s\n", qPrintable(password->placeholderText()));
            if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_TUNNEL_START_PASSWORD"); !file.isEmpty() && password) {
                QFile secret(file);
                if (secret.open(QIODevice::ReadOnly))
                    password->insert(QString::fromUtf8(secret.readAll()).trimmed());
            }
            if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_TUNNEL_START_FORGET") > 0 && password)
                for (auto *action : password->actions())
                    if (action->isVisible())
                        QTimer::singleShot(0, action, &QAction::trigger);
            auto *watch = new QTimer(tunnels);
            QObject::connect(watch, &QTimer::timeout, tunnels, [tunnels, password, button] {
                QStringList now;
                if (auto *list = tunnels->findChild<QTreeWidget *>(); list && list->topLevelItemCount())
                    now << QStringLiteral("state: %1").arg(list->topLevelItem(0)->text(0));
                for (auto *card : tunnels->findChildren<QFrame *>(QStringLiteral("tunnelCard")))
                    for (auto *label : card->findChildren<QLabel *>())
                        if (label->text().startsWith(QStringLiteral("✓")) || label->text().startsWith(QStringLiteral("✕"))
                            || label->text().startsWith(QStringLiteral("…"))) {
                            now << QStringLiteral("box: %1").arg(tunnelStatus(label));
                        }
                if (password)
                    now << QStringLiteral("password field: %1").arg(password->placeholderText());
                const QStringList before = tunnels->property("testSaid").toStringList();
                for (const auto &line : std::as_const(now))
                    if (!before.contains(line))
                        std::printf("tunnel %s\n", qPrintable(line));
                std::fflush(stdout);
                tunnels->setProperty("testSaid", now);
                if (now.contains(QStringLiteral("state: Running")) && !tunnels->property("testChecked").toBool()) {
                    tunnels->setProperty("testChecked", true);
                    if (auto *checks = button(QStringLiteral("Run Checks")))
                        checks->click();
                }
            });
            watch->start(200);
            if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_TUNNEL_START_FORGET") == 0)
                if (auto *start = button(QStringLiteral("Start")))
                    QTimer::singleShot(0, start, &QPushButton::click);
            if (const auto picture = qEnvironmentVariable("OPSREMOTE_TEST_TUNNEL_START_PICTURE"); !picture.isEmpty()) {
                const int at = qEnvironmentVariableIntValue("OPSREMOTE_TEST_TUNNEL_START_MS");
                QTimer::singleShot(at > 0 ? at : 9000, tunnels, [tunnels, picture] { tunnels->grab().save(picture); });
            }
        });
    }
    // OPSREMOTE_TEST_LOGIN_FILE=file: answers a remote desktop's questions
    // for a test: its certificate with Connect Once (nothing saved), its
    // log-on with the password read from file (never printed or logged).
    // Also an SSH files tab's log-on, the FTP log-on and an FTPS
    // certificate (Accept Once).
    if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_LOGIN_FILE"); !file.isEmpty()) {
        auto *answer = new QTimer(&window);
        answer->setInterval(300);
        QObject::connect(answer, &QTimer::timeout, &window, [answer, file] {
            auto *modal = QApplication::activeModalWidget();
            // On macOS a message box owned by a window is a sheet, not an
            // application-modal dialog: look among the open windows too.
            if (!modal) {
                for (auto *widget : QApplication::topLevelWidgets())
                    if (widget->isVisible() && qobject_cast<QMessageBox *>(widget))
                        modal = widget;
            }
            if (!modal)
                return;
            // As a person would: only once it has been on screen a moment, so
            // the layout check (every 50 ms) always sees it first.
            static QPointer<QWidget> waiting;
            static QElapsedTimer shown;
            if (waiting != modal) {
                waiting = modal;
                shown.start();
            }
            if (shown.elapsed() < 300)
                return;
            // A certificate question, known by its buttons: macOS shows message
            // boxes without a title (watch pictures, 2026-12-09).
            const auto isCertificateQuestion = [](QMessageBox *box) {
                for (auto *button : box->buttons())
                    if (button->text() == QStringLiteral("Connect Once")
                        || button->text() == QStringLiteral("Accept Once"))
                        return true;
                return false;
            };
            if (auto *box = qobject_cast<QMessageBox *>(modal); box && isCertificateQuestion(box)) {
                for (auto *button : box->buttons())
                    if (button->text() == QStringLiteral("Connect Once")
                        || button->text() == QStringLiteral("Accept Once")) {
                        // Which question it was (new or changed), for tests.
                        std::fprintf(stderr, "test login: certificate question: %s\n",
                                     qPrintable(box->text()));
                        std::fprintf(stderr, "test login: certificate answered with Connect Once\n");
                        button->click();
                    }
                return;
            }
            if (!modal->windowTitle().startsWith(QStringLiteral("Log On to"))
                && modal->windowTitle() != QStringLiteral("FTP Log-on"))
                return;
            QFile secret(file);
            if (!secret.open(QIODevice::ReadOnly)) {
                std::fprintf(stderr, "test login: cannot read the password file\n");
                return;
            }
            QString password = QString::fromUtf8(secret.readAll()).trimmed();
            for (auto *field : modal->findChildren<QLineEdit *>())
                if (field->echoMode() == QLineEdit::Password)
                    field->setText(password);
            password.fill(QChar(0));
            if (auto *buttons = modal->findChild<QDialogButtonBox *>())
                buttons->button(QDialogButtonBox::Ok)->click();
            std::fprintf(stderr, "test login: log-on answered\n");
            // Servers ask in either order (log-on or certificate first);
            // a refused password stops it after three tries.
            const int tries = answer->property("tries").toInt() + 1;
            answer->setProperty("tries", tries);
            if (tries >= 3)
                answer->stop();
        });
        answer->start();
    }
    // OPSREMOTE_TEST_SELECT=ms|text: after ms, text counts as selected in a
    // terminal (as a finished selection does), for the clipboard rules.
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_SELECT"); spec.contains(QLatin1Char('|'))) {
        QTimer::singleShot(spec.section(QLatin1Char('|'), 0, 0).toInt(), &window, [spec] {
            Clipboard::selectionFinished(spec.section(QLatin1Char('|'), 1));
            std::fprintf(stderr, "test select: done\n");
        });
    }
    // OPSREMOTE_TEST_SIDE_PANEL_DRAG=px: drags the side panel's edge px to the
    // left with the mouse (press, moves, release), then prints the panel's
    // width, its minimum and the width its tabs need.
    if (const int drag = qEnvironmentVariableIntValue("OPSREMOTE_TEST_SIDE_PANEL_DRAG"); drag > 0) {
        QTimer::singleShot(1500, &window, [&window, drag] {
            QTabWidget *tabs = nullptr;
            for (auto *candidate : window.findChildren<QTabWidget *>())
                if (candidate->count() > 0 && candidate->tabText(0) == QStringLiteral("Sessions"))
                    tabs = candidate;
            auto *splitter = tabs ? qobject_cast<QSplitter *>(tabs->parentWidget()) : nullptr;
            if (!splitter)
                return;
            QWidget *handle = splitter->handle(1);
            const QPoint start(handle->width() / 2, handle->height() / 2);
            const auto send = [handle](QEvent::Type type, QPoint at, Qt::MouseButtons buttons) {
                QMouseEvent event(type, at, handle->mapToGlobal(at), Qt::LeftButton, buttons, Qt::NoModifier);
                QApplication::sendEvent(handle, &event);
            };
            std::fprintf(stderr, "side panel before: %d (minimum %d, tabs need %d)\n", tabs->width(),
                         tabs->minimumWidth(), tabs->tabBar()->sizeHint().width());
            send(QEvent::MouseButtonPress, start, Qt::LeftButton);
            for (int step = 1; step <= 10; ++step)
                send(QEvent::MouseMove, start - QPoint(drag * step / 10, 0), Qt::LeftButton);
            send(QEvent::MouseButtonRelease, start - QPoint(drag, 0), Qt::NoButton);
            QTimer::singleShot(300, tabs, [tabs] {
                std::fprintf(stderr, "side panel after: %d (minimum %d, tabs need %d, tab bar %d)\n",
                             tabs->width(), tabs->minimumWidth(), tabs->tabBar()->sizeHint().width(),
                             tabs->tabBar()->width());
            });
        });
    }
    // OPSREMOTE_TEST_WINDOW_FIT_SWEEP=1: opens the main tool windows one
    // after another (each closed again) so OPSREMOTE_TEST_WINDOW_FIT logs
    // how each fits the screen, then quits. Each also prints its place:
    // "window place: \"<title>\" off <x>,<y>, good|FAULT": how far its middle
    // is from its parent window's; good within 12 pixels, or where the edge of
    // the free area (as OPSREMOTE_TEST_FREE_AREA has it) holds it back.
    // OPSREMOTE_TEST_WINDOW_AT=x,y,w,h: the main window's place first.
    if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_WINDOW_FIT_SWEEP") > 0) {
        const QList<std::function<void()>> openers{
            [&window] { window.showPreferences(); },
            [&window] { window.showTunnels(); },
            [&window] { window.showKeyManager(); },
            [&window] { window.showRunCommand(nullptr); },
            [&window] { window.showScripts(); },
            [&window] { window.showNetworkTools(); },
            [&window] {
                QMetaObject::invokeMethod(&window, "createSessionOver", Q_ARG(QWidget *, &window),
                                          Q_ARG(QString, QStringLiteral("SSH")));
            },
            [&window] { QInputDialog::getText(&window, QStringLiteral("A question"), QStringLiteral("Name:")); },
            [&window] {
                if (auto *tree = window.findChild<QTreeWidget *>(); tree && tree->topLevelItemCount() > 0)
                    window.editFolderSettings(tree->topLevelItem(0));
            },
        };
        static std::function<void(int)> steps; // it calls itself
        auto *step = &steps;
        *step = [&window, openers, step](int index) {
            // Closes what the previous step opened (a modal window's
            // exec() returns, so this step's caller goes on).
            for (auto *top : QApplication::topLevelWidgets()) {
                if (top == &window || !top->isVisible() || !top->isWindow())
                    continue;
                printPlace(top);
                top->close();
            }
            if (index >= openers.size()) {
                QTimer::singleShot(300, qApp, &QCoreApplication::quit);
                return;
            }
            QTimer::singleShot(700, &window, [step, index] { (*step)(index + 1); });
            openers.at(index)();
        };
        if (const auto at = qEnvironmentVariable("OPSREMOTE_TEST_WINDOW_AT").split(QLatin1Char(',')); at.size() == 4)
            QTimer::singleShot(400, &window, [&window, at] {
                window.resize(at[2].toInt(), at[3].toInt());
                window.move(at[0].toInt(), at[1].toInt());
            });
        QTimer::singleShot(1200, &window, [step] { (*step)(0); });
    }
    // OPSREMOTE_TEST_DOWNLOAD=url|folder: Network Tools downloads url into
    // folder (the log line "download: … HTTP/2 …" says which protocol).
    if (const auto download = qEnvironmentVariable("OPSREMOTE_TEST_DOWNLOAD"); !download.isEmpty()) {
        QTimer::singleShot(500, &window, [&window, download] {
            window.showNetworkTools();
            auto *tools = window.networkTools();
            tools->showTool(QStringLiteral("download"));
            if (!NetToolsTest::setField(tools, QStringLiteral("download"), QStringLiteral("url"), download.section(QLatin1Char('|'), 0, 0))
                || !NetToolsTest::setField(tools, QStringLiteral("download"), QStringLiteral("folder"), QStringLiteral("Another folder"))
                || !NetToolsTest::setField(tools, QStringLiteral("download"), QStringLiteral("custom"), download.section(QLatin1Char('|'), 1))
                || !NetToolsTest::press(tools, QStringLiteral("download"), QStringLiteral("start")))
                std::fprintf(stderr, "test download: the download tool was not found\n");
        });
    }
    // OPSREMOTE_TEST_TERMINAL_MODES=leak|reset|ris: a local terminal where a
    // program "left" mouse and focus reports on (fed as if it had sent them);
    // with reset, Reset Terminal follows. Then a click and a focus change
    // reach the terminal, and its last lines are printed.
    if (const auto modes = qEnvironmentVariable("OPSREMOTE_TEST_TERMINAL_MODES"); !modes.isEmpty()) {
        QTimer::singleShot(300, &window, [&window] { window.openLocalTerminal(); });
        // cat echoes what reaches it (bash swallows focus reports).
        QTimer::singleShot(1500, &window, [&window] {
            if (auto *terminal = window.findChild<QTermWidget *>())
                terminal->sendText(QStringLiteral("cat\r"));
        });
        QTimer::singleShot(2500, &window, [&window, modes] {
            auto *page = window.findChild<TerminalPage *>();
            auto *terminal = page ? page->findChild<QTermWidget *>() : nullptr;
            if (!terminal)
                return;
            static const QByteArray on = QByteArrayLiteral("\x1b[?1000h\x1b[?1004h");
            terminal->receiveData(on.constData(), static_cast<int>(on.size()));
            if (modes == QStringLiteral("reset"))
                page->resetTerminalModes();
            // ris: a full reset (ESC c, as the reset command sends), focus only.
            if (modes == QStringLiteral("ris")) {
                static const QByteArray ris = QByteArrayLiteral("\x1b" "c\x1b[?1004h\x1b" "c");
                terminal->receiveData(ris.constData(), static_cast<int>(ris.size()));
            }
            QWidget *display = nullptr;
            for (auto *child : terminal->findChildren<QWidget *>())
                if (QString::fromLatin1(child->metaObject()->className()).endsWith(QStringLiteral("TerminalDisplay")))
                    display = child;
            if (!display)
                return;
            const QPointF at(40, 40);
            QMouseEvent press(QEvent::MouseButtonPress, at, display->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton,
                              Qt::NoModifier);
            QMouseEvent release(QEvent::MouseButtonRelease, at, display->mapToGlobal(at), Qt::LeftButton,
                                Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(display, &press);
            QApplication::sendEvent(display, &release);
            QFocusEvent out(QEvent::FocusOut), in(QEvent::FocusIn);
            QApplication::sendEvent(display, &out);
            QApplication::sendEvent(display, &in);
            QTimer::singleShot(1000, terminal, [terminal] {
                QBuffer buffer;
                buffer.open(QIODevice::WriteOnly);
                terminal->saveHistory(&buffer);
                const auto lines = QString::fromUtf8(buffer.data()).trimmed().split(QLatin1Char('\n'));
                for (const auto &line : lines.mid(qMax(0, int(lines.size()) - 2)))
                    std::fprintf(stderr, "test modes: %s\n", qPrintable(line));
            });
        });
    }
    // OPSREMOTE_TEST_PANE_HANDLE=ms: the pointer is over the first pane bar's
    // move handle after ms (its hover look, for a picture).
    if (const int delay = qEnvironmentVariableIntValue("OPSREMOTE_TEST_PANE_HANDLE"); delay > 0) {
        QTimer::singleShot(delay, &window, [&window] {
            for (auto *strip : window.findChildren<TabMessageStrip *>())
                if (strip->isVisible() && strip->cursor().shape() == Qt::OpenHandCursor) {
                    const QPointF at(4, strip->height() / 2.0);
                    QMouseEvent move(QEvent::MouseMove, at, strip->mapToGlobal(at), Qt::NoButton, Qt::NoButton,
                                     Qt::NoModifier);
                    QApplication::sendEvent(strip, &move);
                    break;
                }
        });
    }
    if (const int size = qEnvironmentVariableIntValue("OPSREMOTE_TEST_FONT_SIZE"); size > 0) {
        QTimer::singleShot(500, &window, [size] {
            auto font = QApplication::font();
            font.setPointSize(size);
            QApplication::setFont(font);
            refreshWidgetFonts();
        });
    }
    if (const auto page = qEnvironmentVariable("OPSREMOTE_TEST_PREFERENCES"); !page.isEmpty()) {
        // "main" pictures the main window instead, "modal" the open dialog,
        // "tunnels" the SSH Tunnels window.
        QTimer::singleShot(300, &window, [&window, page] {
            if (page != QStringLiteral("main") && page != QStringLiteral("modal")
                && page != QStringLiteral("tunnels"))
                window.showPreferences(page);
            if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_ADMIN"))
                window.openLocalTerminalAsAdministrator();
            // OPSREMOTE_TEST_SESSION_WINDOW=protocol: the New Session window
            // for that protocol (picture it with OPSREMOTE_TEST_PREFERENCES=modal).
            if (const auto protocol = qEnvironmentVariable("OPSREMOTE_TEST_SESSION_WINDOW"); !protocol.isEmpty())
                QTimer::singleShot(0, &window, [&window, protocol] {
                    QMetaObject::invokeMethod(&window, "createSessionOver", Q_ARG(QWidget *, &window),
                                              Q_ARG(QString, protocol));
                });
            // OPSREMOTE_TEST_TYPE_MS: when, instead of 3 s (after a password
            // typed by OPSREMOTE_TEST_TYPE_PASSWORD at 4 s, say).
            if (const auto text = qEnvironmentVariable("OPSREMOTE_TEST_TYPE"); !text.isEmpty()) {
                const int typeAt = qEnvironmentVariableIntValue("OPSREMOTE_TEST_TYPE_MS");
                // OPSREMOTE_TEST_TYPE_OTHERS=text: typed into every other
                // terminal (split panes) at the same time.
                QTimer::singleShot(typeAt > 0 ? typeAt : 3000, &window, [&window, text] {
                    const auto terminals = window.findChildren<TerminalPage *>();
                    if (terminals.isEmpty())
                        return;
                    terminals.first()->typeText(text + QLatin1Char('\r'));
                    if (const auto others = qEnvironmentVariable("OPSREMOTE_TEST_TYPE_OTHERS"); !others.isEmpty())
                        for (auto *terminal : terminals.mid(1))
                            terminal->typeText(others + QLatin1Char('\r'));
                });
            }
            if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_SPLIT")) {
                // OPSREMOTE_TEST_SPLIT_TARGET: the first tab (a quick-connect
                // target) instead of a local terminal.
                if (const auto target = qEnvironmentVariable("OPSREMOTE_TEST_SPLIT_TARGET"); !target.isEmpty())
                    window.openTarget(target);
                else if (const auto path = qEnvironmentVariable("OPSREMOTE_TEST_SPLIT_SESSION"); !path.isEmpty())
                    window.openSessionByPath(path);
                else
                    window.openLocalTerminal();
                // OPSREMOTE_TEST_SPLIT=down-same: down with a local terminal,
                // then right with the same session; otherwise right, then down.
                if (qEnvironmentVariable("OPSREMOTE_TEST_SPLIT") == QStringLiteral("down-same")) {
                    // As by hand: a while apart, the second beside the first
                    // pane's saved session (OPSREMOTE_TEST_SPLIT_SESSION, by path).
                    QTimer::singleShot(1500, &window, [&window] {
                        window.openInSplit(Qt::Vertical, QStringLiteral("local"));
                        std::fprintf(stderr, "test split: down done\n");
                    });
                    QTimer::singleShot(3000, &window, [&window] {
                        QString id;
                        for (auto *terminal : window.findChildren<TerminalPage *>())
                            if (!terminal->property("sessionId").toString().isEmpty())
                                id = terminal->property("sessionId").toString().section(QLatin1Char('#'), 0, 0);
                        std::fprintf(stderr, "test split: right with %s\n", qPrintable(id));
                        window.openInSplit(Qt::Horizontal, id);
                        std::fprintf(stderr, "test split: right done\n");
                    });
                } else if (qEnvironmentVariable("OPSREMOTE_TEST_SPLIT") == QStringLiteral("sessions")) {
                    // =sessions: right, then down, both with the first pane's
                    // saved session (OPSREMOTE_TEST_SPLIT_SESSION): no local
                    // terminal, for pictures.
                    QString id;
                    for (auto *terminal : window.findChildren<TerminalPage *>())
                        if (!terminal->property("sessionId").toString().isEmpty())
                            id = terminal->property("sessionId").toString().section(QLatin1Char('#'), 0, 0);
                    window.openInSplit(Qt::Horizontal, id);
                    window.openInSplit(Qt::Vertical, id);
                } else {
                    window.openInSplit(Qt::Horizontal, QStringLiteral("local"));
                    window.openInSplit(Qt::Vertical, QStringLiteral("local"));
                }
                if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_MULTIEXEC")) {
                    for (auto *terminal : window.findChildren<TerminalPage *>())
                        terminal->setMultiExecTarget(true);
                    window.updateMultiExecIndicator();
                }
            }
            if (page == QStringLiteral("tunnels")) {
                for (auto *widget : QApplication::topLevelWidgets()) {
                    if (widget->windowTitle() == QStringLiteral("SSH Tunnels"))
                        widget->show();
                }
                // OPSREMOTE_TEST_TUNNEL_PICK=1: choose the first SSH server
                // ("Another server") through the open dropdown, as a click would;
                // =new: choose "New…", fill in the window that opens (name
                // OPSREMOTE_TEST_NEW_NAME, host 192.0.2.7) and save it.
                if (const auto pick = qEnvironmentVariable("OPSREMOTE_TEST_TUNNEL_PICK"); !pick.isEmpty()) {
                    const bool makeNew = pick == QStringLiteral("new");
                    if (makeNew) {
                        QTimer::singleShot(900, &window, [] {
                            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                            if (!dialog) {
                                std::fprintf(stderr, "tunnel new: no window opened\n");
                                return;
                            }
                            auto fields = dialog->findChildren<QLineEdit *>();
                            if (!fields.isEmpty())
                                fields.first()->setText(qEnvironmentVariable("OPSREMOTE_TEST_NEW_NAME"));
                            for (auto *field : fields)
                                if (field->placeholderText() == QStringLiteral("hostname or IP address"))
                                    field->setText(QStringLiteral("192.0.2.7"));
                            QString protocol;
                            for (auto *box : dialog->findChildren<QComboBox *>())
                                if (!box->isEnabled() && box->findText(QStringLiteral("SSH")) >= 0)
                                    protocol = box->currentText();
                            std::fprintf(stderr, "tunnel new: window \"%s\", protocol fixed to \"%s\"\n",
                                         qPrintable(dialog->windowTitle()), qPrintable(protocol));
                            if (auto *buttons = dialog->findChild<QDialogButtonBox *>())
                                if (auto *save = buttons->button(QDialogButtonBox::Save))
                                    save->click();
                            QTimer::singleShot(400, [] {
                                for (auto *widget : QApplication::topLevelWidgets()) {
                                    if (widget->windowTitle() != QStringLiteral("SSH Tunnels"))
                                        continue;
                                    for (auto *combo : widget->findChildren<QComboBox *>())
                                        if (combo->accessibleName() == QStringLiteral("SSH server"))
                                            std::fprintf(stderr, "tunnel new: chosen \"%s\"\n",
                                                         qPrintable(combo->currentText()));
                                }
                            });
                        });
                    }
                    QTimer::singleShot(300, &window, [makeNew] {
                        for (auto *widget : QApplication::topLevelWidgets()) {
                            if (widget->windowTitle() != QStringLiteral("SSH Tunnels"))
                                continue;
                            for (auto *combo : widget->findChildren<QComboBox *>()) {
                                if (combo->accessibleName() != QStringLiteral("SSH server"))
                                    continue;
                                combo->showPopup();
                                auto *view = combo->view();
                                int row = 0;
                                if (makeNew)
                                    row = combo->findText(QStringLiteral("New…"));
                                view->setCurrentIndex(view->model()->index(row, 0));
                                QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                                QApplication::sendEvent(view, &press);
                                std::fprintf(stderr, "tunnel pick: done\n");
                                return;
                            }
                        }
                    });
                }
                // OPSREMOTE_TEST_TUNNEL_MORE=1: click More Options (the window
                // should make room for them).
                if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_TUNNEL_MORE") > 0) {
                    QTimer::singleShot(400, &window, [] {
                        for (auto *widget : QApplication::topLevelWidgets()) {
                            if (widget->windowTitle() != QStringLiteral("SSH Tunnels"))
                                continue;
                            std::fprintf(stderr, "tunnel more: window height %d\n", widget->height());
                            for (auto *button : widget->findChildren<QAbstractButton *>())
                                if (button->text() == QStringLiteral("More Options"))
                                    button->click();
                            QTimer::singleShot(300, widget, [widget] {
                                std::fprintf(stderr, "tunnel more: window height %d after\n", widget->height());
                            });
                        }
                    });
                }
                // OPSREMOTE_TEST_TUNNEL_HOVER=folder: hover over each cell of the
                // first tunnel and each info icon; prints what appears
                // ("tunnel hover <what>: …") and pictures it into folder.
                if (const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_TUNNEL_HOVER"); !folder.isEmpty()) {
                    QTimer::singleShot(700, &window, [folder] {
                        const auto hover = [&folder](QWidget *target, QPoint at, const QString &what) {
                            // The one before fades for a moment.
                            QToolTip::hideText();
                            for (int i = 0; QToolTip::isVisible() && i < 40; ++i) {
                                QThread::msleep(25);
                                QCoreApplication::processEvents();
                            }
                            QHelpEvent help(QEvent::ToolTip, at, target->mapToGlobal(at));
                            QApplication::sendEvent(target, &help);
                            const QString said = QToolTip::isVisible() ? QToolTip::text() : QString();
                            std::printf("tunnel hover %s: %s\n", qPrintable(what), qPrintable(said.simplified()));
                            for (auto *top : QApplication::topLevelWidgets())
                                if (top->inherits("QTipLabel") && top->isVisible() && !said.isEmpty())
                                    top->grab().save(QStringLiteral("%1/%2.png").arg(folder, what));
                        };
                        QDir().mkpath(folder);
                        for (auto *widget : QApplication::topLevelWidgets()) {
                            if (widget->windowTitle() != QStringLiteral("SSH Tunnels"))
                                continue;
                            if (auto *list = widget->findChild<QTreeWidget *>(); list && list->topLevelItemCount())
                                for (int column = 0; column < list->columnCount(); ++column)
                                    hover(list->viewport(),
                                          list->visualRect(list->model()->index(0, column)).center(),
                                          QStringLiteral("cell-%1").arg(column));
                            int icon = 0;
                            for (auto *button : widget->findChildren<QAbstractButton *>())
                                if (button->isVisible() && button->accessibleName() == QStringLiteral("Information"))
                                    hover(button, button->rect().center(), QStringLiteral("info-%1").arg(++icon));
                        }
                        std::fflush(stdout);
                    });
                }
                // OPSREMOTE_TEST_TUNNEL_KINDS=1: open the list of kinds;
                // OPSREMOTE_TEST_TUNNEL_KINDS_PICTURE=png pictures it.
                if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_TUNNEL_KINDS") > 0) {
                    QTimer::singleShot(400, &window, [] {
                        for (auto *widget : QApplication::topLevelWidgets())
                            if (widget->windowTitle() == QStringLiteral("SSH Tunnels"))
                                for (auto *box : widget->findChildren<QComboBox *>())
                                    if (box->accessibleName() == QStringLiteral("Kind")) {
                                        box->showPopup();
                                        if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_TUNNEL_KINDS_PICTURE");
                                            !file.isEmpty())
                                            QTimer::singleShot(300, box, [box, file] { box->view()->window()->grab().save(file); });
                                    }
                    });
                }
                // OPSREMOTE_TEST_TUNNEL_GROW=n: + (a forward) n times, then
                // + New Tunnel n times, printing the heights after each.
                if (const int times = qEnvironmentVariableIntValue("OPSREMOTE_TEST_TUNNEL_GROW"); times > 0) {
                    for (int step = 0; step < 2 * times; ++step) {
                        QTimer::singleShot(400 + step * 250, &window, [step, times] {
                            for (auto *widget : QApplication::topLevelWidgets()) {
                                if (widget->windowTitle() != QStringLiteral("SSH Tunnels"))
                                    continue;
                                for (auto *button : widget->findChildren<QAbstractButton *>()) {
                                    if (step < times && button->accessibleName() == QStringLiteral("Add forward"))
                                        button->click();
                                    if (step >= times && button->text() == QStringLiteral("+ New Tunnel"))
                                        button->click();
                                }
                                QTimer::singleShot(200, widget, [widget, step] {
                                    QListWidget *forwards = nullptr;
                                    for (auto *list : widget->findChildren<QListWidget *>())
                                        if (list->accessibleName() == QStringLiteral("Forwards"))
                                            forwards = list;
                                    auto *tunnels = widget->findChild<QTreeWidget *>();
                                    std::fprintf(stderr,
                                                 "tunnel grow %d: window %d, forwards %d rows %d high%s, "
                                                 "tunnels %d rows %d high%s\n",
                                                 step + 1, widget->height(), forwards ? forwards->count() : -1,
                                                 forwards ? forwards->height() : -1,
                                                 forwards && forwards->verticalScrollBar()->isVisible()
                                                     ? " (scrolls)" : "",
                                                 tunnels ? tunnels->topLevelItemCount() : -1,
                                                 tunnels ? tunnels->height() : -1,
                                                 tunnels && tunnels->verticalScrollBar()->isVisible()
                                                     ? " (scrolls)" : "");
                                });
                            }
                        });
                    }
                }
                // OPSREMOTE_TEST_TUNNEL_FORWARDS=1: click the second forward,
                // then +, then −, printing the list after each.
                if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_TUNNEL_FORWARDS") > 0) {
                    QTimer::singleShot(300, &window, [] {
                        for (auto *widget : QApplication::topLevelWidgets()) {
                            if (widget->windowTitle() != QStringLiteral("SSH Tunnels"))
                                continue;
                            QListWidget *list = nullptr;
                            for (auto *candidate : widget->findChildren<QListWidget *>())
                                if (candidate->accessibleName() == QStringLiteral("Forwards"))
                                    list = candidate;
                            if (!list)
                                return;
                            const auto print = [list](const char *step) {
                                QStringList rows;
                                for (int i = 0; i < list->count(); ++i)
                                    rows << list->item(i)->text();
                                std::fprintf(stderr, "tunnel forwards %s: current %d [%s]\n", step,
                                             list->currentRow(), qPrintable(rows.join(QStringLiteral(" | "))));
                            };
                            const auto click = [](QWidget *target, QPoint point) {
                                QMouseEvent press(QEvent::MouseButtonPress, point, target->mapToGlobal(point),
                                                  Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                                QApplication::sendEvent(target, &press);
                                QMouseEvent release(QEvent::MouseButtonRelease, point, target->mapToGlobal(point),
                                                    Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                                QApplication::sendEvent(target, &release);
                            };
                            const auto button = [widget](const QString &text) -> QAbstractButton * {
                                for (auto *candidate : widget->findChildren<QAbstractButton *>())
                                    if (candidate->accessibleName() == text)
                                        return candidate;
                                return nullptr;
                            };
                            print("start");
                            click(list->viewport(), list->visualItemRect(list->item(1)).center());
                            print("clicked row 1");
                            if (auto *add = button(QStringLiteral("Add forward")))
                                add->click();
                            print("added");
                            if (auto *remove = button(QStringLiteral("Remove forward")))
                                remove->click();
                            print("removed");
                            return;
                        }
                    });
                }
            }
            // OPSREMOTE_TEST_CONTAINER_KINDS=1: Docker, then Kubernetes, in one New
            // Session window; what stands in "Container" each time (no. 239).
            if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_CONTAINER_KINDS")) {
                QTimer::singleShot(300, &window, [] {
                    const auto wait = [](int ms) {
                        QEventLoop loop;
                        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
                        loop.exec();
                    };
                    const auto kind = [&](QDialog *dialog, const QString &protocol, const char *step) {
                        for (auto *box : dialog->findChildren<QComboBox *>())
                            if (box->findText(QStringLiteral("XDMCP")) >= 0 && box->findText(QStringLiteral("SSH")) >= 0)
                                box->setCurrentText(protocol);
                        wait(2000);
                        const auto *container = dialog->findChild<QComboBox *>(QStringLiteral("container"));
                        std::fprintf(stderr, "container kinds: %s: \"%s\", hint \"%s\"\n", step, qPrintable(container->currentText()),
                                     qPrintable(container->lineEdit()->placeholderText()));
                        return container->lineEdit();
                    };
                    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    if (!dialog) {
                        std::fprintf(stderr, "container kinds: no window\n");
                        QCoreApplication::exit(1);
                        return;
                    }
                    const QString docker = QStringLiteral("Container (Docker)"), kubernetes = QStringLiteral("Container (Kubernetes)");
                    kind(dialog, docker, "docker");
                    kind(dialog, kubernetes, "kubernetes");
                    auto *typed = kind(dialog, docker, "docker again");
                    typed->selectAll();
                    typed->insert(QStringLiteral("mine"));
                    emit typed->textEdited(typed->text());
                    kind(dialog, kubernetes, "own name kept");
                    dialog->reject();
                    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
                });
            }
            // OPSREMOTE_TEST_NEWSESSION=protocol: the New Session window with
            // that protocol, its visible tabs printed and pictured to
            // OPSREMOTE_TEST_NEWSESSION_PICTURE, then closed (OPSREMOTE_TEST_NEWSESSION_TABS:
            // tab names to open first).
            if (const auto protocol = qEnvironmentVariable("OPSREMOTE_TEST_NEWSESSION"); !protocol.isEmpty()) {
                QTimer::singleShot(200, &window, [protocol] {
                    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    if (!dialog)
                        return;
                    for (auto *box : dialog->findChildren<QComboBox *>())
                        if (box->findText(QStringLiteral("XDMCP")) >= 0 && box->findText(QStringLiteral("SSH")) >= 0)
                            box->setCurrentText(protocol);
                    // OPSREMOTE_TEST_NEWSESSION_TABS=a,b: these tabs opened first.
                    for (const auto &name : qEnvironmentVariable("OPSREMOTE_TEST_NEWSESSION_TABS").split(QLatin1Char(','), Qt::SkipEmptyParts))
                        for (auto *tabWidget : dialog->findChildren<QTabWidget *>())
                            for (int i = 0; i < tabWidget->count(); ++i)
                                if (tabWidget->tabText(i).contains(name.trimmed(), Qt::CaseInsensitive))
                                    tabWidget->setCurrentIndex(i);
                    // OPSREMOTE_TEST_NEWSESSION_FILL=1: every second drop-down, number and
                    // switch given its own value, and every text field that inherits one,
                    // so pictures show both kinds of row.
                    if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_NEWSESSION_FILL")) {
                        int n = 0;
                        for (auto *box : dialog->findChildren<QComboBox *>())
                            if (!box->isEditable() && box->count() > 1 && n++ % 2)
                                box->setCurrentIndex(1);
                        for (auto *box : dialog->findChildren<QSpinBox *>())
                            if (n++ % 2)
                                box->setValue(box->minimum() + 3);
                        for (auto *box : dialog->findChildren<QCheckBox *>())
                            if (n++ % 2)
                                box->toggle();
                        for (auto *edit : dialog->findChildren<QLineEdit *>())
                            if (edit->property("inheritedText").isValid())
                                edit->setText(QStringLiteral("own value"));
                    }
                    QTimer::singleShot(600, dialog, [dialog] {
                        QStringList tabs;
                        for (auto *tabWidget : dialog->findChildren<QTabWidget *>()) {
                            if (!tabWidget->isVisible())
                                continue;
                            QStringList names;
                            for (int i = 0; i < tabWidget->count(); ++i)
                                if (tabWidget->isTabVisible(i))
                                    names << tabWidget->tabText(i);
                            tabs << QStringLiteral("%1: %2").arg(tabWidget->objectName(), names.join(QStringLiteral(" · ")));
                        }
                        std::fprintf(stderr, "session tabs: %s\n", qPrintable(tabs.join(QStringLiteral(" || "))));
                        // OPSREMOTE_TEST_NEWSESSION_ROWS=1: every shown tab's cards and rows.
                        if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_NEWSESSION_ROWS")) {
                            for (auto *tabWidget : dialog->findChildren<QTabWidget *>()) {
                                if (!tabWidget->isVisible())
                                    continue;
                                for (int i = 0; i < tabWidget->count(); ++i) {
                                    if (!tabWidget->isTabVisible(i))
                                        continue;
                                    std::fprintf(stderr, "TAB %s\n", qPrintable(tabWidget->tabText(i)));
                                    for (auto *form : tabWidget->widget(i)->findChildren<QFormLayout *>()) {
                                        if (auto *card = qobject_cast<QFrame *>(form->parentWidget());
                                            card && card->objectName() == QStringLiteral("formCard"))
                                            if (auto *title = card->findChild<QLabel *>())
                                                std::fprintf(stderr, "  CARD %s\n", qPrintable(title->text()));
                                        for (int row = 0; row < form->rowCount(); ++row) {
                                            QString label;
                                            if (auto *item = form->itemAt(row, QFormLayout::LabelRole); item && item->widget())
                                                if (auto *text = qobject_cast<QLabel *>(item->widget()))
                                                    label = text->text();
                                            QString field;
                                            for (auto role : {QFormLayout::FieldRole, QFormLayout::SpanningRole}) {
                                                auto *item = form->itemAt(row, role);
                                                QWidget *w = item ? item->widget() : nullptr;
                                                if (!w)
                                                    continue;
                                                // [x] on, [ ] off; "(greyed)" for a field that cannot be used.
                                                if (auto *box = qobject_cast<QCheckBox *>(w); box || (box = w->findChild<QCheckBox *>()))
                                                    field = (box->isChecked() ? QStringLiteral("[x] ") : QStringLiteral("[ ] ")) + box->text();
                                                else if (auto *combo = qobject_cast<QComboBox *>(w); combo || (combo = w->findChild<QComboBox *>()))
                                                    field = QStringLiteral("(list) ") + combo->currentText()
                                                            + (combo->isEnabled() ? QString() : QStringLiteral(" (greyed)"));
                                                else if (auto *spin = qobject_cast<QAbstractSpinBox *>(w); spin || (spin = w->findChild<QAbstractSpinBox *>()))
                                                    field = QStringLiteral("(number) ") + spin->text()
                                                            + (spin->isEnabled() ? QString() : QStringLiteral(" (greyed)"));
                                                else if (auto *edit = qobject_cast<QLineEdit *>(w); edit || (edit = w->findChild<QLineEdit *>()))
                                                    field = QStringLiteral("(text) ") + edit->placeholderText();
                                                else if (auto *text = qobject_cast<QLabel *>(w); text || (text = w->findChild<QLabel *>()))
                                                    field = QStringLiteral("(note) ") + text->text().left(70);
                                                else
                                                    field = QStringLiteral("(%1)").arg(QString::fromLatin1(w->metaObject()->className()));
                                            }
                                            if (!label.isEmpty() || !field.isEmpty())
                                                std::fprintf(stderr, "    %s %s\n", qPrintable(label), qPrintable(field));
                                        }
                                    }
                                }
                            }
                        }
                        if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_NEWSESSION_PICTURE"); !file.isEmpty())
                            dialog->grab().save(file);
                        dialog->reject();
                    });
                });
                QMetaObject::invokeMethod(&window, "createSession");
            }
            if (const auto search = qEnvironmentVariable("OPSREMOTE_TEST_SEARCH"); !search.isEmpty()) {
                if (auto *box = window.findChild<QLineEdit *>(QStringLiteral("sessionSearch")))
                    box->setText(search);
            }
            QTimer::singleShot(qEnvironmentVariableIntValue("OPSREMOTE_TEST_DELAY_MS") > 0 ? qEnvironmentVariableIntValue("OPSREMOTE_TEST_DELAY_MS") : 700, &window, [&window, page] {
                const auto file = qEnvironmentVariable("OPSREMOTE_TEST_SCREENSHOT");
                if (file.isEmpty())
                    return;
                // Said once the picture is there, for scripts that check it.
                QTimer::singleShot(1500, qApp, [file] {
                    if (QFile::exists(file)) {
                        std::printf("preferences pictured\n");
                        qApp->setProperty("opsremoteTestPictured", true);
                        std::fflush(stdout);
                    }
                });
                if (page == QStringLiteral("main")) {
                    window.grab().save(file);
                    // Button text in a window that is not in front, for the
                    // interactive runner (black on dark on macOS before 0.7.1).
                    const auto palette = QApplication::palette();
                    const int contrast = qAbs(palette.color(QPalette::Inactive, QPalette::ButtonText).lightness()
                                              - palette.color(QPalette::Inactive, QPalette::Button).lightness());
                    std::printf("inactive button text %s\n", contrast >= 80 ? "readable" : "unreadable");
                    // Each row of the session list, for checks of the picture:
                    // level, kind, and its first cell in window pixels.
                    if (auto *tree = window.findChild<QTreeWidget *>(QStringLiteral("sessionTree"))) {
                        // The list fills the side panel: its width says the panel's.
                        std::printf("panel width %d\n", tree->width());
                        for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                            int level = 0;
                            for (auto *parent = (*it)->parent(); parent; parent = parent->parent())
                                ++level;
                            const QRect cell = tree->visualItemRect(*it);
                            const QPoint corner = tree->viewport()->mapTo(&window, QPoint(tree->visualRect(tree->indexFromItem(*it)).left(), cell.top()));
                            // A closed folder's rows have no place.
                            if (!cell.isValid())
                                continue;
                            // ... and whether its host answers (the dot).
                            const char *dot = "-";
                            if (auto *status = window.findChild<HostStatusChecker *>()) {
                                switch (status->status((*it)->data(0, mainwindow_p::SessionIdRole).toString())) {
                                case HostStatusChecker::Status::Up: dot = "up"; break;
                                case HostStatusChecker::Status::Down: dot = "down"; break;
                                case HostStatusChecker::Status::Checking: dot = "checking"; break;
                                case HostStatusChecker::Status::Unknown: break;
                                }
                            }
                            std::printf("row %d %s %d %d %d %s %s\n", level,
                                        (*it)->childCount() > 0 || (*it)->text(0) == QStringLiteral("Local") ? "folder" : "session", corner.x(), corner.y(),
                                        cell.height(), dot, qPrintable((*it)->text(0)));
                        }
                    }
                    std::fflush(stdout);
                    return;
                }
                // "tunnels" pictures the SSH Tunnels window.
                if (page == QStringLiteral("tunnels")) {
                    for (auto *widget : QApplication::topLevelWidgets()) {
                        if (widget->isVisible() && widget->windowTitle() == QStringLiteral("SSH Tunnels"))
                            widget->grab().save(file);
                    }
                    return;
                }
                // "modal" pictures the dialog that is open.
                if (page == QStringLiteral("modal")) {
                    if (auto *dialog = QApplication::activeModalWidget())
                        dialog->grab().save(file);
                    return;
                }
                // OPSREMOTE_TEST_PREFERENCES_HEIGHT=px: taller first, to show a whole page.
                const int height = qEnvironmentVariableIntValue("OPSREMOTE_TEST_PREFERENCES_HEIGHT");
                for (auto *widget : QApplication::topLevelWidgets()) {
                    if (!widget->isVisible() || widget->windowTitle() != QStringLiteral("Preferences"))
                        continue;
                    if (height <= 0) {
                        widget->grab().save(file);
                        continue;
                    }
                    widget->resize(widget->width(), height);
                    QTimer::singleShot(400, widget, [widget, file] { widget->grab().save(file); });
                }
            });
        });
    }
    // OPSREMOTE_TEST_CLOSE_SIDE=menu item: four local terminals, then that
    // item of the second tab's menu ("Close Tabs to the Right"…); prints
    // the tabs left.
    if (const auto item = qEnvironmentVariable("OPSREMOTE_TEST_CLOSE_SIDE"); !item.isEmpty()) {
        QTimer::singleShot(300, &window, [&window, item] {
            for (int count = 0; count < 4; ++count)
                window.openLocalTerminal();
            QTimer::singleShot(1500, &window, [&window, item] {
                QTabWidget *tabs = nullptr; // the one holding the terminals
                for (auto *candidate : window.findChildren<QTabWidget *>())
                    if (candidate->count() > 0 && qobject_cast<TerminalPage *>(candidate->widget(0)))
                        tabs = candidate;
                if (!tabs)
                    return;
                for (int index = 0; index < tabs->count(); ++index)
                    tabs->setTabText(index, QStringLiteral("T%1").arg(index + 1));
                QTimer::singleShot(300, &window, [item] {
                    if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                        for (auto *action : menu->actions())
                            if (action->text() == item) {
                                std::fprintf(stderr, "test close side: %s enabled %d\n", qPrintable(item),
                                             action->isEnabled());
                                action->trigger();
                            }
                        menu->close();
                    }
                });
                QTimer::singleShot(900, &window, [tabs] {
                    QStringList left;
                    for (int index = 0; index < tabs->count(); ++index)
                        left << tabs->tabText(index);
                    std::fprintf(stderr, "test close side: tabs left %s\n", qPrintable(left.join(QLatin1Char(' '))));
                });
                emit tabs->tabBar()->customContextMenuRequested(tabs->tabBar()->tabRect(1).center());
            });
        });
    }
    // OPSREMOTE_TEST_FULL_SCREEN_KEYS=1: a remote desktop tab (to a server
    // that never answers) gets Ctrl+Alt+Return, Ctrl+Alt+keypad Enter and
    // Ctrl+Alt+F, each pressed twice; prints whether it was full screen
    // after each (the key is set in Keyboard shortcuts).
    // =ended, =ended-vnc: the same after the connection was refused (a closed
    // port), in an RDP or a VNC tab; prints whether the ended bar was up.
    if (const auto when = qEnvironmentVariable("OPSREMOTE_TEST_FULL_SCREEN_KEYS"); !when.isEmpty()) {
        QTimer::singleShot(300, &window, [&window, ended = when.startsWith(QStringLiteral("ended")),
                                          vnc = when.endsWith(QStringLiteral("vnc"))] {
            auto settings = silentServer(&window);
            if (ended)
                settings.port = 9;
            RemoteScreenPage *page = nullptr;
            if (vnc) {
                VncPageSettings vncSettings;
                vncSettings.connection.host = settings.host;
                vncSettings.connection.port = settings.port;
                page = new VncPage(vncSettings);
            } else {
                page = new RdpPage(settings);
            }
            window.openTestTab(page, vnc ? QStringLiteral("VNC test") : QStringLiteral("RDP test"));
            // Windows takes about 2 s to refuse a connection.
            QTimer::singleShot(ended ? 4000 : 0, page, [page, ended] {
                if (ended) {
                    const auto *bar = page->findChild<SessionEndedPanel *>();
                    std::fprintf(stderr, "session ended bar: %s\n", bar && bar->isOffered() ? "shown" : "missing");
                }
                const QList<QPair<const char *, QKeyCombination>> keys{
                    {"Ctrl+Alt+Return", Qt::ControlModifier | Qt::AltModifier | Qt::Key_Return},
                    {"Ctrl+Alt+keypad Enter", Qt::ControlModifier | Qt::AltModifier | Qt::KeypadModifier | Qt::Key_Enter},
                    {"Ctrl+Alt+F", Qt::ControlModifier | Qt::AltModifier | Qt::Key_F}};
                for (const auto &[name, key] : keys)
                    for (int time = 0; time < 2; ++time) {
                        // Where a real key press goes: the page, in its window.
                        page->window()->activateWindow();
                        page->setFocus();
                        QCoreApplication::processEvents();
                        QKeyEvent press(QEvent::KeyPress, key.key(), key.keyboardModifiers());
                        QCoreApplication::sendEvent(page, &press);
                        std::fprintf(stderr, "full screen key %s: %s\n", name,
                                     page->isFullScreenDesktop() ? "full screen" : "in its tab");
                    }
            });
        });
    }
    // OPSREMOTE_TEST_ENDED_TAB=picture: once the current tab's session is over
    // or could not connect (OPSREMOTE_TEST_OPEN), prints the status bar's text, the strip's message,
    // the terminal's last lines, how many lines left its top and whether the strip's buttons show their whole text;
    // pictures and closes the window.
    if (const auto picture = qEnvironmentVariable("OPSREMOTE_TEST_ENDED_TAB"); !picture.isEmpty()) {
        auto *poll = new QTimer(&window);
        poll->setInterval(300);
        QObject::connect(poll, &QTimer::timeout, &window, [&window, poll, picture] {
            if (!window.sessionEnded(nullptr))
                return;
            poll->stop();
            QTimer::singleShot(500, &window, [&window, picture] {
                const auto *status = window.findChild<StatusIndicator *>(QStringLiteral("connectionIndicator"));
                std::printf("ended tab: status %s\n", status ? qPrintable(status->stateText()) : "missing");
                for (auto *strip : window.findChildren<TabMessageStrip *>()) {
                    if (strip->isVisible() && !strip->text().isEmpty())
                        std::printf("ended tab: message %s\n", qPrintable(strip->text()));
                    for (auto *button : strip->findChildren<QAbstractButton *>())
                        if (button->isVisible() && !button->text().isEmpty())
                            std::printf("ended tab: button %s %s\n", qPrintable(button->text()),
                                        textDrawnWhole(button) ? "whole" : "CUT");
                }
                printTerminals(window, QStringLiteral("ended tab: says"));
                for (auto *page : window.findChildren<TerminalPage *>())
                    if (auto *terminal = page->findChild<QTermWidget *>(); terminal && page->isVisible())
                        std::printf("ended tab: lines gone from the top: %d.\n", terminal->historyLinesCount());
                std::fflush(stdout);
                window.grab().save(picture);
                window.close(); // as closed by hand, with the ended tab open
            });
        });
        poll->start();
    }
    // OPSREMOTE_TEST_RDP_PASTE=1: a remote desktop tab (to a server that
    // never answers) gets the clipboard events of a paste there: one paste
    // is cancelled here, another stopped by a clipboard of the server's own;
    // prints each transfer's state.
    if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_RDP_PASTE") > 0) {
        QTimer::singleShot(300, &window, [&window] {
            auto *page = new RdpPage(silentServer(&window));
            window.openTestTab(page, QStringLiteral("RDP test"));
            auto *session = page->findChild<RdpSession *>();
            auto *list = TransferList::instance();
            const auto report = [list](const char *step) {
                static const char *names[] = {"running", "done", "failed", "cancelled"};
                for (const auto &transfer : list->transfers())
                    std::fprintf(stderr, "test paste: %s: %s %s%s\n", step, qPrintable(transfer.name),
                                 names[int(transfer.state)], transfer.cancel ? " (can cancel)" : "");
            };
            QTimer::singleShot(500, page, [session] { emit session->localFilesProgress(100, 1000, QStringLiteral("first.iso")); });
            QTimer::singleShot(800, page, [report, list] {
                report("pasting");
                list->cancel(list->running().first().id);
                report("after cancel");
            });
            QTimer::singleShot(1100, page, [session] { emit session->localFilesProgress(200, 1000, QStringLiteral("second.iso")); });
            QTimer::singleShot(1400, page, [session] { emit session->localFilesWithdrawn(); });
            QTimer::singleShot(1700, page, [report] { report("after the server's own copy"); });
            // =2: a third paste that Windows stops asking for: failed after 30 s.
            if (qEnvironmentVariableIntValue("OPSREMOTE_TEST_RDP_PASTE") == 2) {
                QTimer::singleShot(2000, page, [session] { emit session->localFilesProgress(300, 1000, QStringLiteral("third.iso")); });
                for (int at : {5000, 7000, 15000, 25000, 31000})
                    QTimer::singleShot(at, page, [report, at] { report(qPrintable(QStringLiteral("at %1 s").arg(at / 1000))); });
                QTimer::singleShot(33000, page, [report] { report("32 s without requests"); });
            }
        });
    }
    // OPSREMOTE_TEST_SAVE_SESSIONS=1: prints and closes the message shown at
    // start, if any, then saves the session list as it is.
    if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_SAVE_SESSIONS")) {
        QTimer::singleShot(1500, &window, [&window] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                std::printf("message: %s\n", qPrintable(box->text().simplified()));
                std::fflush(stdout);
                box->accept();
            }
            QTimer::singleShot(200, &window, [&window] { window.saveSessionsForTest(); });
        });
    }
    // OPSREMOTE_TEST_EDIT_SESSIONS=name;name…: each saved session in turn is
    // selected, opened in Edit Saved Session and saved with nothing changed
    // ("edited NAME" printed); sessions.yaml must then be as it was.
    if (const auto names = qEnvironmentVariable("OPSREMOTE_TEST_EDIT_SESSIONS"); !names.isEmpty()) {
        // Each only after the one before is saved, however slow the program;
        // the main window closes after the last.
        auto *next = new QTimer(&window);
        next->setInterval(300);
        QObject::connect(next, &QTimer::timeout, &window, [&window, next, list = names.split(QLatin1Char(';'), Qt::SkipEmptyParts)]() mutable {
            if (QApplication::activeModalWidget())
                return;
            if (list.isEmpty()) {
                next->stop();
                window.close();
                return;
            }
            const auto name = list.takeFirst();
            auto *tree = window.findChild<QTreeWidget *>(QStringLiteral("sessionTree"));
            for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                if ((*it)->text(0).startsWith(name)) {
                    tree->setCurrentItem(*it);
                    break;
                }
            }
            // The window waits in its own loop; Save is pressed from there.
            auto *save = new QTimer(&window);
            save->setInterval(300);
            QObject::connect(save, &QTimer::timeout, &window, [save, name] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                auto *buttons = dialog ? dialog->findChild<QDialogButtonBox *>() : nullptr;
                auto *button = buttons ? buttons->button(QDialogButtonBox::Save) : nullptr;
                if (!button)
                    return;
                save->stop();
                save->deleteLater();
                button->click();
                std::printf("edited %s\n", qPrintable(name));
                std::fflush(stdout);
            });
            save->start();
            QMetaObject::invokeMethod(&window, "editSelectedSession");
        });
        next->start();
    }
    // OPSREMOTE_TEST_CONNECTION_INFO=picture ("-": none): once the current
    // tab's connection info is known (a local terminal is opened when
    // OPSREMOTE_TEST_OPEN is not set), prints it ("connection info: …",
    // "connection detail: label: value") and pictures its Connection Info
    // window. OPSREMOTE_TEST_CONNECTION_INFO_FULLSCREEN=picture: a remote
    // screen first goes full screen, its bar pictured and its lock printed.
    if (const auto picture = qEnvironmentVariable("OPSREMOTE_TEST_CONNECTION_INFO"); !picture.isEmpty()) {
        if (qEnvironmentVariable("OPSREMOTE_TEST_OPEN").isEmpty())
            QTimer::singleShot(400, &window, [&window] { window.openLocalTerminal(); });
        auto *poll = new QTimer(&window);
        poll->setInterval(300);
        QObject::connect(poll, &QTimer::timeout, &window, [&window, poll, picture] {
            const auto info = window.connectionInfoOf(nullptr);
            if (!info.isKnown())
                return;
            poll->stop();
            std::printf("connection info: %s\n", qPrintable(info.summary));
            for (const auto &[label, value] : info.details)
                std::printf("connection detail: %s: %s\n", qPrintable(label), qPrintable(value));
            std::fflush(stdout);
            const auto showWindow = [&window, picture] {
                if (picture == QStringLiteral("-"))
                    return;
                QTimer::singleShot(400, &window, [picture] {
                    if (auto *dialog = QApplication::activeModalWidget()) {
                        dialog->grab().save(picture);
                        std::printf("connection info pictured\n");
                        std::fflush(stdout);
                        dialog->close();
                    }
                });
                window.showConnectionInfo(nullptr);
            };
            const auto full = qEnvironmentVariable("OPSREMOTE_TEST_CONNECTION_INFO_FULLSCREEN");
            auto *screen = window.findChild<RemoteScreenPage *>();
            if (full.isEmpty() || !screen) {
                showWindow();
                return;
            }
            screen->setFullScreen(true);
            QTimer::singleShot(800, &window, [screen, full, showWindow] {
                if (auto *lock = screen->findChild<QPushButton *>(QStringLiteral("fullScreenLock")))
                    std::printf("full-screen lock: %s\n", lock->isVisible() ? qPrintable(lock->text()) : "hidden");
                screen->window()->grab().save(full);
                std::fflush(stdout);
                screen->setFullScreen(false);
                QTimer::singleShot(500, screen, showWindow);
            });
        });
        poll->start();
    }
    // OPSREMOTE_TEST_LOG_QUESTION=keep|all|later: what is asked when the session
    // logs are over their limit: printed, pictured
    // (OPSREMOTE_TEST_LOG_QUESTION_PICTURE), answered.
    if (const auto answer = qEnvironmentVariable("OPSREMOTE_TEST_LOG_QUESTION"); !answer.isEmpty()) {
        auto *poll = new QTimer(&window);
        QObject::connect(poll, &QTimer::timeout, &window, [&window, poll, answer] {
            auto *box = window.findChild<QMessageBox *>(QStringLiteral("sessionLogLimit"));
            if (!box || !box->isVisible())
                return;
            poll->stop();
            std::fprintf(stderr, "log question: %s\n", qPrintable(box->text()));
            if (const auto picture = qEnvironmentVariable("OPSREMOTE_TEST_LOG_QUESTION_PICTURE"); !picture.isEmpty())
                box->grab().save(picture);
            const QString start = answer == QStringLiteral("keep") ? QStringLiteral("Delete") : answer == QStringLiteral("all") ? QStringLiteral("Keep All") : QStringLiteral("Ask");
            for (auto *button : box->buttons())
                if (button->text().remove(QLatin1Char('&')).startsWith(start))
                    button->click();
        });
        poll->start(300);
    }
    // OPSREMOTE_TEST_SEE_THROUGH=folder: transparency, part by part (seethroughtest.h).
    if (const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_SEE_THROUGH"); !folder.isEmpty())
        QTimer::singleShot(1500, &window, [&window, folder] { SeeThroughTest::run(&window, folder); });
    // OPSREMOTE_TEST_THEMES=folder: every theme can be read (themetest.h).
    if (const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_THEMES"); !folder.isEmpty())
        QTimer::singleShot(500, &window, [folder] { ThemeTest::run(folder); });
    if (const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_USE_LOOKS"); !folder.isEmpty())
        QTimer::singleShot(1500, &window, [&window, folder] { ThemeTest::useLooks(&window, folder); });
    if (const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_CHANGE_LOOKS"); !folder.isEmpty())
        QTimer::singleShot(1500, &window, [&window, folder] { ThemeTest::changeLooks(&window, folder); });
    if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_LOOK_MENU"))
        QTimer::singleShot(1500, &window, [&window] { ThemeTest::listLooks(&window); });
    // OPSREMOTE_TEST_TABLES=what: uses the tables of a window (tabletest.h).
    if (const auto what = qEnvironmentVariable("OPSREMOTE_TEST_TABLES"); !what.isEmpty())
        QTimer::singleShot(500, &window, [&window, what] { TableTest::run(&window, what); });
    // OPSREMOTE_TEST_PASSWORDS=folder: uses the page of the passwords (passwordstest.h).
    if (const auto folder = qEnvironmentVariable("OPSREMOTE_TEST_PASSWORDS"); !folder.isEmpty())
        QTimer::singleShot(500, &window, [&window, folder] { PasswordsTest::run(&window, folder); });
    // OPSREMOTE_TEST_NETTOOLS=file: Network Tools runs the cases of this JSON
    // file and prints what they show (nettoolstest.h), then OpsRemote ends.
    // OPSREMOTE_TEST_NETTOOLS_SERVERS=ssh://…,ssh://…: opened first, for "from".
    if (const auto cases = qEnvironmentVariable("OPSREMOTE_TEST_NETTOOLS"); !cases.isEmpty()) {
        QTimer::singleShot(500, &window, [&window, cases] {
            for (const auto &target : qEnvironmentVariable("OPSREMOTE_TEST_NETTOOLS_SERVERS").split(QLatin1Char(','), Qt::SkipEmptyParts))
                window.openTarget(target);
            window.showNetworkTools();
            NetToolsTest::run(window.networkTools(), cases, [] { QCoreApplication::quit(); });
        });
    }
    // OPSREMOTE_TEST_TOOL=network|tunnels with OPSREMOTE_TEST_TOOL_PICTURE=file:
    // that tool window opens beside the main window and, after
    // OPSREMOTE_TEST_TOOL_MS (12 s), is pictured over it, as on a desktop.
    // OPSREMOTE_TEST_IPERF=host: Network Tools runs a bandwidth test
    // against host (iperf3 -s there) first; OPSREMOTE_TEST_SCAN=host,ports
    // (e.g. 127.0.0.1,9,22): a port scan. When pictured, prints the texts that
    // say what answers ("tool says: …").
    if (const auto tool = qEnvironmentVariable("OPSREMOTE_TEST_TOOL"); !tool.isEmpty()) {
        const auto picture = qEnvironmentVariable("OPSREMOTE_TEST_TOOL_PICTURE");
        QTimer::singleShot(1500, &window, [&window, tool] {
            if (tool == QStringLiteral("tunnels")) {
                window.showTunnels();
                // The first tunnel's checks, as with its button.
                for (auto *widget : QApplication::allWidgets())
                    if (widget->objectName() == QStringLiteral("tunnelChecks"))
                        qobject_cast<QPushButton *>(widget)->click();
            } else {
                window.showNetworkTools();
            }
            const auto run = [&window](const QString &id, const QList<QPair<QString, QString>> &fields) {
                window.networkTools()->showTool(id);
                for (const auto &[field, value] : fields)
                    NetToolsTest::setField(window.networkTools(), id, field, value);
                NetToolsTest::press(window.networkTools(), id, QStringLiteral("start"));
            };
            if (const auto scan = qEnvironmentVariable("OPSREMOTE_TEST_SCAN"); !scan.isEmpty())
                run(QStringLiteral("ports"), {{QStringLiteral("host"), scan.section(QLatin1Char(','), 0, 0)}, {QStringLiteral("ports"), scan.section(QLatin1Char(','), 1)}});
            if (const auto iperf = qEnvironmentVariable("OPSREMOTE_TEST_IPERF"); !iperf.isEmpty())
                run(QStringLiteral("bandwidth"), {{QStringLiteral("host"), iperf}});
        });
        const int at = qEnvironmentVariableIntValue("OPSREMOTE_TEST_TOOL_MS");
        QTimer::singleShot(at > 0 ? at : 12000, &window, [&window, tool, picture] {
            QWidget *top = nullptr;
            for (auto *widget : QApplication::topLevelWidgets())
                if (widget != &window && widget->isVisible() && widget->isWindow()
                    && (tool == QStringLiteral("tunnels") ? widget->windowTitle() == QStringLiteral("SSH Tunnels")
                                                          : qobject_cast<NetworkToolsWindow *>(widget) != nullptr))
                    top = widget;
            if (!top || picture.isEmpty())
                return;
            for (auto *label : top->findChildren<QLabel *>())
                if (label->isVisible() && (label->text().contains(QStringLiteral("answer")) || label->text().contains(QStringLiteral("scanned"))))
                    std::printf("tool says: %s\n", qPrintable(tunnelStatus(label)));
            const QPixmap back = window.grab();
            const QPixmap front = top->grab();
            const QPoint offset(back.width() / 5, back.height() / 7);
            QPixmap shot(qMax(back.width(), offset.x() + front.width() + 24),
                         qMax(back.height(), offset.y() + front.height() + 24));
            shot.fill(Qt::transparent);
            QPainter painter(&shot);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.drawPixmap(0, 0, back);
            // A soft shadow under the tool window.
            for (int step = 12; step > 0; --step) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(0, 0, 0, 6));
                painter.drawRoundedRect(QRect(offset + QPoint(step / 2, step), front.size()).adjusted(-step, -step, step, step), 10, 10);
            }
            painter.drawPixmap(offset, front);
            painter.end();
            shot.save(picture);
            std::printf("tool pictured\n");
            std::fflush(stdout);
        });
    }
    // OPSREMOTE_TEST_WATCH=folder[,seconds]: OpsRemote watches itself, for a
    // test that cannot see the screen: every few seconds (3) each visible
    // window, dialogs and macOS sheets included, is pictured into folder
    // (watch-<n>-<index>.png) and listed ("watch <n>: <class> '<title>'
    // modal|-"). Needs no screen-recording permission: Qt draws them itself.
    if (const auto spec = qEnvironmentVariable("OPSREMOTE_TEST_WATCH"); !spec.isEmpty()) {
        const QString folder = spec.section(QLatin1Char(','), 0, 0);
        const int seconds = spec.section(QLatin1Char(','), 1, 1).toInt();
        QDir().mkpath(folder);
        auto *watch = new QTimer(&window);
        watch->setInterval((seconds > 0 ? seconds : 3) * 1000);
        QObject::connect(watch, &QTimer::timeout, &window, [&window, folder, round = 0]() mutable {
            ++round;
            int index = 0;
            for (auto *widget : QApplication::topLevelWidgets()) {
                if (!widget->isVisible() || !widget->isWindow())
                    continue;
                ++index;
                const bool modal = widget->isModal() || widget == QApplication::activeModalWidget();
                std::printf("watch %d: %s '%s' %s\n", round, widget->metaObject()->className(),
                            qPrintable(widget->windowTitle()), modal ? "modal" : "-");
                if (auto *box = qobject_cast<QMessageBox *>(widget))
                    std::printf("watch %d:   text: %s\n", round, qPrintable(box->text()));
                widget->grab().save(QDir(folder).filePath(QStringLiteral("watch-%1-%2.png").arg(round).arg(index)));
            }
            // A terminal: its last two lines with text, so a test can see
            // that what the shell writes arrives in the tab.
            printTerminals(window, QStringLiteral("terminal %1").arg(round));
            // A remote desktop: is anything of it drawn on its page, or only
            // one colour? (Its picture alone was once overlooked.)
            for (auto *widget : QApplication::allWidgets()) {
                auto *page = qobject_cast<RemoteScreenPage *>(widget);
                if (!page || !page->isVisible())
                    continue;
                const QImage shown = page->grab().toImage().convertToFormat(QImage::Format_ARGB32);
                QSet<QRgb> colours;
                for (int y = 0; y < shown.height() && colours.size() < 2; y += 3)
                    for (int x = 0; x < shown.width() && colours.size() < 2; x += 3)
                        colours.insert(shown.pixel(x, y));
                // Qt copies an RGB32 image's fourth byte as it is: not 255, the
                // desktop is see-through where windows have transparency.
                const QImage frame = page->screenshot();
                bool opaque = true;
                for (int y = 0; frame.format() == QImage::Format_RGB32 && opaque && y < frame.height(); y += 7) {
                    const auto *line = reinterpret_cast<const QRgb *>(frame.constScanLine(y));
                    for (int x = 0; opaque && x < frame.width(); x += 7)
                        opaque = qAlpha(line[x]) == 255;
                }
                std::printf("remote desktop %d: %s\n", round,
                            !page->isConnected() ? "not connected" : !opaque ? "SEE-THROUGH"
                            : colours.size() > 1 ? "drawn" : "BLANK");
            }
            std::fflush(stdout);
        });
        watch->start();
    }
    // OPSREMOTE_TEST_PATH_PASTE=ms: after ms, the Files pane's path box gets
    // the focus and a Ctrl+V, as a user would paste; its text is printed at
    // once, after 1 s and after 3 s ("path box …: <text>").
    if (const int at = qEnvironmentVariableIntValue("OPSREMOTE_TEST_PATH_PASTE"); at > 0) {
        QTimer::singleShot(at, &window, [&window] {
            QLineEdit *path = nullptr;
            for (auto *edit : window.findChildren<QLineEdit *>(QStringLiteral("filesPath")))
                if (edit->isVisible())
                    path = edit;
            if (!path) {
                std::printf("path box: not visible\n");
                std::fflush(stdout);
                return;
            }
            // OPSREMOTE_TEST_PATH_PASTE_SELECT=1: first a word is selected in
            // the terminal and then the old path in the box, both with the
            // mouse; 4 s later the text of every field of the main window,
            // Preferences and the SSH session window is selected too. The
            // clipboard as it was before comes back at the end.
            if (qEnvironmentVariableIsSet("OPSREMOTE_TEST_PATH_PASTE_SELECT")) {
                auto *kept = new QMimeData;
                if (const auto *now = QApplication::clipboard()->mimeData())
                    for (const auto &format : now->formats())
                        kept->setData(format, now->data(format));
                selectWordAndPath(window, path);
                QTimer::singleShot(4000, &window, [&window, path, kept] {
                    selectionReport += QStringLiteral(", pasted %1").arg(path->text());
                    window.showPreferences(QStringLiteral("mouse"));
                    QTimer::singleShot(700, &window, [&window] {
                        // Its window is modal: this timer runs inside it.
                        QTimer::singleShot(1000, &window, [] {
                            selectInEveryField();
                            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                                dialog->reject();
                        });
                        QMetaObject::invokeMethod(&window, "createSessionOver", Q_ARG(QWidget *, &window),
                                                  Q_ARG(QString, QStringLiteral("SSH")));
                    });
                    QTimer::singleShot(3500, &window, [kept] {
                        QApplication::clipboard()->setMimeData(kept);
                        std::printf("select check: %s\n", qPrintable(selectionReport));
                        std::fflush(stdout);
                    });
                });
            }
            std::printf("path box before: %s (clipboard: %s)\n", qPrintable(path->text()),
                        qPrintable(QApplication::clipboard()->text()));
            // OPSREMOTE_TEST_PATH_PASTE_HOW=menu: a right-click on the box and
            // Paste in the menu that opens (as the user does); otherwise Ctrl+V
            // through the application's key handling (shortcuts included).
            if (qEnvironmentVariable("OPSREMOTE_TEST_PATH_PASTE_HOW") == QStringLiteral("menu")) {
                QTimer::singleShot(600, path, [path] {
                    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                    if (!menu) {
                        std::printf("path box: no menu opened\n");
                        std::fflush(stdout);
                        return;
                    }
                    QStringList names;
                    QAction *paste = nullptr;
                    for (auto *action : menu->actions()) {
                        names.append(action->text() + (action->isEnabled() ? QString() : QStringLiteral(" (off)")));
                        if (action->text().remove(QLatin1Char('&')).startsWith(QStringLiteral("Paste")))
                            paste = action;
                    }
                    std::printf("path box menu: %s\n", qPrintable(names.join(QStringLiteral(" | "))));
                    if (paste)
                        paste->trigger();
                    menu->close();
                    std::printf("path box after paste: %s\n", qPrintable(path->text()));
                    std::fflush(stdout);
                });
                const QPoint inside(path->width() / 2, path->height() / 2);
                QMouseEvent press(QEvent::MouseButtonPress, inside, path->mapToGlobal(inside), Qt::RightButton,
                                  Qt::RightButton, Qt::NoModifier);
                QApplication::sendEvent(path, &press);
                QMouseEvent release(QEvent::MouseButtonRelease, inside, path->mapToGlobal(inside), Qt::RightButton,
                                    Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(path, &release);
                QContextMenuEvent context(QContextMenuEvent::Mouse, inside, path->mapToGlobal(inside));
                QApplication::sendEvent(path, &context);
            } else {
                path->setFocus();
                QKeyEvent press(QEvent::KeyPress, Qt::Key_V, Qt::ControlModifier);
                QKeyEvent release(QEvent::KeyRelease, Qt::Key_V, Qt::ControlModifier);
                QWidget *target = QApplication::focusWidget() ? QApplication::focusWidget() : path;
                QApplication::sendEvent(target, &press);
                QApplication::sendEvent(target, &release);
                std::printf("path box after paste: %s\n", qPrintable(path->text()));
                std::fflush(stdout);
            }
            for (int later : {1000, 3000})
                QTimer::singleShot(later, path, [path, later] {
                    std::printf("path box after %d ms: %s (focus %d)\n", later, qPrintable(path->text()), path->hasFocus());
                    std::fflush(stdout);
                });
        });
    }
    // OPSREMOTE_TEST_MENU_PICTURE=file: after OPSREMOTE_TEST_MENU_MS (8 s),
    // the first terminal's right-click menu opens with "Connection Info…"
    // highlighted, and the window with the menu over it is pictured.
    if (const auto picture = qEnvironmentVariable("OPSREMOTE_TEST_MENU_PICTURE"); !picture.isEmpty()) {
        const int at = qEnvironmentVariableIntValue("OPSREMOTE_TEST_MENU_MS");
        QTimer::singleShot(at > 0 ? at : 8000, &window, [&window, picture] {
            auto *terminal = window.findChild<QTermWidget *>();
            if (!terminal)
                return;
            QTimer::singleShot(500, &window, [&window, picture] {
                auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                if (!menu)
                    return;
                for (auto *action : menu->actions())
                    if (action->text().startsWith(QStringLiteral("Connection Info")))
                        menu->setActiveAction(action);
                QTimer::singleShot(200, menu, [&window, menu, picture] {
                    QPixmap shot = window.grab();
                    QPainter painter(&shot);
                    painter.drawPixmap(window.mapFromGlobal(menu->pos()), menu->grab());
                    painter.end();
                    shot.save(picture);
                    std::printf("menu pictured\n");
                    std::fflush(stdout);
                    menu->close();
                });
            });
            // Near the top, so the whole menu fits in the window.
            emit terminal->customContextMenuRequested(QPoint(terminal->width() / 3, terminal->height() / 10));
        });
    }
    // OPSREMOTE_TEST_CLOSE_MS=ms (automated tests): closes the window after
    // ms, like the user would.
    if (const int closeAfter = qEnvironmentVariableIntValue("OPSREMOTE_TEST_CLOSE_MS");
        closeAfter > 0)
        // Not before the picture asked for is there (a slow start on Windows,
        // 2026-12-28), nor later than the scenario's limit.
        QTimer::singleShot(closeAfter, &window, [&window] {
            auto *waiting = new QTimer(&window);
            const auto file = qEnvironmentVariable("OPSREMOTE_TEST_SCREENSHOT");
            QObject::connect(waiting, &QTimer::timeout, &window, [&window, waiting, file, tries = 0]() mutable {
                if (!file.isEmpty() && qEnvironmentVariableIsSet("OPSREMOTE_TEST_PREFERENCES") && !qApp->property("opsremoteTestPictured").toBool() && ++tries < 100)
                    return;
                waiting->stop();
                window.close();
            });
            waiting->start(200);
        });
}
