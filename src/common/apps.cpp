// SPDX-License-Identifier: GPL-2.0-or-later
#include "apps.h"
#include "data.h"
#include "desktopfile.h"
#include "thumbs.h"

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileSystemWatcher>
#include <QProcess>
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
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation)); // or nobody would notice when the first program comes there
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
    connect(t, &QTimer::timeout, this, &Apps::refresh);
}

void Apps::refresh()
{
    QIcon::setThemeSearchPaths(QIcon::themeSearchPaths()); // Qt still has the old lists, and this makes it read them again
    reload();
    Q_EMIT changed();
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
            a->usable = isUsable(g) && !a->exec.isEmpty() && !a->name.isEmpty();
            a->hidden = yes(g, QStringLiteral("NoDisplay")) || !a->usable || !isForUs(g)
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

// A command line with everything in it that its codes stand for. "many" becomes true if it takes more than one file at a time.
static QByteArrayList filled(const QString &exec, const App *app, const QByteArrayList &files, bool *many = nullptr)
{
    QByteArrayList all;
    bool passed = files.isEmpty();
    const auto written = [&](QChar code, const QByteArray &file) { return code.toLower() == u'u' ? Thumbs::address(file) : file; };
    for (const QString &part : DesktopFile::splitCommand(exec)) {
        const QChar only = part.size() == 2 && part[0] == u'%' ? part[1] : QChar();
        if (QStringView(u"fFuU").contains(only)) {
            const bool list = only.isUpper();
            for (qsizetype i = 0; i < files.size() && (list || i == 0); ++i)
                all << written(only, files[i]);
            if (many && list)
                *many = true;
            passed = true;
            continue;
        }
        if (only == u'i') {
            if (app && !app->icon.isEmpty())
                all << "--icon" << app->icon.toUtf8();
            continue;
        }
        QByteArray word;
        for (qsizetype i = 0; i < part.size(); ++i) {
            if (part[i] != u'%' || i + 1 == part.size()) {
                const qsizetype from = i;
                while (i + 1 < part.size() && part[i + 1] != u'%')
                    ++i;
                word += QStringView(part).mid(from, i + 1 - from).toUtf8();
                continue;
            }
            const QChar code = part[++i];
            if (code == u'%') {
                word += '%';
            } else if (QStringView(u"fFuU").contains(code) && !files.isEmpty()) {
                word += written(code, files.first());
                passed = true;
            } else if (code == u'c' && app) {
                word += app->name.toUtf8();
            } else if (code == u'k' && app) {
                word += app->file.isEmpty() ? QStandardPaths::locate(QStandardPaths::ApplicationsLocation, app->id + QStringLiteral(".desktop")).toUtf8() : app->file;
            }
        }
        all << word;
    }
    if (!passed) // It has no place for a file, although it is said to open some.
        all << files.first();
    return all;
}

static bool startParts(QByteArrayList command, bool terminal, const QString &dir, QString id)
{
    if (command.isEmpty())
        return false;
    if (id.isEmpty())
        id = QString::fromUtf8(command.first()).section(u'/', -1);
    if (terminal) {
        const QByteArray with = Labw10::settings().value(QStringLiteral("terminal"), QStringLiteral("qterminal")).toString().toUtf8();
        if (with == "qterminal") // It makes one line of the parts, which it then splits again.
            for (QByteArray &part : command)
                if (part.isEmpty() || part.contains(' ') || part.contains('"'))
                    part = '"' + part.replace('"', "\"\"\"") + '"';
        command = QByteArrayList{with, "-e"} + command;
    }
    QStringList words;
    for (const QByteArray &part : std::as_const(command))
        words << QString::fromUtf8(part);
    if (std::equal(words.cbegin(), words.cend(), command.cbegin(), [](const QString &w, const QByteArray &c) { return w.toUtf8() == c; }))
        return Apps::start(words, dir, id);
    // QProcess takes only valid text. For other names sh makes the bytes from numbers.
    QString script = QStringLiteral("exec");
    for (const QByteArray &part : std::as_const(command)) {
        script += QStringLiteral(" \"$(printf %b '");
        for (const char c : part)
            script += QStringLiteral("\\0%1").arg(uchar(c), 3, 8, QLatin1Char('0'));
        script += QStringLiteral("')\"");
    }
    return Apps::start({QStringLiteral("/bin/sh"), QStringLiteral("-c"), script}, dir, id);
}

bool Apps::run(const QString &exec, bool terminal, const QString &dir, const QString &id) { return startParts(filled(exec, nullptr, {}), terminal, dir, id); }

bool Apps::open(const App *app, const QByteArrayList &files)
{
    if (!app)
        return false;
    bool many = false, worked = true;
    const QByteArrayList once = filled(app->exec, app, files, &many);
    if (many || files.size() < 2)
        return startParts(once, app->terminal, app->path, app->id);
    for (const QByteArray &f : files)
        worked &= startParts(filled(app->exec, app, {f}), app->terminal, app->path, app->id);
    return worked;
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
    return open(app, {});
}

bool Apps::launchAction(const App *app, const App::Action &action) { return app && startParts(filled(action.exec, app, {}), app->terminal, app->path, app->id); }
