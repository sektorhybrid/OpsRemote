// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// What servers write about their files, read line by line. Apart from the
// connections, so made-up lines can be tried on it (tests/messagestest.cpp, the
// fuzzer).

#include "remotefiles.h"

#include <QRegularExpression>
#include <QTimeZone>

#include <algorithm>

namespace {

bool isDigits(QStringView text)
{
    return !text.isEmpty()
        && std::all_of(text.begin(), text.end(), [](QChar c) { return c.isDigit(); });
}

int monthNumber(QStringView text)
{
    static const char *const months[] = {"jan", "feb", "mar", "apr", "may", "jun",
                                         "jul", "aug", "sep", "oct", "nov", "dec"};
    for (int index = 0; index < 12; ++index) {
        if (text.compare(QLatin1String(months[index]), Qt::CaseInsensitive) == 0)
            return index + 1;
    }
    return 0;
}

}

namespace RemotePaths {

quint32 modeFromString(const QString &text)
{
    if (text.size() < 10)
        return 0;
    quint32 mode = 0;
    switch (text.at(0).toLatin1()) {
    case 'd': mode = 0040000; break;
    case 'l': mode = 0120000; break;
    case '-': mode = 0100000; break;
    default: break;
    }
    static constexpr quint32 bits[9] = {0400, 0200, 0100, 040, 020, 010, 04, 02, 01};
    for (int index = 0; index < 9; ++index) {
        const QChar c = text.at(index + 1);
        if (c != QLatin1Char('-') && c != QLatin1Char('S') && c != QLatin1Char('T'))
            mode |= bits[index];
        // setuid, setgid, sticky
        if (index == 2 && (c == QLatin1Char('s') || c == QLatin1Char('S')))
            mode |= 04000;
        if (index == 5 && (c == QLatin1Char('s') || c == QLatin1Char('S')))
            mode |= 02000;
        if (index == 8 && (c == QLatin1Char('t') || c == QLatin1Char('T')))
            mode |= 01000;
    }
    return mode;
}

bool parseLsLine(const QString &line, SftpEntry *entry)
{
    // Fields and where each starts, so the name keeps its own spaces.
    QList<QStringView> fields;
    QList<qsizetype> starts;
    const QStringView text(line);
    for (qsizetype index = 0; index < text.size() && fields.size() < 9;) {
        while (index < text.size() && text[index] == QLatin1Char(' '))
            ++index;
        if (index >= text.size())
            break;
        const qsizetype start = index;
        while (index < text.size() && text[index] != QLatin1Char(' '))
            ++index;
        fields.append(text.mid(start, index - start));
        starts.append(start);
    }
    if (fields.size() < 6 || fields[0].size() < 10
        || !QStringLiteral("-dlcbps").contains(fields[0][0]))
        return false;

    qsizetype nameStart = -1;
    QDateTime modified;
    quint64 size = 0;
    if (fields.size() >= 7 && isDigits(fields[4]) && isDigits(fields[5])) {
        // perms links owner group size seconds name (--time-style=+%s)
        size = fields[4].toULongLong();
        modified = QDateTime::fromSecsSinceEpoch(fields[5].toLongLong());
        nameStart = starts[5] + fields[5].size() + 1;
    } else {
        // perms links owner [group] size month day time-or-year name
        int month = 0;
        qsizetype at = 3;
        for (; at + 2 < fields.size(); ++at) {
            month = monthNumber(fields[at]);
            if (month && isDigits(fields[at + 1]))
                break;
        }
        if (!month || at + 2 >= fields.size())
            return false;
        size = fields[at - 1].toULongLong();
        const int day = fields[at + 1].toInt();
        const QStringView clock = fields[at + 2];
        const QDate today = QDate::currentDate();
        if (clock.contains(QLatin1Char(':'))) {
            // Within the last six months: this year, or last year if that
            // would be in the future.
            QDate date(today.year(), month, day);
            if (date > today.addDays(1))
                date = QDate(today.year() - 1, month, day);
            const QTime time = QTime::fromString(clock.toString(), QStringLiteral("H:mm"));
            modified = QDateTime(date, time.isValid() ? time : QTime(0, 0));
        } else {
            modified = QDateTime(QDate(clock.toInt(), month, day), QTime(0, 0));
        }
        nameStart = starts[at + 2] + clock.size() + 1;
    }
    if (nameStart <= 0 || nameStart >= line.size())
        return false;
    QString name = line.mid(nameStart);
    const QChar type = fields[0][0];
    if (type == QLatin1Char('l')) {
        const int arrow = name.indexOf(QStringLiteral(" -> "));
        if (arrow > 0)
            name.truncate(arrow);
    }
    entry->name = name;
    entry->isDirectory = type == QLatin1Char('d');
    entry->isSymlink = type == QLatin1Char('l');
    entry->isOther = !entry->isDirectory && !entry->isSymlink && type != QLatin1Char('-');
    entry->size = size;
    entry->modified = modified;
    entry->permissions = modeFromString(fields[0].toString());
    return true;
}

QDateTime parseFtpTime(QString text)
{
    // YYYYMMDDHHMMSS[.sss], UTC
    text = text.trimmed().section(QLatin1Char('.'), 0, 0);
    auto time = QDateTime::fromString(text, QStringLiteral("yyyyMMddHHmmss"));
    if (!time.isValid())
        return {};
    time.setTimeZone(QTimeZone::UTC);
    return time;
}

// One MLSD/MLST line: "fact=value;fact=value; name".
bool parseMlsdLine(const QString &line, SftpEntry *entry)
{
    const int space = line.indexOf(QLatin1Char(' '));
    if (space < 0)
        return false;
    entry->name = line.mid(space + 1);
    QString type;
    for (const auto &fact : line.left(space).split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QString name = fact.section(QLatin1Char('='), 0, 0).toLower();
        const QString value = fact.section(QLatin1Char('='), 1);
        if (name == QStringLiteral("type"))
            type = value.toLower();
        else if (name == QStringLiteral("size") || name == QStringLiteral("sizd"))
            entry->size = value.toULongLong();
        else if (name == QStringLiteral("modify"))
            entry->modified = parseFtpTime(value);
        else if (name == QStringLiteral("unix.mode"))
            entry->permissions = value.toUInt(nullptr, 8);
    }
    if (type == QStringLiteral("cdir") || type == QStringLiteral("pdir"))
        return false;
    entry->isDirectory = type == QStringLiteral("dir");
    entry->isSymlink = type.startsWith(QStringLiteral("os.unix=slink"))
        || type.startsWith(QStringLiteral("os.unix=symlink"));
    entry->isOther = !entry->isDirectory && !entry->isSymlink && type != QStringLiteral("file");
    return !entry->name.isEmpty();
}

// Windows (IIS) style: "01-15-24  03:45PM  <DIR>  name" or "... 1234 name".
bool parseDosLine(const QString &line, SftpEntry *entry)
{
    static const QRegularExpression pattern(QStringLiteral(
        "^(\\d{2})-(\\d{2})-(\\d{2,4})\\s+(\\d{1,2}):(\\d{2})(AM|PM)?\\s+(<DIR>|\\d+)\\s+(.+)$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = pattern.match(line);
    if (!match.hasMatch())
        return false;
    int year = match.captured(3).toInt();
    if (year < 100)
        year += year < 70 ? 2000 : 1900;
    int hour = match.captured(4).toInt();
    const QString half = match.captured(6).toUpper();
    if (half == QStringLiteral("PM") && hour < 12)
        hour += 12;
    if (half == QStringLiteral("AM") && hour == 12)
        hour = 0;
    entry->modified = QDateTime(QDate(year, match.captured(1).toInt(), match.captured(2).toInt()),
                                QTime(hour, match.captured(5).toInt()));
    entry->isDirectory = match.captured(7).compare(QStringLiteral("<DIR>"), Qt::CaseInsensitive) == 0;
    entry->size = entry->isDirectory ? 0 : match.captured(7).toULongLong();
    entry->name = match.captured(8);
    return true;
}

}
