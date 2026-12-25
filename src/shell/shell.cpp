// SPDX-License-Identifier: GPL-2.0-only
#include "shell.h"
#include "audio.h"
#include "battery.h"
#include "calendar.h"
#include "common/data.h"
#include "desktop.h"
#include "flyout.h"
#include "network.h"
#include "notifications.h"
#include "power.h"
#include "preview.h"
#include "search.h"
#include "start.h"
#include "taskbar.h"
#include "tasklist.h"
#include "toplevels.h"
#include "tray.h"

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

    createPopups();
    Tray::instance()->start();
    if (!Notifications::instance()->start())
        qWarning("another program already shows notifications");
    new Toasts(this);
    connect(Notifications::instance(), &Notifications::arrived, this, [this] { if (!isOpen(NotificationList)) setUnread(m_unread + 1); });
    connect(Notifications::instance(), &Notifications::changed, this, [this] { setUnread(qMin(m_unread, int(Notifications::instance()->notes().size()))); });

    connect(this, &Shell::settingsChanged, this, [this] {
        for (const Desk &d : std::as_const(m_desks)) {
            d.wallpaper->reload();
            d.watermark->reload();
        }
    });
    // There is no settings window, so the file lists every setting with its current value.
    QSettings &cfg = Labw10::settings();
    const std::pair<const char *, QVariant> defaults[] = {
        {"accent", QStringLiteral("#0078d7")},
        {"wallpaper", QString()}, // empty: the one that was installed
        {"watermark", QStringLiteral("off")}, // off, windows, linux
        {"terminal", QStringLiteral("qterminal")},
        {"clock/time", QStringLiteral("h:mm AP")},
        {"clock/date", QStringLiteral("M/d/yy")},
        {"start/height", 605},
        {"taskbar/pinned", TaskList::pinned()},
        {"taskbar/search", true},
        {"taskbar/searchPicture", Labw10::dataPath(QStringLiteral("search-highlight.svg"))},
        {"tray/showAll", true},
    };
    for (const auto &[key, value] : defaults)
        if (!cfg.contains(QLatin1StringView(key)))
            cfg.setValue(QLatin1StringView(key), value);
    cfg.sync();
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

// All popups are built at the start, so that they open without delay.
void Shell::createPopups()
{
    const auto add = [this](Popup p, QWidget *content, Flyout::Corner corner, const char *scope) {
        m_popups[p] = new Flyout(content, corner, QLatin1StringView(scope));
        connect(m_popups[p], &Flyout::openChanged, this, &Shell::openStateChanged);
    };
    add(Start, new StartMenu, Flyout::BottomLeft, "labw10-start");
    add(Search, new SearchPanel, Flyout::BottomLeft, "labw10-search");
    add(CalendarInfo, new Calendar, Flyout::BottomRight, "labw10-calendar");
    add(NotificationList, new ActionCenter, Flyout::BottomRight, "labw10-notifications");
    add(Volume, new VolumePanel, Flyout::BottomRight, "labw10-volume");
    add(NetworkList, new NetworkPanel, Flyout::BottomRight, "labw10-network");
    add(BatteryInfo, new BatteryPanel, Flyout::BottomRight, "labw10-battery");
    add(Overflow, new TrayOverflow, Flyout::Above, "labw10-overflow");
    connect(m_popups[Search], &Flyout::openChanged, this, [this](bool open) { if (!open) setSearchText({}); });
}

bool Shell::isOpen(Popup p) const { return m_popups[p] && m_popups[p]->isOpen(); }

void Shell::toggle(Popup p, QScreen *screen, int anchorX)
{
    Flyout *f = m_popups[p];
    if (!f->isOpen()) {
        Preview::instance()->hideNow();
        switch (p) {
        case Start: static_cast<StartMenu *>(f->content())->reset(); break;
        case Search: static_cast<SearchPanel *>(f->content())->reset({}); break;
        case Volume: static_cast<VolumePanel *>(f->content())->reset(); break;
        case NetworkList: static_cast<NetworkPanel *>(f->content())->reset(); break;
        case NotificationList: setUnread(0); break;
        case Overflow: f->setAnchor(anchorX); break;
        default: break;
        }
    }
    f->toggle(screen);
}

void Shell::startTyping(const QString &text)
{
    QScreen *screen = m_popups[Start]->screen();
    m_popups[Start]->dismiss();
    static_cast<SearchPanel *>(m_popups[Search]->content())->reset(text);
    m_popups[Search]->open(screen);
}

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
    if (c == u"start") toggle(Start, currentScreen());
    else if (c == u"search") toggle(Search, currentScreen());
    else if (c == u"calendar") toggle(CalendarInfo, currentScreen());
    else if (c == u"notifications") toggle(NotificationList, currentScreen());
    else if (c == u"volume") toggle(Volume, currentScreen());
    else if (c == u"network") toggle(NetworkList, currentScreen());
    else if (c == u"volume-up") Audio::instance()->setPercent(Audio::instance()->percent() + 2);
    else if (c == u"volume-down") Audio::instance()->setPercent(Audio::instance()->percent() - 2);
    else if (c == u"volume-mute") Audio::instance()->setMuted(!Audio::instance()->muted());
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
