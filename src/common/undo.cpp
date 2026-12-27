// SPDX-License-Identifier: GPL-2.0-or-later
#include "undo.h"

#include <QDateTime>
#include <QDir>
#include <QSaveFile>
#include <QStandardPaths>
#include <sys/stat.h>

namespace Undo {

// One file for each thing, with the time and the kind as its name. The newest one is taken back first.
static QDir folder()
{
    const QDir d(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/labw10/undo"));
    d.mkpath(QStringLiteral("."));
    return d;
}
static QStringList all(const QDir &d) { return d.entryList({QStringLiteral("*-?")}, QDir::Files, QDir::Name); }

void add(Kind kind, const QList<Step> &steps)
{
    if (steps.isEmpty())
        return;
    const QDir d = folder();
    const QStringList before = all(d);
    for (const QString &old : before.mid(0, qMax(qsizetype(0), before.size() - 50)))
        QFile::remove(d.filePath(old));
    QSaveFile f(d.filePath(QStringLiteral("%1-%2").arg(qMax(QDateTime::currentMSecsSinceEpoch(), before.isEmpty() ? 0 : before.last().section(u'-', 0, 0).toLongLong() + 1)).arg(int(kind))));
    if (!f.open(QIODevice::WriteOnly))
        return;
    for (const Step &s : steps)
        f.write(s.from.toPercentEncoding("/") + ' ' + s.to.toPercentEncoding("/") + '\n');
    f.commit();
}

// What is no longer there cannot be taken back, for example after the Recycle Bin was emptied.
static QList<Step> read(const QString &file)
{
    QFile f(file);
    QList<Step> steps;
    if (!f.open(QIODevice::ReadOnly))
        return steps;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const qsizetype gap = line.indexOf(' ');
        const Step step{QByteArray::fromPercentEncoding(line.left(gap)), QByteArray::fromPercentEncoding(line.mid(gap + 1))};
        if (struct stat s; gap >= 0 && !lstat(step.to.constData(), &s))
            steps << step;
    }
    return steps;
}

static std::optional<std::pair<Kind, QList<Step>>> newest(bool take)
{
    const QDir d = folder();
    const QStringList files = all(d);
    for (auto f = files.crbegin(); f != files.crend(); ++f)
        if (const QList<Step> steps = read(d.filePath(*f)); !steps.isEmpty()) {
            if (take)
                QFile::remove(d.filePath(*f));
            return std::pair(Kind(qBound(0, f->section(u'-', 1).toInt(), int(Bin))), steps);
        }
    return {};
}

std::optional<Kind> last()
{
    const auto n = newest(false);
    return n ? std::optional(n->first) : std::nullopt;
}

std::optional<std::pair<Kind, QList<Step>>> take() { return newest(true); }

} // namespace Undo
