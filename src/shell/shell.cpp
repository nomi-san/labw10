// SPDX-License-Identifier: GPL-2.0-only
#include "shell.h"
#include "common/data.h"
#include "desktop.h"
#include "flyout.h"
#include "power.h"
#include "search.h"
#include "start.h"
#include "taskbar.h"
#include "toplevels.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QProcess>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

Shell *Shell::instance()
{
    static auto *s = new Shell;
    return s;
}

void Shell::start()
{
    Toplevels::instance();
    for (QScreen *s : QGuiApplication::screens())
        addScreen(s);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &Shell::addScreen);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &Shell::removeScreen);

    // Built now, so that they open without delay
    watch(m_start = new Flyout(new StartMenu, Flyout::BottomLeft, QStringLiteral("labw10-start")));
    watch(m_search = new Flyout(new SearchPanel, Flyout::BottomLeft, QStringLiteral("labw10-search")));
    connect(m_search, &Flyout::openChanged, this, [this](bool open) { if (!open) setSearchText({}); });

    connect(this, &Shell::settingsChanged, this, [this] {
        for (const Desk &d : std::as_const(m_desks)) {
            d.wallpaper->reload();
            d.watermark->reload();
        }
    });
    // edits to the settings file apply at once
    QSettings &cfg = Labw10::settings();
    if (!QFile::exists(cfg.fileName())) {
        cfg.setValue(QStringLiteral("watermark"), QStringLiteral("off"));
        cfg.sync();
    }
    // Editors often replace the file instead of changing it, so watch the folder as well.
    auto *w = new QFileSystemWatcher({cfg.fileName(), QFileInfo(cfg.fileName()).path()}, this);
    auto *later = new QTimer(this);
    later->setSingleShot(true);
    later->setInterval(150);
    connect(w, &QFileSystemWatcher::directoryChanged, later, qOverload<>(&QTimer::start));
    connect(w, &QFileSystemWatcher::fileChanged, later, qOverload<>(&QTimer::start));
    connect(later, &QTimer::timeout, this, [this, w] {
        const QString f = Labw10::settings().fileName();
        if (!w->files().contains(f) && QFile::exists(f))
            w->addPath(f);
        Labw10::settings().sync();
        Q_EMIT settingsChanged();
    });
}

void Shell::addScreen(QScreen *s)
{
    if (s->geometry().isEmpty() || s->name().isEmpty()) // Qt's stand-in while no screen is connected
        return;
    m_desks.insert(s, {new Taskbar(s), new Wallpaper(s), new Watermark(s)});
    m_desks[s].wallpaper->show();
}

void Shell::removeScreen(QScreen *s)
{
    const Desk d = m_desks.take(s);
    delete d.bar;
    delete d.wallpaper;
    delete d.watermark;
}

QScreen *Shell::currentScreen() const { return QGuiApplication::primaryScreen(); }

void Shell::watch(Flyout *f) { connect(f, &Flyout::openChanged, this, &Shell::openStateChanged); }

bool Shell::isStartOpen() const { return m_start && m_start->isOpen(); }
bool Shell::isSearchOpen() const { return m_search && m_search->isOpen(); }
bool Shell::isCalendarOpen() const { return m_calendar && m_calendar->isOpen(); }
bool Shell::isNotificationsOpen() const { return m_notifications && m_notifications->isOpen(); }

void Shell::toggleStart(QScreen *screen)
{
    auto *menu = static_cast<StartMenu *>(m_start->content());
    if (!isStartOpen())
        menu->reset();
    m_start->toggle(screen);
}

void Shell::toggleSearch(QScreen *screen)
{
    if (!isSearchOpen())
        static_cast<SearchPanel *>(m_search->content())->reset({});
    m_search->toggle(screen);
}

void Shell::startTyping(const QString &text)
{
    QScreen *screen = m_start->screen();
    m_start->dismiss();
    static_cast<SearchPanel *>(m_search->content())->reset(text);
    m_search->open(screen);
}
void Shell::toggleCalendar(QScreen *) {}
void Shell::toggleNotifications(QScreen *) {}

void Shell::setSearchText(const QString &text)
{
    if (std::exchange(m_searchText, text) != text)
        Q_EMIT searchTextChanged();
}

void Shell::setUnread(int n)
{
    if (std::exchange(m_unread, n) != n)
        Q_EMIT unreadChanged();
}

void Shell::openSettings()
{
    Labw10::settings().sync();
    QProcess::startDetached(QStringLiteral("xdg-open"), {Labw10::settings().fileName()});
}

bool Shell::Run(const QString &c)
{
    if (c == u"start") toggleStart(currentScreen());
    else if (c == u"search") toggleSearch(currentScreen());
    else if (c == u"calendar") toggleCalendar(currentScreen());
    else if (c == u"notifications") toggleNotifications(currentScreen());
    else if (c == u"desktop") Toplevels::instance()->toggleShowDesktop();
    else if (c == u"settings") openSettings();
    else if (c == u"lock") Power::lock();
    else if (c == u"screenshot") {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QStringLiteral("/Screenshots");
        QDir().mkpath(dir);
        QProcess::startDetached(QStringLiteral("grim"), {dir + QDateTime::currentDateTime().toString(QStringLiteral("'/Screenshot 'yyyy-MM-dd HHmmss'.png'"))});
    } else
        return false;
    return true;
}
