// SPDX-License-Identifier: GPL-2.0-or-later
#include "shell.h"
#include "audio.h"
#include "common/backlight.h"
#include "background.h"
#include "battery.h"
#include "bluetooth.h"
#include "calendar.h"
#include "clipboard.h"
#include "cliphistory.h"
#include "clippanel.h"
#include "common/apps.h"
#include "daily.h"
#include "common/data.h"
#include "common/battery.h"
#include "common/effects.h"
#include "common/fileclip.h"
#include "common/graphics.h"
#include "common/screens.h"
#include "common/spotlight.h"
#include "common/toplevels.h"
#include "common/warmscreens.h"
#include "deskitems.h"
#include "desktopicons.h"
#include "deskview.h"
#include "flyout.h"
#include "loginshare.h"
#include "look.h"
#include "network.h"
#include "notifications.h"
#include "pasting.h"
#include "power.h"
#include "powercare.h"
#include "preview.h"
#include "project.h"
#include "search.h"
#include "snips.h"
#include "sniptool.h"
#include "standby.h"
#include "start.h"
#include "startup.h"
#include "taskbar.h"
#include "tasklist.h"
#include "tray.h"
#include "virtualdisplays.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QKeyEvent>
#include <QLineEdit>
#include <QProcess>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <fcntl.h>

Shell *Shell::instance()
{
    static auto *s = new Shell;
    return s;
}

// labwc and programs made with GTK learn about these from labw10-session.
static int effectsElsewhere()
{
    int all = 0;
    for (const auto e : {Effects::Windows, Effects::Menus, Effects::Controls, Effects::WindowShadow, Effects::MenuShadow, Effects::PointerShadow})
        all = all << 1 | Effects::on(e);
    return all;
}

void Shell::start()
{
    m_font = Labw10::fontName();
    Look::takeColors();
    Look::takeDock();
    if (Labw10::settings().value(QStringLiteral("accentOnTitles")).toBool()) // labw10-session has already told labwc
        m_titles = Labw10::accent().name();
    m_vary = Labw10::settings().value(QStringLiteral("graphics/variableRefresh")).toBool();
    m_effects = effectsElsewhere();
    Toplevels::instance();
    connect(Clipboard::instance(), &Clipboard::copied, ClipHistory::instance(), &ClipHistory::add);
    const auto count = [this] {
        if (const bool any = HasCopies(); std::exchange(m_copies, any) != any)
            Q_EMIT copiesChanged(any);
    };
    connect(Clipboard::instance(), &Clipboard::emptyChanged, this, count);
    connect(ClipHistory::instance(), &ClipHistory::changed, this, count);
    Pasting::instance();
    m_screensLater.setSingleShot(true);
    m_screensLater.setInterval(50); // several things change at once
    connect(&m_screensLater, &QTimer::timeout, this, &Shell::updateScreens);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &Shell::updateScreens);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen *s) {
        removeScreen(s);
        updateScreens();
    });
    updateScreens();

    createPopups();
    Tray::instance()->start();
    Power::watchSleep();
    if (!Notifications::instance()->start())
        qWarning("another program already shows notifications");
    new Toasts(this);
    connect(Notifications::instance(), &Notifications::arrived, this, [this] { if (!isOpen(NotificationList)) setUnread(m_unread + 1); });
    connect(Notifications::instance(), &Notifications::changed, this, [this] { setUnread(qMin(m_unread, int(Notifications::instance()->notes().size()))); });

    connect(Background::instance(), &Background::changed, this, [this] { Q_EMIT pictureChanged(Picture()); });
    connect(Tray::instance(), &Tray::changed, this, &Shell::trayChanged);
    connect(Daily::instance(), &Daily::arrived, this, [this] {
        shareWithLogin();
        Q_EMIT spotlightChanged();
    });
    connect(this, &Shell::settingsChanged, this, [this] {
        Q_EMIT Battery::instance()->changed(); // battery saver may be on now, or have another level
        m_standby->refresh();
        for (const Desk &d : std::as_const(m_desks)) {
            d.watermark->reload();
        }
        Background::instance()->refresh();
        Daily::instance()->refresh();
        if (Look::takeDock()) { // the taskbar has another place or size
            Flyout::dismissAll();
            Preview::instance()->hideNow();
            for (Desk &d : m_desks)
                delete std::exchange(d.bar, nullptr);
        }
        pickMain();
        DesktopIcons::instance()->applySettings();
        applyLook();
        applyHistory();
        Labw10::setUpScreens();
        WarmScreens::instance()->refresh();
        Graphics::share();
    });
    // The settings file lists everything that can be set, also what the Settings app does not show.
    QSettings &cfg = Labw10::settings();
    const bool real = cfg.contains(QStringLiteral("power/screenOff")) || !Idle::isVirtualComputer();
    const std::pair<const char *, QVariant> defaults[] = {
        {"accent", QStringLiteral("#0078d7")},
        {"accentAuto", false}, // take it from the desktop picture
        {"accentOnTaskbar", false}, // also Start and the popups
        {"accentOnTitles", false}, // title bars and window borders
        {"font", QStringLiteral("Selawik")}, // or any installed font
        {"wallpaper", QString()}, // empty: the one that was installed
        {"watermark", QStringLiteral("off")}, // off, windows, linux
        {"background/kind", QStringLiteral("picture")}, // picture, color, slideshow, spotlight
        {"background/fit", QStringLiteral("fill")}, // fill, fit, stretch, tile, center, span
        {"background/color", QStringLiteral("#004e8c")}, // also around pictures that do not fill the screen
        {"background/folder", QStringLiteral("~/Pictures")}, // of the slideshow
        {"background/minutes", 30},
        {"background/shuffle", false},
        {"background/onBattery", false},
        {"background/source", Spotlight::source(Spotlight::Desktop)}, // of a new picture every day: bing, wikimedia
        {"clipboard/history", false}, // Win+V shows what was copied
        {"displays/virtual", QString()}, // the names of displays that exist only in memory: labw10-1, labw10-2
        {"desktop/icons", true},
        {"desktop/iconSize", 48}, // 16 to 256
        {"desktop/autoArrange", false},
        {"desktop/align", true}, // to the grid
        {"desktop/computer", true}, // This PC
        {"desktop/bin", true},
        {"desktop/home", false},
        {"terminal", QStringLiteral("qterminal")},
        {"graphics/gtk4", QStringLiteral("auto")}, // auto, on, off: whether programs made with GTK 4 draw with the graphics card
        {"graphics/variableRefresh", false}, // a screen that can do it follows the frame rate of a window in full screen
        {"effects/animations", true}, // the main switch for what moves. These and the shadows count for all programs
        {"effects/windows", true}, // when they open, close and get another size
        {"effects/popups", true}, // Start and what opens from the taskbar
        {"effects/taskbar", true}, // the buttons of the programs
        {"effects/menus", true}, // also lists and tooltips
        {"effects/controls", true}, // buttons, scrolling and so on
        {"effects/shadows", true}, // the main switch for shadows
        {"effects/windowShadow", true},
        {"effects/menuShadow", true}, // also under lists and tooltips
        {"effects/pointerShadow", false}, // Windows leaves it off at first too
        {"effects/iconShadow", true}, // under the names of the icons on the desktop
        {"clock/time", QStringLiteral("h:mm AP")},
        {"clock/date", QStringLiteral("M/d/yy")},
        {"startup/disabled", QString()}, // programs that do not start at sign-in here, although they are registered
        {"lock/kind", QStringLiteral("picture")}, // picture, spotlight
        {"lock/source", Spotlight::source(Spotlight::Lock)}, // as for the desktop
        {"lock/wallpaper", QString()}, // the same for the lock screen
        {"lock/pictureOnSignIn", true}, // or a plain colour while the password is typed
        {"nightlight/on", false}, // warmer colours, where the display hardware can mix them
        {"nightlight/strength", 48}, // 0 to 100
        {"nightlight/scheduled", false},
        {"nightlight/sunset", true}, // from sunset to sunrise in the city of the time zone, or at these hours
        {"nightlight/from", QStringLiteral("21:00")},
        {"nightlight/to", QStringLiteral("7:00")},
        {"power/lockOnSleep", true},
        {"power/mode", QString()}, // power-saver, balanced or performance: when plugged in, and also without a battery
        {"power/modeOnBattery", QString()},
        {"power/saver", QStringLiteral("auto")}, // on or off: only until the next charge
        {"power/saverAt", 20}, // percent, 0: never by itself
        {"power/saverDims", true},
        {"power/saving", false}, // whether battery saver is on. The shell sets it
        {"power/screenOff", real ? 10 : 0}, // minutes without keyboard and mouse. 0: never
        {"power/screenOffOnBattery", real ? 5 : 0},
        {"power/sleep", 0},
        {"power/sleepOnBattery", real ? 15 : 0},
        {"start/height", 605},
        {"start/moreTiles", false},
        {"start/appList", true},
        {"start/recentlyAdded", true},
        {"start/mostUsed", false},
        // the sidebar: documents, downloads, music, pictures, videos, personal, explorer, settings
        {"start/folders", QStringList{QStringLiteral("downloads"), QStringLiteral("explorer"), QStringLiteral("settings")}},
        {"taskbar/pinned", TaskList::pinned()},
        {"taskbar/position", QStringLiteral("bottom")}, // bottom, left, top, right
        {"taskbar/smallButtons", false},
        {"taskbar/autoHide", false},
        {"taskbar/hidden", false}, // on every screen, because another program is the taskbar
        {"taskbar/screen", QString()}, // the screen with the tray, such as DP-1. Empty: the one at the top left
        {"taskbar/everyScreen", true}, // or only that one
        {"taskbar/buttons", QStringLiteral("all")}, // all, mainAndOpen, open: whether other taskbars show only the windows of their screen
        {"taskbar/search", QStringLiteral("box")}, // box, icon, hidden
        {"taskbar/searchPicture", Labw10::dataPath(QStringLiteral("search-highlight.svg"))},
        {"tray/showAll", true},
        {"tray/shown", QString()}, // the icons that are not behind the arrow if showAll is off
        {"tray/clock", true},
        {"tray/volume", true},
        {"tray/network", true},
        {"tray/power", true},
        {"tray/bluetooth", true},
        {"tray/actionCenter", true},
    };
    for (const auto &[key, value] : defaults)
        if (!cfg.contains(QLatin1StringView(key)))
            cfg.setValue(QLatin1StringView(key), value);
    for (const char *former : {"spotlight/source", "lock/blur"})
        cfg.remove(QLatin1StringView(former));
    cfg.sync();
    applyHistory();
    m_standby = new Standby(this);
    new PowerCare(this);
    Graphics::share();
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
        shareWithLogin();
    });
    QTimer::singleShot(0, this, [] { VirtualDisplays::start(); }); // the desktop on the real screens comes first
    QTimer::singleShot(3000, this, [] { // not while the desktop is still starting
        shareWithLogin();
        Daily::instance()->refresh();
    });
    Startup::begin(this);
}

// Programs take over a new font when they are started again. The shell and the window titles follow at once.
void Shell::applyLook()
{
    const bool font = std::exchange(m_font, Labw10::fontName()) != Labw10::fontName(), colors = Look::takeColors();
    if (font)
        QApplication::setFont(Labw10::uiFont());
    if (font || colors)
        for (QWidget *w : QApplication::allWidgets())
            w->update();
    const QString titles = Labw10::settings().value(QStringLiteral("accentOnTitles")).toBool() ? Labw10::accent().name() : QString();
    const bool vary = Labw10::settings().value(QStringLiteral("graphics/variableRefresh")).toBool(), varyNew = std::exchange(m_vary, vary) != vary;
    const int effects = effectsElsewhere();
    if ((std::exchange(m_titles, titles) != titles) | (std::exchange(m_effects, effects) != effects) | font | varyNew)
        QProcess::startDetached(QStringLiteral("labw10-session"), {QStringLiteral("--update")});
    if (varyNew && !vary)
        Outputs::instance()->stopVarying(); // labwc leaves it on if a window is in full screen just now
}

void Shell::applyHistory()
{
    ClipHistory *h = ClipHistory::instance();
    if (const bool on = Labw10::settings().value(QStringLiteral("clipboard/history")).toBool(); on != h->isOn()) {
        h->setOn(on);
        h->add(Clipboard::instance()->last()); // so that there is something to see at once
    }
}

bool Shell::HasCopies()
{
    const QList<ClipHistory::Entry> &all = ClipHistory::instance()->entries();
    return !Clipboard::instance()->isEmpty() || !std::all_of(all.begin(), all.end(), [](const ClipHistory::Entry &e) { return e.pinned; });
}

// Below the text cursor of the program in use, or else at the lower right of the screen in use
void Shell::showClipboard()
{
    Flyout *f = m_popups[ClipboardList];
    if (f->isOpen())
        return f->dismiss();
    Pasting::instance()->findCursor([this, f](const QRect &cursor) {
        QScreen *screen = cursor.isNull() ? nullptr : QGuiApplication::screenAt(cursor.center());
        const Toplevel *window = Toplevels::instance()->active();
        for (QScreen *s : QGuiApplication::screens())
            if (!screen && window && window->isOn(s, false))
                screen = s;
        if (const QWindow *own = QGuiApplication::focusWindow(); own && !screen) // such as the desktop
            screen = own->screen();
        if (!screen)
            screen = m_main;
        Preview::instance()->hideNow();
        const QWidget *field = QApplication::focusWidget(); // such as the search box. A new name on the desktop is in a popup, and Qt closes that.
        f->setGuest(QGuiApplication::focusWindow() && field && field->testAttribute(Qt::WA_InputMethodEnabled) && !QApplication::activePopupWidget());
        static_cast<ClipPanel *>(f->content())->reset();
        f->setPoint(ClipPanel::placeFor(cursor, Look::dock.beside(screen->geometry())));
        f->open(screen);
    });
}

// Every screen gets a taskbar and a wallpaper. Screens that show the same picture share them.
void Shell::updateScreens()
{
    QList<QScreen *> own;
    for (QScreen *s : QGuiApplication::screens()) {
        if (s->geometry().isEmpty() || s->name().isEmpty()) // Qt's stand-in while no screen is connected
            continue;
        connect(s, &QScreen::geometryChanged, &m_screensLater, qOverload<>(&QTimer::start), Qt::UniqueConnection);
        const QString key = QStringLiteral("screens/") + s->name();
        if (!Labw10::settings().contains(key)) // so that the settings file shows what can be set
            Labw10::settings().setValue(key, QString());
        if (std::none_of(own.cbegin(), own.cend(), [s](const QScreen *o) { return o->geometry() == s->geometry(); }))
            own << s;
    }
    for (QScreen *s : m_desks.keys())
        if (!own.contains(s))
            removeScreen(s);
    for (QScreen *s : std::as_const(own))
        if (!m_desks.contains(s)) {
            m_desks.insert(s, {nullptr, new DeskView(s), new Watermark(s)});
            m_desks[s].wallpaper->letFollow(m_desks[s].watermark);
            m_desks[s].wallpaper->show();
        }
    for (const Desk &d : std::as_const(m_desks))
        d.wallpaper->screensMoved();
    pickMain();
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
}

static bool barHidden() { return Labw10::settings().value(QStringLiteral("taskbar/hidden")).toBool(); }

// The main taskbar goes to the screen named in the settings, or else to the one at the top left of the layout.
void Shell::pickMain()
{
    const QString wanted = Labw10::settings().value(QStringLiteral("taskbar/screen")).toString();
    m_main = nullptr;
    QRect place;
    for (const QScreen *s : QGuiApplication::screens())
        if (s->name() == wanted)
            place = s->geometry(); // another screen with the same picture may stand for it
    const auto score = [&](const QScreen *s) { return s->name() == wanted || s->geometry() == place ? 2 : s->geometry().topLeft().isNull() ? 1 : 0; };
    for (QScreen *s : QGuiApplication::screens())
        if (m_desks.contains(s) && (!m_main || score(s) > score(m_main)))
            m_main = s;
    const bool everywhere = Labw10::settings().value(QStringLiteral("taskbar/everyScreen"), true).toBool();
    for (auto it = m_desks.begin(); it != m_desks.end(); ++it) {
        const bool main = it.key() == m_main, wanted = (main || everywhere) && !barHidden();
        if (it->bar && it->bar->isMain() == main && wanted)
            continue;
        delete std::exchange(it->bar, wanted ? new Taskbar(it.key(), main) : nullptr);
        if (it->bar)
            it->wallpaper->letFollow(it->bar);
    }
    DesktopIcons::instance()->arrange();
}

// A taskbar that hides itself leaves the whole screen. That of another program lies where ours would be.
QRect Shell::deskArea(QScreen *s) const { return (m_desks.value(s).bar || barHidden()) && !Look::dock.autoHide ? Look::dock.beside(s->geometry()) : s->geometry(); }

// All popups are built at the start, so that they open without delay.
void Shell::createPopups()
{
    const auto add = [this](Popup p, QWidget *content, Flyout::Place place, const char *scope) {
        m_popups[p] = new Flyout(content, place, QLatin1StringView(scope));
        connect(m_popups[p], &Flyout::openChanged, this, &Shell::openStateChanged);
    };
    add(Start, new StartMenu, Flyout::AtStart, "labw10-start");
    add(Search, new SearchPanel, Flyout::AtStart, "labw10-search");
    add(CalendarInfo, new Calendar, Flyout::AtTray, "labw10-calendar");
    add(NotificationList, new ActionCenter, Flyout::AtSide, "labw10-notifications");
    add(Volume, new VolumePanel, Flyout::AtTray, "labw10-volume");
    add(NetworkList, new NetworkPanel, Flyout::AtTray, "labw10-network");
    add(BatteryInfo, new BatteryPanel, Flyout::AtTray, "labw10-battery");
    add(BluetoothList, new BluetoothPanel, Flyout::AtTray, "labw10-bluetooth");
    connect(m_popups[BluetoothList], &Flyout::openChanged, Bluetooth::instance(), &Bluetooth::search);
    add(Overflow, new TrayOverflow, Flyout::AtAnchor, "labw10-overflow");
    add(Project, new ProjectPanel, Flyout::AtSide, "labw10-project");
    add(ClipboardList, new ClipPanel, Flyout::AtPoint, "labw10-clipboard");
    connect(m_popups[Search], &Flyout::openChanged, this, [this](bool open) { if (!open) searchInput()->setText({}); });
    connect(searchInput(), &QLineEdit::textEdited, this, [this] { // typed or pasted into the start menu, and so it takes its place
        if (isOpen(Start) && !isOpen(Search)) {
            prepareSearch(m_popups[Start]->screen());
            m_popups[Search]->open(m_popups[Start]->screen(), true);
        }
    });
}

bool Shell::isOpen(Popup p, const QScreen *screen) const
{
    return m_popups[p] && m_popups[p]->isOpen() && (!screen || m_popups[p]->screen() == screen);
}

bool Shell::anyOpen(const QScreen *screen) const
{
    for (int p = 0; p < PopupCount; ++p)
        if (isOpen(Popup(p), screen))
            return true;
    return false;
}

// The search begins after the start button, where the taskbar has the search box or its icon. Without a box there it brings one along.
void Shell::prepareSearch(QScreen *screen)
{
    const Taskbar *bar = m_desks.value(screen).bar;
    m_popups[Search]->setAnchor(Look::dock.start);
    static_cast<SearchPanel *>(m_popups[Search]->content())->reset(!bar || !bar->hasSearchBox());
}

void Shell::toggle(Popup p, QScreen *screen, int along)
{
    Flyout *f = m_popups[p];
    if (!f->isOpen()) {
        Preview::instance()->hideNow();
        switch (p) {
        case Start: static_cast<StartMenu *>(f->content())->reset(); break;
        case Search: prepareSearch(screen); break;
        case Volume: static_cast<VolumePanel *>(f->content())->reset(); break;
        case NetworkList: static_cast<NetworkPanel *>(f->content())->reset(); break;
        case NotificationList: setUnread(0); Backlight::instance()->refresh(); break;
        case BluetoothList: static_cast<BluetoothPanel *>(f->content())->reset(); break;
        case Overflow: f->setAnchor(along); break;
        case Project: static_cast<ProjectPanel *>(f->content())->reset(); break;
        default: break;
        }
    }
    f->toggle(screen);
}

bool Shell::takeTyping(QKeyEvent *e)
{
    const QString t = e->text();
    if ((t.isEmpty() || !t.at(0).isPrint() || e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) && !e->matches(QKeySequence::Paste))
        return false;
    QCoreApplication::sendEvent(searchInput(), e);
    return true;
}

// It belongs to the popup, because that is in a layer above the taskbar and would cover it.
void Shell::searchBoxMenu(const QPoint &pointer) { Look::textMenu(searchInput(), m_popups[isOpen(Search) ? Search : Start]->content(), pointer); }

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

void Shell::openSettings(const QString &page)
{
    QProcess::startDetached(QStringLiteral("labw10-settings"), page.isEmpty() ? QStringList() : QStringList{page});
}

QString Shell::Picture() { return Background::instance()->scene().file; }
QVariantList Shell::TrayIcons(int size) { return Tray::instance()->list(size); }

// The pipe belongs to the message, so this needs one of its own.
static int copyOf(const QDBusUnixFileDescriptor &pipe) { return fcntl(pipe.fileDescriptor(), F_DUPFD_CLOEXEC, 3); }

QList<uint> Shell::Snips() { return ::Snips::instance()->numbers(); }
void Shell::SnipPicture(uint number, const QDBusUnixFileDescriptor &pipe)
{
    if (const int fd = copyOf(pipe); fd >= 0)
        ::Snips::instance()->write(number, fd);
}
void Shell::SetSnip(uint number, const QDBusUnixFileDescriptor &pipe)
{
    if (const int fd = copyOf(pipe); fd >= 0)
        ::Snips::instance()->change(number, fd);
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
    else if (c == u"battery") toggle(BatteryInfo, m_main);
    else if (c == u"project") isOpen(Project) ? static_cast<ProjectPanel *>(m_popups[Project]->content())->next() : toggle(Project, m_main);
    else if (c == u"clipboard") showClipboard();
    else if (c == u"clear-clipboard") {
        ClipHistory::instance()->clear();
        Clipboard::instance()->clear();
    }
    else if (c == u"volume-up") Audio::instance()->setPercent(Audio::instance()->percent() + 2);
    else if (c == u"volume-down") Audio::instance()->setPercent(Audio::instance()->percent() - 2);
    else if (c == u"volume-mute") Audio::instance()->setMuted(!Audio::instance()->muted());
    else if (c == u"brightness-up") Backlight::instance()->setPercent(Backlight::instance()->percent() + 10);
    else if (c == u"brightness-down") Backlight::instance()->setPercent(Backlight::instance()->percent() - 10);
    else if (c.startsWith(u"night-light-preview ")) WarmScreens::instance()->preview(c.section(u' ', 1).toInt());
    else if (const QString word = c.section(u' ', 0, 0); word == u"add-display" || word == u"remove-display") {
        VirtualDisplays::Done done = [](bool) {};
        if (calledFromDBus()) { // a script goes on only when it is there
            setDelayedReply(true);
            done = [m = message()](bool ok) { QDBusConnection::sessionBus().send(ok ? m.createReply(true) : m.createErrorReply(QDBusError::Failed, tr("labwc did not do it."))); };
        }
        Idle::lightScreens(true); // labwc would tell every program that dark ones are off
        m_standby->refresh(true);
        (word == u"add-display" ? VirtualDisplays::add : VirtualDisplays::remove)(c.section(u' ', 1), done);
    }
    else if (c == u"desktop") Toplevels::instance()->toggleShowDesktop();
    else if (c == u"settings") openSettings();
    else if (c == u"files") Apps::start({QStringLiteral("pcmanfm-qt")});
    else if (c == u"lock") Power::lock();
    else if (c.startsWith(u"activate ")) { // brings the windows of a program to the front
        for (Toplevel *w : Toplevels::instance()->windows())
            if (w->appId == c.section(u' ', 1))
                w->activate();
    } else if (c.startsWith(u"arrived ")) { // new files in a folder: its address, and their names with "/" between them
        QByteArrayList names;
        for (const QByteArray &n : c.section(u' ', 2).toLatin1().split('/'))
            if (!n.isEmpty())
                names << QByteArray::fromPercentEncoding(n);
        if (FileClip::fileOf(c.section(u' ', 1, 1).toLatin1()) == QFile::encodeName(DeskItems::folder()))
            DesktopIcons::instance()->arrived(names);
    } else if (c == u"snip" || c.startsWith(u"snip "))
        return SnipTool::instance()->run(c.section(u' ', 1));
    else if (c == u"screenshot")
        SnipTool::instance()->saveScreens();
    else
        return false;
    return true;
}
