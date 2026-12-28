// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "filedialogs.h"

#include <QAbstractFileIconProvider>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

namespace FileDialogs {

namespace {

// The Type column by the name only, never by reading the file.
class QuickTypes final : public QAbstractFileIconProvider
{
public:
    QString type(const QFileInfo &info) const override
    {
        if (info.isDir())
            return QStringLiteral("Folder");
        if (!info.suffix().isEmpty())
            return QStringLiteral("%1 file").arg(info.suffix().toUpper());
        return info.isExecutable() ? QStringLiteral("Program") : QStringLiteral("File");
    }
};

// Where the last file was chosen or saved, until OpsRemote closes.
QString lastFolder;

QString startFolder(QStandardPaths::StandardLocation otherwise)
{
    if (!lastFolder.isEmpty() && QFileInfo(lastFolder).isDir())
        return lastFolder;
    const QString place = QStandardPaths::writableLocation(otherwise);
    return QFileInfo(place).isDir() ? place : QDir::homePath();
}

// Qt's own window for folders is the one for files with an empty field and a
// list of file types: here only a folder can be meant. Nothing of this is
// there in a window of the system.
void askForFolder(QFileDialog *dialog)
{
    dialog->setLabelText(QFileDialog::FileName, QStringLiteral("Folder:"));
    dialog->setLabelText(QFileDialog::Accept, QStringLiteral("Choose Folder"));
    for (const char *name : {"fileTypeLabel", "fileTypeCombo"})
        if (auto *part = dialog->findChild<QWidget *>(QLatin1StringView(name)))
            part->hide();
    auto *edit = dialog->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
    if (!edit)
        return;
    const auto fill = [edit, dialog] { edit->setText(QDir::toNativeSeparators(dialog->directory().absolutePath())); };
    QObject::connect(dialog, &QFileDialog::directoryEntered, edit, fill, Qt::QueuedConnection); // Qt empties it first
    fill();
}

QStringList run(QWidget *parent, const QString &caption, const QString &folder, const QString &filter,
                QFileDialog::FileMode mode, QFileDialog::AcceptMode accept)
{
    QFileDialog dialog(parent, caption, folder, filter);
    dialog.setFileMode(mode);
    dialog.setAcceptMode(accept);
    if (mode == QFileDialog::Directory)
        dialog.setOption(QFileDialog::ShowDirsOnly);
    useQuickTypes(&dialog);
    // A file name given with the folder is selected, as the static
    // functions do.
    if (mode != QFileDialog::Directory && !folder.isEmpty() && !QFileInfo(folder).isDir())
        dialog.selectFile(folder);
    if (mode == QFileDialog::Directory)
        askForFolder(&dialog);
    if (accept == QFileDialog::AcceptSave) {
        dialog.setDefaultSuffix(QFileInfo(folder).suffix());
        // Typing replaces the name and leaves the ending.
        if (auto *edit = dialog.findChild<QLineEdit *>(QStringLiteral("fileNameEdit")))
            QTimer::singleShot(0, edit, [edit] {
                edit->setFocus();
                edit->setSelection(0, int(QFileInfo(edit->text()).completeBaseName().size()));
            });
    }
    if (dialog.exec() != QDialog::Accepted)
        return {};
    const QStringList chosen = dialog.selectedFiles();
    if (mode != QFileDialog::Directory && !chosen.isEmpty())
        lastFolder = QFileInfo(chosen.constFirst()).absolutePath();
    return chosen;
}

} // namespace

void useQuickTypes(QFileDialog *dialog)
{
    static QuickTypes types;
    dialog->setIconProvider(&types);
}

QString openFileName(QWidget *parent, const QString &caption, const QString &folder, const QString &filter)
{
    return run(parent, caption, folder.isEmpty() ? startFolder(QStandardPaths::HomeLocation) : folder, filter, QFileDialog::ExistingFile, QFileDialog::AcceptOpen).value(0);
}

QStringList openFileNames(QWidget *parent, const QString &caption, const QString &folder, const QString &filter)
{
    return run(parent, caption, folder.isEmpty() ? startFolder(QStandardPaths::HomeLocation) : folder, filter, QFileDialog::ExistingFiles, QFileDialog::AcceptOpen);
}

QString saveFileName(QWidget *parent, const QString &caption, const QString &name, const QString &filter)
{
    const QString path = QFileInfo(name).isAbsolute() ? name : QDir(startFolder(QStandardPaths::DocumentsLocation)).filePath(name);
    return run(parent, caption, path, filter, QFileDialog::AnyFile, QFileDialog::AcceptSave).value(0);
}

QString proposedName(const QStringList &parts, const QString &ending)
{
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|\\s\\x00-\\x1f]+"));
    static const QRegularExpression edges(QStringLiteral("^[-.]+|[-.]+$"));
    QStringList good;
    for (QString part : parts) {
        part = part.replace(bad, QStringLiteral("-")).left(60).remove(edges);
        if (!part.isEmpty())
            good << part;
    }
    good << QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
    return good.join(QLatin1Char('_')) + QLatin1Char('.') + ending;
}

QString existingDirectory(QWidget *parent, const QString &caption, const QString &folder)
{
    return run(parent, caption, QFileInfo(folder).isDir() ? folder : QDir::homePath(), QString(), QFileDialog::Directory, QFileDialog::AcceptOpen).value(0);
}

} // namespace FileDialogs
