// SPDX-License-Identifier: GPL-2.0-or-later
#include "mimeapps.h"
#include "apps.h"
#include "desktopfile.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

namespace MimeApps {

using DesktopFile::Group;
static const auto ending = QStringLiteral(".desktop"), chosen = QStringLiteral("Default Applications"), added = QStringLiteral("Added Associations"),
                  removed = QStringLiteral("Removed Associations");

// The type with its other names, and then the more general ones, each with a number that grows with the distance
static QList<std::pair<QString, int>> kinds(const QString &type)
{
    QList<std::pair<QString, int>> all{{type, 0}};
    const auto add = [&all](const QMimeType &t, int far) {
        for (const QString &name : QStringList{t.name()} + t.aliases())
            if (std::none_of(all.cbegin(), all.cend(), [&name](const auto &a) { return a.first == name; }))
                all.append({name, far});
    };
    const QMimeDatabase types;
    const QMimeType own = types.mimeTypeForName(type);
    if (!own.isValid())
        return all;
    add(own, 0);
    int far = 0;
    for (const QString &general : own.allAncestors())
        if (general != u"application/octet-stream") // that is every file
            add(types.mimeTypeForName(general), ++far);
    if (std::any_of(all.cbegin(), all.cend(), [](const auto &a) { return a.first.startsWith(u"text/"); })) // Not every version says so itself.
        add(types.mimeTypeForName(QStringLiteral("text/plain")), ++far);
    return all;
}

namespace {
// One folder where the choices are written down, or programs describe themselves
struct Place {
    QList<QHash<QString, Group>> lists; // the most important one first
    QHash<QString, QStringList> offers; // by type: what the programs there can open
};
} // namespace

// What the programs in a folder can open. The system keeps a list of that. If it is missing or too old, the programs themselves say it.
static QHash<QString, QStringList> offers(const QString &folder, const QList<std::pair<QString, int>> &types)
{
    QHash<QString, QStringList> found;
    QFile list(folder + QStringLiteral("/mimeinfo.cache"));
    if (list.open(QIODevice::ReadOnly) && QFileInfo(folder).lastModified() <= QFileInfo(list).lastModified().addSecs(2)) {
        const QByteArray text = '\n' + list.readAll();
        for (const auto &[type, far] : types) {
            const QByteArray start = '\n' + type.toUtf8() + '=';
            if (const qsizetype at = text.indexOf(start); at >= 0)
                found[type] = DesktopFile::list(QString::fromUtf8(text.mid(at + start.size(), text.indexOf('\n', at + 1) - at - start.size())));
        }
        return found;
    }
    for (const QString &file : QDir(folder).entryList({u'*' + ending}, QDir::Files, QDir::Name)) {
        const QStringList opens = DesktopFile::list(DesktopFile::read(folder + u'/' + file).value(QStringLiteral("Desktop Entry")).value(QStringLiteral("MimeType")));
        for (const auto &[type, far] : types)
            if (opens.contains(type))
                found[type] << file;
    }
    return found;
}

static QList<Place> places(const QList<std::pair<QString, int>> &types)
{
    QList<Place> all;
    const auto add = [&all](const QString &folder) -> Place & {
        Place p;
        QStringList names = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower().split(u':', Qt::SkipEmptyParts);
        for (QString &n : names)
            n += u'-';
        for (const QString &n : names << QString())
            if (auto groups = DesktopFile::read(folder + u'/' + n + QStringLiteral("mimeapps.list")); !groups.isEmpty())
                p.lists << groups;
        all << p;
        return all.last();
    };
    for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation))
        add(d);
    for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation))
        add(d).offers = offers(d, types);
    return all;
}

static const App *program(const QString &file)
{
    const App *a = file.endsWith(ending) ? Apps::instance()->byId(file.chopped(ending.size())) : nullptr;
    const QString starts = a && a->usable ? DesktopFile::splitCommand(a->exec).value(0) : QString();
    return starts.isEmpty() || QStandardPaths::findExecutable(starts).isEmpty() ? nullptr : a;
}

// In the order of the rules: what the user has added, then what the programs say, each time from the most important folder to the least
static QStringList associated(const QList<Place> &places, const QString &type)
{
    QStringList found;
    QSet<QString> out;
    const auto add = [&](const QStringList &programs) { std::copy_if(programs.cbegin(), programs.cend(), std::back_inserter(found), [&](const QString &p) { return !out.contains(p) && !found.contains(p); }); };
    for (const Place &p : places) {
        for (const auto &list : p.lists) {
            add(DesktopFile::list(list.value(added).value(type)));
            for (const QString &gone : DesktopFile::list(list.value(removed).value(type)))
                out << gone;
        }
        add(p.offers.value(type));
    }
    return found;
}

static const App *defaultFor(const QList<Place> &places, const QString &type)
{
    for (const Place &p : places)
        for (const auto &list : p.lists)
            for (const QString &file : DesktopFile::list(list.value(chosen).value(type)))
                if (const App *a = program(file))
                    return a;
    for (const QString &file : associated(places, type))
        if (const App *a = program(file))
            return a;
    return nullptr;
}

const App *usual(const QString &type)
{
    // A document can be a packed folder inside. Nobody wants to see it in the archive program just because its own one is missing.
    static const QSet<QString> wrappings{QStringLiteral("application/zip"), QStringLiteral("application/gzip"), QStringLiteral("application/x-ole-storage"), QStringLiteral("application/x-executable")};
    const auto types = kinds(type);
    const QList<Place> known = places(types);
    for (const auto &[t, far] : types)
        if (far == 0 || !wrappings.contains(t))
            if (const App *a = defaultFor(known, t))
                return a;
    return nullptr;
}

QList<const App *> all(const QString &type)
{
    const auto types = kinds(type);
    const QList<Place> known = places(types);
    QList<const App *> found;
    QSet<QString> seen; // some programs come with several files for themselves
    const auto add = [&](const App *a) {
        if (!a)
            return;
        const QString same = a->name + u'\n' + DesktopFile::splitCommand(a->exec).value(0);
        if (!seen.contains(same))
            found << a;
        seen << same;
    };
    add(usual(type));
    for (const auto &[t, far] : types) {
        add(defaultFor(known, t));
        for (const QString &file : associated(known, t))
            add(program(file));
    }
    return found;
}

// Changes one line and leaves everything else in the file as it is.
static void remember(const QString &type, const App *app, bool asUsual)
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/mimeapps.list"), id = app->id + ending;
    QStringList lines;
    if (QFile f(path); f.open(QIODevice::ReadOnly))
        lines = QString::fromUtf8(f.readAll()).split(u'\n');
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty())
        lines.removeLast();
    const auto edit = [&](const QString &group, const std::function<QStringList(QStringList)> &change) {
        qsizetype at = -1, last = -1;
        for (qsizetype i = 0; i < lines.size() && last < 0; ++i) {
            const QString l = lines[i].trimmed();
            if (at < 0 && l == u'[' + group + u']')
                at = i;
            else if (at >= 0 && l.startsWith(u'['))
                last = i;
            else if (at >= 0 && l.startsWith(type + u'=')) {
                const QStringList now = change(DesktopFile::list(l.mid(type.size() + 1)));
                if (now.isEmpty())
                    lines.removeAt(i);
                else
                    lines[i] = type + u'=' + now.join(u';') + u';';
                return;
            }
        }
        const QStringList now = change({});
        if (now.isEmpty())
            return;
        if (at < 0) {
            if (!lines.isEmpty())
                lines << QString();
            lines << u'[' + group + u']';
            at = lines.size() - 1;
        }
        lines.insert(at + 1, type + u'=' + now.join(u';') + u';');
    };
    const auto types = kinds(type);
    const bool known = associated(places(types), type).contains(id);
    if (asUsual)
        edit(chosen, [&](const QStringList &) { return QStringList{id}; });
    edit(removed, [&](QStringList l) { l.removeAll(id); return l; });
    if (!known)
        edit(added, [&](QStringList l) { l.removeAll(id); return asUsual ? QStringList{id} + l : l + QStringList{id}; });
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(lines.join(u'\n').toUtf8() + '\n');
        f.commit();
    }
}

void setUsual(const QString &type, const App *app) { remember(type, app, true); }
void add(const QString &type, const App *app) { remember(type, app, false); }

} // namespace MimeApps
