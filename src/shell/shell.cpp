// SPDX-License-Identifier: GPL-2.0-or-later
#include "shell.h"
#include "audio.h"
#include "backlight.h"
#include "battery.h"
#include "bluetooth.h"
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

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QProcess>
#include <QRegularExpression>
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
    m_font = Labw10::fontName();
    Toplevels::instance();
    for (QScreen *s : QGuiApplication::screens())
        addScreen(s);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &Shell::addScreen);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &Shell::removeScreen);

    createPopups();
    Tray::instance()->start();
    Power::watchSleep();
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
        pickMain();
        applyFont();
        for (const QScreen *s : QGuiApplication::screens())
            applyScreen(s->name());
    });
    // There is no settings window, so the file lists every setting with its current value.
    QSettings &cfg = Labw10::settings();
    const std::pair<const char *, QVariant> defaults[] = {
        {"accent", QStringLiteral("#0078d7")},
        {"font", QStringLiteral("Selawik")}, // or any installed font
        {"wallpaper", QString()}, // empty: the one that was installed
        {"watermark", QStringLiteral("off")}, // off, windows, linux
        {"terminal", QStringLiteral("qterminal")},
        {"clock/time", QStringLiteral("h:mm AP")},
        {"clock/date", QStringLiteral("M/d/yy")},
        {"lock/wallpaper", QString()}, // the same for the lock screen
        {"lock/blur", true}, // of that picture while the password is typed
        {"power/lockOnSleep", true},
        {"start/height", 605},
        {"taskbar/pinned", TaskList::pinned()},
        {"taskbar/screen", QString()}, // the screen with the tray, such as DP-1. Empty: the one at the top left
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

// Programs take over a new font when they are started again. The shell and the window titles follow at once.
void Shell::applyFont()
{
    if (std::exchange(m_font, Labw10::fontName()) == Labw10::fontName())
        return;
    QApplication::setFont(Labw10::uiFont());
    for (QWidget *w : QApplication::allWidgets())
        w->update();
    QProcess::startDetached(QStringLiteral("labw10-session"), {QStringLiteral("--reload")});
}

// [screens] in the settings has a line for every screen: a resolution, a scale or both, such as
// DP-1=2560x1440@144 125%. An empty one leaves the screen as it is.
void Shell::applyScreen(const QString &name)
{
    const QString value = Labw10::settings().value(QStringLiteral("screens/") + name).toString();
    if (value.isEmpty() || m_screenSettings.value(name) == value)
        return;
    m_screenSettings.insert(name, value);
    static const QRegularExpression size(QStringLiteral("\\b(\\d+x\\d+(?:@[\\d.]+)?)")), scale(QStringLiteral("\\b(\\d+)%"));
    QStringList common{QStringLiteral("--output"), name};
    if (const auto m = scale.match(value); m.hasMatch())
        common << QStringLiteral("--scale") << QString::number(qBound(50, m.captured(1).toInt(), 400) / 100.0);
    const auto m = size.match(value);
    if (!m.hasMatch()) {
        QProcess::startDetached(QStringLiteral("wlr-randr"), common);
        return;
    }
    // first as one of the screen's own resolutions, then as any other
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [=](int code) {
        p->deleteLater();
        if (code)
            QProcess::startDetached(QStringLiteral("wlr-randr"), common + QStringList{QStringLiteral("--custom-mode"), m.captured(1)});
    });
    p->start(QStringLiteral("wlr-randr"), common + QStringList{QStringLiteral("--mode"), m.captured(1)});
}

void Shell::addScreen(QScreen *s)
{
    if (s->geometry().isEmpty() || s->name().isEmpty()) // Qt's stand-in while no screen is connected
        return;
    m_desks.insert(s, {nullptr, new Wallpaper(s), new Watermark(s)});
    m_desks[s].wallpaper->show();
    connect(s, &QScreen::geometryChanged, this, &Shell::pickMain);
    pickMain();
    const QString key = QStringLiteral("screens/") + s->name();
    if (!Labw10::settings().contains(key)) // so that the settings file shows what can be set
        Labw10::settings().setValue(key, QString());
    m_screenSettings.remove(s->name()); // a screen that was plugged in again starts with its default
    applyScreen(s->name());
}

void Shell::removeScreen(QScreen *s)
{
    if (!m_desks.contains(s))
        return;
    Flyout::dismissAll();
    Preview::instance()->hideNow();
    const Desk d = m_desks.take(s);
    delete d.bar;
    delete d.wallpaper;
    delete d.watermark;
    pickMain();
}

// The main taskbar goes to the screen named in the settings, or else to the one at the top left of the layout.
void Shell::pickMain()
{
    const QString wanted = Labw10::settings().value(QStringLiteral("taskbar/screen")).toString();
    m_main = nullptr;
    const auto score = [&](const QScreen *s) { return s->name() == wanted ? 2 : s->geometry().topLeft().isNull() ? 1 : 0; };
    for (QScreen *s : QGuiApplication::screens())
        if (m_desks.contains(s) && (!m_main || score(s) > score(m_main)))
            m_main = s;
    for (auto it = m_desks.begin(); it != m_desks.end(); ++it) {
        const bool main = it.key() == m_main;
        if (it->bar && it->bar->isMain() == main)
            continue;
        delete it->bar;
        it->bar = new Taskbar(it.key(), main);
    }
}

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
    add(BluetoothList, new BluetoothPanel, Flyout::BottomRight, "labw10-bluetooth");
    connect(m_popups[BluetoothList], &Flyout::openChanged, Bluetooth::instance(), &Bluetooth::search);
    add(Overflow, new TrayOverflow, Flyout::Above, "labw10-overflow");
    connect(m_popups[Search], &Flyout::openChanged, this, [this](bool open) { if (!open) setSearchText({}); });
}

bool Shell::isOpen(Popup p, const QScreen *screen) const
{
    return m_popups[p] && m_popups[p]->isOpen() && (!screen || m_popups[p]->screen() == screen);
}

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
        case NotificationList: setUnread(0); Backlight::instance()->refresh(); break;
        case BluetoothList: static_cast<BluetoothPanel *>(f->content())->reset(); break;
        case Overflow: f->setAnchor(anchorX); break;
        default: break;
        }
    }
    f->toggle(screen);
}

void Shell::startTyping(const QString &text)
{
    auto *search = static_cast<SearchPanel *>(m_popups[Search]->content());
    if (m_popups[Search]->isOpen()) { // it does not have the keyboard yet
        search->append(text);
        return;
    }
    search->reset(text);
    m_popups[Search]->open(m_popups[Start]->screen());
}

QLineEdit *Shell::searchInput() const { return static_cast<SearchPanel *>(m_popups[Search]->content())->input(); }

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
    if (c == u"start") toggle(Start, m_main);
    else if (c == u"search") toggle(Search, m_main);
    else if (c == u"calendar") toggle(CalendarInfo, m_main);
    else if (c == u"notifications") toggle(NotificationList, m_main);
    else if (c == u"volume") toggle(Volume, m_main);
    else if (c == u"network") toggle(NetworkList, m_main);
    else if (c == u"bluetooth") toggle(BluetoothList, m_main);
    else if (c == u"volume-up") Audio::instance()->setPercent(Audio::instance()->percent() + 2);
    else if (c == u"volume-down") Audio::instance()->setPercent(Audio::instance()->percent() - 2);
    else if (c == u"volume-mute") Audio::instance()->setMuted(!Audio::instance()->muted());
    else if (c == u"brightness-up") Backlight::instance()->setPercent(Backlight::instance()->percent() + 10);
    else if (c == u"brightness-down") Backlight::instance()->setPercent(Backlight::instance()->percent() - 10);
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
