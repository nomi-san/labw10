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

bool isForUs(const Group &g)
{
    static const QStringList desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(u':');
    const auto intersects = [](const QStringList &l) { return std::any_of(l.begin(), l.end(), [](const QString &s) { return desktops.contains(s); }); };
    const QStringList only = list(g.value(QStringLiteral("OnlyShowIn")));
    const QString tryExec = g.value(QStringLiteral("TryExec"));
    return (only.isEmpty() || intersects(only)) && !intersects(list(g.value(QStringLiteral("NotShowIn")))) && (tryExec.isEmpty() || !QStandardPaths::findExecutable(tryExec).isEmpty());
}

} // namespace DesktopFile
