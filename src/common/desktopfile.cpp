// SPDX-License-Identifier: GPL-2.0-or-later
#include "desktopfile.h"

#include <QFile>
#include <QLocale>
#include <QStandardPaths>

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

// First come the escapes that every value can have, and then those of a command line. Wine writes C:\\\\windows for C:\windows.
QStringList splitCommand(const QString &exec)
{
    QString line;
    for (qsizetype i = 0; i < exec.size(); ++i) {
        static const QString from = QStringLiteral("sntr\\"), to = QStringLiteral(" \n\t\r\\");
        const qsizetype known = exec[i] == u'\\' && i + 1 < exec.size() ? from.indexOf(exec[i + 1]) : -1;
        line += known < 0 ? exec[i] : to[known];
        i += known >= 0;
    }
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

QString text(const Group &g, const QString &key)
{
    static const QString full = QLocale().name(), lang = full.section(u'_', 0, 0);
    for (const QString &l : {full, lang})
        if (auto it = g.constFind(key + u'[' + l + u']'); it != g.constEnd())
            return *it;
    QString v = g.value(key);
    return v.replace(QStringLiteral("\\s"), QStringLiteral(" "));
}

QStringList list(const QString &value) { return value.split(u';', Qt::SkipEmptyParts); }
bool yes(const Group &g, const QString &key) { return g.value(key).compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0; }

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
