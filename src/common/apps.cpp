// SPDX-License-Identifier: GPL-2.0-or-later
#include "apps.h"
#include "data.h"
#include "desktopfile.h"

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileSystemWatcher>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

QIcon Apps::icon(const QString &name)
{
    QIcon i;
    if (name.startsWith(u'/'))
        i = QIcon(name);
    else if (!name.isEmpty())
        i = QIcon::fromTheme(name);
    if (i.isNull())
        i = QIcon::fromTheme(QStringLiteral("application-x-executable"));
    return i;
}

QPixmap Apps::picture(const QIcon &icon, int size, qreal dpr, QIcon::Mode mode)
{
    // Asked for the size in pixels, because with a scale Qt 6.9 and later often shrink the largest picture although one fits.
    const int want = qRound(size * dpr);
    QPixmap pm = icon.pixmap(QSize(want, want), 1.0, mode);
    const int got = qMax(pm.width(), pm.height());
    if (pm.isNull() || got >= want) {
        pm.setDevicePixelRatio(dpr);
        return pm;
    }
    // Qt takes the size that is nearest, even if it is smaller. The next larger one looks better, if there is one.
    int larger = 0;
    for (const QSize &s : icon.availableSizes())
        if (s.width() >= want && (!larger || s.width() < larger))
            larger = s.width();
    if (larger)
        pm = icon.pixmap(QSize(larger, larger), 1.0, mode);
    // small icons without a larger version are only enlarged if they would look lost
    if (larger || got < want * 3 / 4) {
        pm = pm.scaled(QSize(want, want), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        pm.setDevicePixelRatio(dpr);
    } else {
        pm.setDevicePixelRatio(qMax(1.0, dpr * got / want));
    }
    return pm;
}

Apps *Apps::instance()
{
    static auto *a = new Apps;
    return a;
}

Apps::Apps()
{
    reload();
    auto *w = new QFileSystemWatcher(this);
    for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation))
        if (QDir(d).exists())
            w->addPath(d);
    // The icons of a new program come after it, and last of all the system makes a new list of them in one of these folders.
    for (const QString &d : QIcon::themeSearchPaths())
        if (QDir(d + QStringLiteral("/hicolor")).exists())
            w->addPath(d + QStringLiteral("/hicolor"));
    // installing a package changes many files at once
    auto *t = new QTimer(this);
    t->setSingleShot(true);
    t->setInterval(1000);
    connect(w, &QFileSystemWatcher::directoryChanged, t, qOverload<>(&QTimer::start));
    connect(t, &QTimer::timeout, this, [this] {
        QIcon::setThemeSearchPaths(QIcon::themeSearchPaths()); // Qt still has the old lists, and this makes it read them again
        reload();
        Q_EMIT changed();
    });
}

void Apps::reload()
{
    qDeleteAll(m_apps);
    m_apps.clear();
    m_sorted.clear();
    m_match.clear();
    using namespace DesktopFile;
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
        QDirIterator it(dir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
        while (it.hasNext()) {
            const QString file = it.next();
            QString id = QDir(dir).relativeFilePath(file).chopped(8).replace(u'/', u'-');
            if (m_apps.contains(id.toLower())) // folders come in order of importance
                continue;
            const auto groups = read(file);
            const Group g = groups.value(QStringLiteral("Desktop Entry"));
            if (g.value(QStringLiteral("Type")) != u"Application")
                continue;
            auto *a = new App;
            a->id = id;
            a->name = text(g, QStringLiteral("Name"));
            a->generic = text(g, QStringLiteral("GenericName"));
            a->comment = text(g, QStringLiteral("Comment"));
            a->exec = g.value(QStringLiteral("Exec"));
            a->icon = g.value(QStringLiteral("Icon"));
            a->path = g.value(QStringLiteral("Path"));
            a->wmClass = g.value(QStringLiteral("StartupWMClass"));
            a->categories = list(g.value(QStringLiteral("Categories")));
            a->keywords = list(text(g, QStringLiteral("Keywords")));
            a->terminal = yes(g, QStringLiteral("Terminal"));
            a->ofSystem = QFileInfo(file).ownerId() == 0;
            a->hidden = yes(g, QStringLiteral("NoDisplay")) || yes(g, QStringLiteral("Hidden")) || a->exec.isEmpty() || a->name.isEmpty() || !isForUs(g)
                || id == u"pcmanfm-qt-desktop-pref"; // for the desktop that PCManFM-Qt can show itself
            for (const QString &name : list(g.value(QStringLiteral("Actions")))) {
                const Group ag = groups.value(QStringLiteral("Desktop Action ") + name);
                if (!ag.value(QStringLiteral("Exec")).isEmpty())
                    a->actions.append({text(ag, QStringLiteral("Name")), ag.value(QStringLiteral("Exec")), ag.value(QStringLiteral("Icon"))});
            }
            m_apps.insert(id.toLower(), a);
            if (!a->hidden)
                m_sorted.append(a);
        }
    }
    QCollator c;
    c.setCaseSensitivity(Qt::CaseInsensitive);
    c.setNumericMode(true);
    std::sort(m_sorted.begin(), m_sorted.end(), [&](const App *a, const App *b) { return c.compare(a->name, b->name) < 0; });
}

const App *Apps::byId(const QString &id) const { return m_apps.value(id.toLower()); }

static QString program(const App *a) { return a->exec.section(u' ', 0, 0).remove(u'"').section(u'/', -1).toLower(); }

const App *Apps::byAppId(const QString &appId) const
{
    if (appId.isEmpty())
        return nullptr;
    const QString key = appId.toLower();
    if (auto it = m_match.constFind(key); it != m_match.constEnd())
        return *it;

    const App *found = m_apps.value(key);
    if (!found) {
        const QString last = key.section(u'.', -1);
        // several rounds, from the surest sign to the weakest
        const std::function<bool(const App *)> tests[] = {
            [&](const App *a) { return a->wmClass.toLower() == key; },
            [&](const App *a) { return a->id.toLower().section(u'.', -1) == last; },
            [&](const App *a) { return program(a) == key || program(a) == last; },
        };
        for (const auto &test : tests) {
            for (const App *a : std::as_const(m_apps)) {
                // prefer a listed program over a hidden helper
                if (test(a) && (!found || (found->hidden && !a->hidden)))
                    found = a;
            }
            if (found)
                break;
        }
    }
    m_match.insert(key, found);
    return found;
}

QList<const App *> Apps::search(const QString &typed, int max) const
{
    const QString t = typed.trimmed().toLower();
    if (t.isEmpty())
        return {};
    QList<std::pair<int, const App *>> hits;
    for (const App *a : m_sorted) {
        const QString n = a->name.toLower();
        int score = 0;
        if (n == t) score = 100;
        else if (n.startsWith(t)) score = 90;
        else if (n.contains(u' ' + t) || n.contains(u'-' + t)) score = 80;
        else if (program(a).startsWith(t)) score = 70;
        else if (n.contains(t)) score = 60;
        else if (a->generic.toLower().contains(t)) score = 50;
        else if (std::any_of(a->keywords.begin(), a->keywords.end(), [&](const QString &k) { return k.toLower().startsWith(t); })) score = 40;
        if (score)
            hits.append({score, a});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const auto &x, const auto &y) { return x.first > y.first; });
    QList<const App *> out;
    for (const auto &h : std::as_const(hits))
        if (out.size() < max)
            out.append(h.second);
    return out;
}

bool Apps::run(const QString &exec, bool terminal, const QString &dir, const QString &id)
{
    // field codes stand for files that we do not pass
    QString line = exec;
    line.replace(QStringLiteral("%%"), QStringLiteral("\x01")).remove(QRegularExpression(QStringLiteral("%[a-zA-Z]"))).replace(QChar(1), u'%');
    QStringList args = QProcess::splitCommand(line);
    if (args.isEmpty())
        return false;
    if (terminal)
        args = QStringList{Labw10::settings().value(QStringLiteral("terminal"), QStringLiteral("qterminal")).toString(), QStringLiteral("-e")} + args;
    return start(args, dir, id);
}

bool Apps::start(QStringList command, const QString &dir, const QString &id)
{
    QProcess p;
    p.setProgram(command.takeFirst());
    p.setArguments(command);
    p.setWorkingDirectory(dir.isEmpty() ? QDir::homePath() : dir);
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    qint64 pid = 0;
    if (!p.startDetached(&pid))
        return false;
    Q_EMIT instance()->started(id.isEmpty() ? p.program().section(u'/', -1) : id, pid);
    return true;
}

static QSettings &usage()
{
    static QSettings s(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/usage.ini"), QSettings::IniFormat);
    return s;
}

QList<const App *> Apps::mostUsed(int max) const
{
    QList<const App *> l = m_sorted;
    std::stable_sort(l.begin(), l.end(), [](const App *a, const App *b) { return usage().value(a->id).toInt() > usage().value(b->id).toInt(); });
    return l.mid(0, max);
}

bool Apps::usedOften(const App *a) { return usage().value(a->id).toInt() >= 2; }

bool Apps::launch(const App *app)
{
    if (!app)
        return false;
    usage().setValue(app->id, usage().value(app->id).toInt() + 1);
    return run(app->exec, app->terminal, app->path, app->id);
}

bool Apps::launchAction(const App *app, const App::Action &action) { return app && run(action.exec, app->terminal, app->path, app->id); }
