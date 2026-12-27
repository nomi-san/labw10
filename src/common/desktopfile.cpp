// SPDX-License-Identifier: GPL-2.0-or-later
#include "desktopfile.h"

#include <QFile>
#include <QLocale>
#include <QStandardPaths>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace DesktopFile {

QHash<QString, Group> read(const QString &file)
{
    QHash<QString, Group> groups;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return groups;
    Group *g = nullptr;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(u'#'))
            continue;
        if (line.startsWith(u'[') && line.endsWith(u']')) {
            g = &groups[line.mid(1, line.size() - 2)];
        } else if (const qsizetype eq = line.indexOf(u'='); eq > 0 && g) {
            g->insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
        }
    }
    return groups;
}

// The escapes that every value can have
QString unescaped(const QString &value)
{
    QString text;
    for (qsizetype i = 0; i < value.size(); ++i) {
        static const QString from = QStringLiteral("sntr\\"), to = QStringLiteral(" \n\t\r\\");
        const qsizetype known = value[i] == u'\\' && i + 1 < value.size() ? from.indexOf(value[i + 1]) : -1;
        text += known < 0 ? value[i] : to[known];
        i += known >= 0;
    }
    return text;
}

// Command lines have more of them. Wine writes C:\\\\windows for C:\windows.
QStringList splitCommand(const QString &exec)
{
    const QString line = unescaped(exec);
    QStringList parts;
    QString part;
    QChar quote;
    bool any = false; // an empty part in quotes counts
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line[i], next = i + 1 < line.size() ? line[i + 1] : QChar();
        if (c == u'\\' && !next.isNull() && (quote.isNull() || (quote == u'"' && QStringView(u"\"`$\\").contains(next)))) {
            part += next;
            any = true;
            ++i;
        } else if (!quote.isNull()) {
            c == quote ? quote = QChar() : part += c;
        } else if (c == u'"' || c == u'\'') {
            quote = c;
            any = true;
        } else if (!c.isSpace()) {
            part += c;
            any = true;
        } else if (std::exchange(any, false)) {
            parts << std::exchange(part, {});
        }
    }
    if (any)
        parts << part;
    return parts;
}

QString escaped(const QString &text) { return QString(text).replace(u'\\', QStringLiteral("\\\\")).replace(u'\n', QStringLiteral("\\n")).replace(u'\t', QStringLiteral("\\t")).replace(u'\r', QStringLiteral("\\r")); }

QString joinCommand(const QStringList &parts)
{
    QStringList all;
    for (QString part : parts) {
        part.replace(u'%', QStringLiteral("%%"));
        const bool plain = !part.isEmpty() && std::none_of(part.cbegin(), part.cend(), [](QChar c) { return c.isSpace() || QStringView(u"\"'\\<>~|&;$*?#()`").contains(c); });
        if (!plain) {
            for (const QChar c : QStringLiteral("\\\"`$")) // the backslash first
                part.replace(c, u'\\' + QString(c));
            part = u'"' + part + u'"';
        }
        all << part;
    }
    return escaped(all.join(u' '));
}

QString text(const Group &g, const QString &key)
{
    static const QString full = QLocale().name(), lang = full.section(u'_', 0, 0);
    for (const QString &l : {full, lang})
        if (auto it = g.constFind(key + u'[' + l + u']'); it != g.constEnd())
            return unescaped(*it);
    return unescaped(g.value(key));
}

QStringList list(const QString &value) { return value.split(u';', Qt::SkipEmptyParts); }
bool yes(const Group &g, const QString &key) { return g.value(key).compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0; }

int setName(const QByteArray &file, const QString &name) { return change(file, {{QStringLiteral("Name"), escaped(name)}}); }

int change(const QByteArray &file, const QList<std::pair<QString, QString>> &values)
{
    QFile f(QFile::decodeName(file));
    if (!f.open(QIODevice::ReadOnly))
        return EACCES;
    QByteArrayList lines = f.readAll().split('\n');
    qsizetype start = -1, end = -1; // of the part that counts
    for (qsizetype i = 0; i < lines.size() && end < 0; ++i) {
        const QByteArray l = lines[i].trimmed();
        if (start < 0 && l == "[Desktop Entry]")
            start = i;
        else if (start >= 0 && l.startsWith('['))
            end = i;
    }
    if (start < 0)
        return EINVAL;
    if (end < 0)
        end = lines.size();
    for (const auto &[key, value] : values) {
        const QByteArray name = key.toUtf8(), wanted = name + '=' + value.toUtf8();
        qsizetype at = -1;
        for (qsizetype i = start + 1; i < end; ++i) {
            const QByteArray l = lines[i].trimmed();
            if (!l.startsWith(name) || !(l.mid(name.size()).trimmed().startsWith('=') || l.mid(name.size()).startsWith('['))) // [ is for one language
                continue;
            if (at < 0 && !value.isEmpty() && !l.mid(name.size()).startsWith('[')) {
                lines[at = i] = wanted;
            } else {
                lines.removeAt(i--);
                --end;
            }
        }
        if (at < 0 && !value.isEmpty()) {
            for (at = end; at > start + 1 && lines[at - 1].trimmed().isEmpty();)
                --at;
            lines.insert(at, wanted);
            ++end;
        }
    }
    // A new file takes its place. So a link to a file of the system becomes a file of the user, and a full disk does no harm.
    QByteArray fresh = file.left(file.lastIndexOf('/') + 1) + ".labw10-XXXXXX";
    const int to = mkostemp(fresh.data(), O_CLOEXEC);
    if (to < 0)
        return errno;
    const QByteArray text = lines.join('\n');
    struct stat s;
    fchmod(to, fstat(f.handle(), &s) ? 0644 : s.st_mode & 0777);
    int error = write(to, text.constData(), text.size()) == text.size() ? 0 : errno ? errno : ENOSPC;
    if (close(to) && !error)
        error = errno;
    if (!error && rename(fresh.constData(), file.constData()))
        error = errno;
    if (error)
        unlink(fresh.constData());
    return error;
}

bool isUsable(const Group &g)
{
    const QString tryExec = g.value(QStringLiteral("TryExec"));
    return !yes(g, QStringLiteral("Hidden")) && (tryExec.isEmpty() || !QStandardPaths::findExecutable(tryExec).isEmpty());
}

bool isForUs(const Group &g)
{
    static const QStringList desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(u':');
    const auto intersects = [](const QStringList &l) { return std::any_of(l.begin(), l.end(), [](const QString &s) { return desktops.contains(s); }); };
    const QStringList only = list(g.value(QStringLiteral("OnlyShowIn")));
    return (only.isEmpty() || intersects(only)) && !intersects(list(g.value(QStringLiteral("NotShowIn")))) && isUsable(g);
}

} // namespace DesktopFile
