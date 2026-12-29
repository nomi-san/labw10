// SPDX-License-Identifier: GPL-2.0-or-later
#include "lockscreen.h"
#include "check.h"
#include "common/backdrop.h"
#include "common/battery.h"
#include "common/bluetoothswitch.h"
#include "common/clockwatch.h"
#include "common/data.h"
#include "common/effects.h"
#include "common/login.h"
#include "common/outputs.h"
#include "common/screens.h"
#include "common/warmscreens.h"
#include "lockwindow.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLocale>
#include <QProcess>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTime>
#include <fcntl.h>
#include <unistd.h>

static const auto login = QStringLiteral("org.freedesktop.login1");
static const auto manager = QStringLiteral("org.freedesktop.login1.Manager");
static const auto session = QStringLiteral("org.freedesktop.login1.Session");

static QDBusMessage ask(const QString &method)
{
    return QDBusMessage::createMethodCall(login, QStringLiteral("/org/freedesktop/login1"), manager, method);
}

// Who signed in last, and which desktop everybody used last, for the next time the login screen comes
static QString remembered(const QString &what) { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/") + what; }
static QString lastUserFile() { return remembered(QStringLiteral("last-user")); }
static QString lastDesktopFile(const QString &user) { return remembered(QStringLiteral("desktop-") + user); }
static QString firstLine(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readLine()).trimmed() : QString();
}

LockScreen::LockScreen(int ready, bool login) : m_login(login), m_users(login ? User::all() : QList<User>{User::current()}), m_ready(ready)
{
    if (m_login) { // look like the desktop of the user who was here last
        const QString last = firstLine(lastUserFile());
        for (int i = 0; i < m_users.size(); ++i)
            if (m_users[i].name == last)
                m_user = i;
        const QString settings = m_users.isEmpty() ? QString() : Labw10::loginFolder(m_users[m_user].name) + QStringLiteral("/labw10.conf");
        if (QFileInfo(settings).isFile())
            qputenv("LABW10_SETTINGS", QFile::encodeName(settings));
        if (const QString l = Labw10::settings().value(QStringLiteral("clock/language")).toString(); !l.isEmpty())
            QLocale::setDefault(QLocale(l));
        Labw10::setUpScreens(); // the desktop does this for the lock screen
        Labw10::awaitScreens();
        WarmScreens::instance()->refresh(); // and this too
        if (const QList<Desktop> all = Desktop::all(); all.size() > 1)
            m_desktops = all;
        recallDesktop();
        // The start of the computer may have switched it on again. Other desktops care about that themselves.
        if (!m_desktop && Labw10::settings().value(QStringLiteral("bluetooth/off")).toBool())
            Labw10::blockBluetooth(true);
    }

    for (QVariantAnimation *a : {&m_move, &m_clock}) {
        a->setStartValue(0.0);
        a->setEndValue(1.0);
    }
    connect(&m_move, &QVariantAnimation::valueChanged, this, &LockScreen::updateAll);
    connect(&m_clock, &QVariantAnimation::valueChanged, this, [this] { if (m_main) m_main->updateClock(); });
    m_move.setDuration(Effects::time(Effects::Motion, 500));
    m_clock.setDuration(Effects::time(Effects::Motion, 300));
    m_minute.setSingleShot(true);
    connect(ClockWatch::instance(), &ClockWatch::set, &m_minute, [this] { m_minute.start(0); });
    connect(&m_minute, &QTimer::timeout, this, [this] {
        m_minute.start(60000 - QTime::currentTime().msecsSinceStartOfDay() % 60000 + 20);
        updateAll();
    });
    m_idle.setSingleShot(true);
    m_idle.setInterval(60000);
    connect(&m_idle, &QTimer::timeout, this, [this] { m_state == Checking ? m_idle.start() : close(); });
    connect(&m_blink, &QTimer::timeout, this, [this] {
        m_caret = !m_caret;
        if (m_main)
            m_main->updateMiddle();
    });
    connect(&m_frame, &QTimer::timeout, this, [this] { if (m_main) m_main->updateMiddle(); });
    connect(&m_caps, &CapsLock::changed, this, &LockScreen::updateAll);
    connect(&m_network, &NetworkState::changed, this, &LockScreen::updateAll);
    connect(Battery::instance(), &Battery::changed, this, &LockScreen::updateAll);
}

LockScreen::~LockScreen() { qDeleteAll(m_windows); }

bool LockScreen::start()
{
    if (m_users.isEmpty())
        return false;
    m_pictureOnSignIn = Labw10::settings().value(QStringLiteral("lock/pictureOnSignIn"), true).toBool();
    m_file = Backdrop::lockPicture();
    prepare();
    connect(&m_session, &SessionLock::refused, this, [] { QCoreApplication::exit(AlreadyLocked); });
    connect(&m_session, &SessionLock::locked, this, [this] {
        setLockedHint(true);
        QTimer::singleShot(800, this, &LockScreen::painted); // in case no screen is switched on
    });
    if (!m_session.lock())
        return false;
    for (QScreen *s : QGuiApplication::screens())
        addScreen(s);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &LockScreen::addScreen);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &LockScreen::removeScreen);
    m_minute.start(0);
    m_clock.start();
    connect(&m_unused, &Idle::began, this, [] { if (!Idle::isVirtualComputer()) Idle::lightScreens(false); });
    connect(&m_unused, &Idle::ended, this, [] { Idle::lightScreens(true); });
    connect(qGuiApp, &QGuiApplication::screenAdded, this, [this] { if (m_unused.isIdle()) countAgain(); }); // a new one is lit from the start
    countAgain();
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(login, QStringLiteral("/org/freedesktop/login1"), manager, QStringLiteral("PrepareForSleep"), this, SLOT(prepareForSleep(bool)));
    if (m_login)
        return true;

    QDBusMessage m = ask(QStringLiteral("GetSessionByPID"));
    m << uint(0);
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        if (const QDBusPendingReply<QDBusObjectPath> r = *w; r.isValid()) // loginctl unlock-session
            QDBusConnection::systemBus().connect(login, r.value().path(), session, QStringLiteral("Unlock"), this, SLOT(unlock()));
    });
    return true;
}

// Everything slow before the lock begins. After that, labwc waits only 100 ms for the windows until it turns the screens black.
void LockScreen::prepare()
{
    const auto screens = QGuiApplication::screens();
    for (const QScreen *s : screens)
        LockWindow::readFonts(s->size().width());
    if (m_file.isEmpty() || std::all_of(screens.begin(), screens.end(), [](const QScreen *s) { return s->name().isEmpty(); }))
        return;
    Labw10::awaitScreens(); // for their size in pixels
    for (const ScreenInfo &s : Outputs::instance()->screens())
        if (s.now.on)
            m_pictures[s.name] = picture(s.name, pixelsOf(s.name));
}

QSize LockScreen::pixelsOf(const QString &screen) const
{
    const ScreenInfo *s = Outputs::instance()->find(screen);
    return !s || !s->now.on ? QSize() : s->now.turn & 1 ? s->now.size.transposed() : s->now.size;
}

// A copy of the result stays in a file, so usually this takes 10 ms and not a quarter of a second.
QPixmap LockScreen::picture(const QString &screen, const QSize &pixels)
{
    if (const QPixmap ready = m_pictures.take(screen); ready.size() == pixels)
        return ready;
    if (m_file.isEmpty() || pixels.isEmpty())
        return {};
    return QPixmap::fromImage(Backdrop::paintKept({m_file, Backdrop::Fill, QColor(0x00, 0x4e, 0x8c), LockWindow::clockDark}, pixels, QRect(QPoint(), pixels), QStringLiteral("lock-") + screen));
}

// Without keyboard and mouse the screens go dark after a minute here, as in Windows.
void LockScreen::countAgain()
{
    if (m_unused.isIdle())
        Idle::lightScreens(true);
    m_unused.setTime(60000);
}

// Tells the program that waits for the lock. Called when the windows were drawn, so nothing of the desktop is visible any more.
void LockScreen::painted()
{
    if (m_ready < 0 || !m_session.isLocked())
        return;
    QTimer::singleShot(50, this, [fd = std::exchange(m_ready, -1)] {
        [[maybe_unused]] const ssize_t n = write(fd, "L", 1);
        ::close(fd);
    });
}

void LockScreen::setLockedHint(bool locked)
{
    if (m_login)
        return;
    QDBusMessage m = QDBusMessage::createMethodCall(login, QStringLiteral("/org/freedesktop/login1/session/auto"), session, QStringLiteral("SetLockedHint"));
    m << locked;
    if (locked)
        QDBusConnection::systemBus().asyncCall(m);
    else
        QDBusConnection::systemBus().call(m, QDBus::Block, 300); // this program ends right after it
}

void LockScreen::unlock()
{
    if (!m_session.isLocked() || m_login) // ending now would leave a covered screen without a lock screen
        return;
    if (m_unused.isIdle())
        Idle::lightScreens(true);
    m_session.unlock();
    setLockedHint(false);
    QCoreApplication::exit(Unlocked);
}

void LockScreen::prepareForSleep(bool sleeping)
{
    if (sleeping)
        return close();
    m_minute.start(0); // the clock is wrong after waking up
    countAgain();
}

// ------------------------------------------------------------------------------------------------- screens

void LockScreen::addScreen(QScreen *screen)
{
    if (screen->geometry().isEmpty() || screen->name().isEmpty()) // Qt's stand-in while no screen is connected
        return;
    auto *w = new LockWindow(this);
    m_windows.insert(screen, w);
    m_session.cover(w, screen);
    pickMain();
}

void LockScreen::removeScreen(QScreen *screen)
{
    LockWindow *w = m_windows.take(screen);
    if (m_main == w)
        m_main = nullptr;
    delete w;
    pickMain();
}

// The same screen as for the main taskbar: the one from the settings, or else the one at the top left
void LockScreen::pickMain()
{
    if (m_main)
        return;
    const QString wanted = Labw10::settings().value(QStringLiteral("taskbar/screen")).toString();
    const auto score = [&](const QScreen *s) { return s->name() == wanted ? 2 : s->geometry().topLeft().isNull() ? 1 : 0; };
    const QScreen *best = nullptr;
    for (QScreen *s : m_windows.keys())
        if (!best || score(s) > score(best))
            best = s;
    m_main = best ? m_windows.value(const_cast<QScreen *>(best)) : nullptr;
    updateAll();
}

void LockScreen::moveTo(LockWindow *window)
{
    m_main = window;
    updateAll();
}

void LockScreen::updateAll()
{
    for (LockWindow *w : std::as_const(m_windows))
        w->update();
}

// ------------------------------------------------------------------------------------------------- pages

void LockScreen::open()
{
    m_caps.listen();
    if (std::exchange(m_open, true))
        return;
    m_move.setDirection(QAbstractAnimation::Forward);
    m_move.start();
    m_caret = true;
    m_blink.start(530);
    m_idle.start();
    askForChoices();
}

void LockScreen::close()
{
    if (!std::exchange(m_open, false))
        return;
    dismissMenu();
    cancel();
    m_secret.clear();
    m_selected = m_byKeyboard = false;
    m_blink.stop();
    m_idle.stop();
    m_move.setDirection(QAbstractAnimation::Backward);
    m_move.start();
    m_clock.start();
}

// Back to the password box. A check that is still running does not count any more.
void LockScreen::cancel()
{
    if (m_check && m_check->state() == QProcess::NotRunning)
        delete m_check.data(); // it was still waiting for its turn
    else if (m_check)
        m_check->kill();
    m_check.clear();
    m_state = Typing;
    m_focus = Field;
    m_frame.stop();
    updateAll();
}

void LockScreen::tell(const QString &message)
{
    m_message = message;
    m_state = Telling;
    m_focus = Ok;
    m_frame.stop();
    updateAll();
}

void LockScreen::insert(const QString &text)
{
    if (m_state == Checking)
        return;
    if (m_state == Telling)
        activate(Ok);
    if (m_selected)
        m_secret.clear();
    m_selected = false;
    m_focus = Field;
    m_secret.add(text);
    m_caret = true;
    m_blink.start();
    updateAll();
}

void LockScreen::nextFocus(int step)
{
    QList<Item> order = m_state == Typing ? QList<Item>{Field, Submit} : m_state == Telling ? QList<Item>{Ok} : QList<Item>();
    if (m_users.size() > 1 && !order.isEmpty())
        order << List;
    if (!m_desktops.isEmpty() && !order.isEmpty())
        order << Switch;
    if (!m_choices.isEmpty())
        order << Power;
    if (order.isEmpty())
        return;
    m_focus = order[(order.indexOf(m_focus) + step + order.size()) % order.size()];
    m_byKeyboard = true;
    updateAll();
}

void LockScreen::key(QKeyEvent *e)
{
    const int k = e->key();
    // Shift, Caps Lock and the like do nothing alone, and neither do the keys for the volume or the brightness
    if ((k >= Qt::Key_Shift && k <= Qt::Key_ScrollLock) || (k >= Qt::Key_Super_L && k <= Qt::Key_Hyper_R) || k == Qt::Key_AltGr || (k >= Qt::Key_Back && k < Qt::Key_MediaLast) || k == Qt::Key_unknown)
        return m_caps.listen();
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
    const QString text = ctrl || e->modifiers() & (Qt::AltModifier | Qt::MetaModifier) ? QString() : e->text();
    const bool letter = !text.isEmpty() && text[0].isPrint();
    if (!m_open) {
        if (k == Qt::Key_Escape)
            return;
        open();
        if (letter && k != Qt::Key_Space) // the first letter of the password is not lost
            insert(text);
        return;
    }
    busy();
    const bool enter = k == Qt::Key_Return || k == Qt::Key_Enter;
    if (m_question >= 0 || m_menu) {
        if (k == Qt::Key_Escape)
            dismissMenu();
        else if (m_question >= 0 && (enter || k == Qt::Key_Space))
            activate(Anyway);
        else if (m_menu && (enter || k == Qt::Key_Space) && m_choice >= 0)
            activate((m_menu == PowerMenu ? Choices : Desktops) + m_choice);
        else if (m_menu && (k == Qt::Key_Down || k == Qt::Key_Up || k == Qt::Key_Tab || k == Qt::Key_Backtab)) {
            const int n = int(m_menu == PowerMenu ? m_choices.size() : m_desktops.size()), step = k == Qt::Key_Down || k == Qt::Key_Tab ? 1 : -1;
            m_choice = m_choice < 0 ? (step > 0 ? 0 : n - 1) : (m_choice + step + n) % n;
            updateAll();
        }
        return;
    }
    if (m_focus == List && (k == Qt::Key_Up || k == Qt::Key_Down)) {
        selectUser(qBound(0, m_user + (k == Qt::Key_Down ? 1 : -1), int(m_users.size()) - 1));
        m_focus = List;
        updateAll();
    } else if (k == Qt::Key_Escape) {
        m_state == Checking ? cancel() : close();
    } else if (k == Qt::Key_Tab || k == Qt::Key_Backtab) {
        nextFocus(k == Qt::Key_Tab ? 1 : -1);
    } else if (enter || (k == Qt::Key_Space && m_focus != Field)) {
        activate(m_focus == Field ? Submit : m_focus);
    } else if (m_state == Typing && (k == Qt::Key_Backspace || k == Qt::Key_Delete)) {
        if (ctrl || m_selected)
            m_secret.clear();
        else if (k == Qt::Key_Backspace)
            m_secret.chop();
        m_selected = false;
        insert({});
    } else if (m_state == Typing && ctrl && k == Qt::Key_A) {
        m_selected = m_secret.length() > 0;
        updateAll();
    } else if (letter) {
        insert(text);
    }
}

void LockScreen::activate(int item)
{
    if (item != Power && item != Switch && item != Anyway && (item < Choices || item >= Users))
        dismissMenu();
    switch (item) {
    case Nothing: break;
    case Field: m_focus = Field; m_selected = false; break;
    case Eye: break;
    case Submit: submit(); break;
    case Ok: cancel(); break;
    case List: m_focus = Field; break;
    case Power:
        m_question = -1;
        m_menu = m_menu == PowerMenu ? NoMenu : PowerMenu;
        m_choice = m_menu && m_byKeyboard ? 0 : -1;
        break;
    case Switch:
        m_question = -1;
        m_menu = m_menu == DesktopMenu ? NoMenu : DesktopMenu;
        m_choice = m_menu && m_byKeyboard ? m_desktop : -1;
        break;
    case Anyway: choose(m_question, true); break;
    default:
        if (item >= Users) {
            selectUser(item - Users);
        } else if (item >= Desktops) {
            m_desktop = qBound(0, item - Desktops, int(m_desktops.size()) - 1);
            m_focus = Field;
            dismissMenu();
        } else {
            choose(item - Choices, false);
        }
        break;
    }
    updateAll();
}

// ------------------------------------------------------------------------------------------------- the password

void LockScreen::submit()
{
    int pipe[2];
    if (m_state != Typing || pipe2(pipe, O_CLOEXEC))
        return;
    m_secret.write(pipe[1]);
    m_secret.clear();
    ::close(pipe[1]);
    m_selected = false;
    m_message.clear();
    m_state = Checking;
    m_waiting.start();
    m_frame.start(16);
    // PAM can take seconds, and its modules are not ours. So another process asks it, and only one exit code unlocks.
    auto *p = new QProcess(this);
    m_check = p;
    connect(p, &QObject::destroyed, [fd = pipe[0]] { ::close(fd); });
    p->setChildProcessModifier([fd = pipe[0]] { dup2(fd, STDIN_FILENO); });
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
        while (p->canReadLine())
            m_message = QString::fromLocal8Bit(p->readLine()).trimmed();
        updateAll();
    });
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        if (m_check == p)
            checked(status == QProcess::NormalExit && code == rightPassword);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            p->deleteLater();
            tell(tr("The password cannot be checked: %1").arg(p->errorString()));
        }
    });
    const QString desktop = m_desktops.isEmpty() ? QString() : m_desktops[m_desktop].id;
    const auto ask = [p, arguments = m_login ? QStringList{QStringLiteral("--sign-in"), m_users[m_user].name, desktop} : QStringList{QStringLiteral("--check")}] {
        p->start(QStringLiteral("/proc/self/exe"), arguments);
    };
    // A wrong password is told at once. After a few of them each one has to wait before it is tried, so that nobody can try many.
    if (++m_tries <= 5)
        ask();
    else
        QTimer::singleShot(2000, p, ask);
}

void LockScreen::checked(bool right)
{
    m_check.clear();
    if (right)
        return m_login ? signedIn() : unlock();
    tell(m_message.isEmpty() ? tr("The password is incorrect. Try again.") : m_message);
}

// The desktop starts as soon as this program and labwc have ended. labw10-session looks for the file in the runtime folder, to
// tell this from a login screen that did not work.
void LockScreen::signedIn()
{
    const QString user = m_users[m_user].name, desktop = m_desktops.isEmpty() ? QString() : m_desktops[m_desktop].id;
    const QPair<QString, QString> notes[] = {{lastUserFile(), user}, {lastDesktopFile(user), desktop}, {qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/labw10-signed-in"), user}};
    for (const auto &[name, text] : notes) {
        QDir().mkpath(name.section(u'/', 0, -2));
        QFile f(name);
        if (!text.isEmpty() && f.open(QIODevice::WriteOnly))
            f.write(text.toUtf8());
    }
    QCoreApplication::exit(0);
}

void LockScreen::selectUser(int index)
{
    if (index < 0 || index >= m_users.size() || m_state == Checking)
        return;
    if (std::exchange(m_user, index) != index) {
        m_secret.clear();
        recallDesktop();
    }
    m_selected = false;
    cancel();
}

// Everybody starts with the desktop that they used last.
void LockScreen::recallDesktop()
{
    m_desktop = 0;
    const QString last = m_desktops.isEmpty() ? QString() : firstLine(lastDesktopFile(m_users[m_user].name));
    for (int i = 0; i < m_desktops.size(); ++i)
        if (m_desktops[i].id == last)
            m_desktop = i;
}

// ------------------------------------------------------------------------------------------------- the menus

void LockScreen::dismissMenu()
{
    if (!m_menu && m_question < 0)
        return;
    m_menu = NoMenu;
    m_choice = m_question = -1;
    updateAll();
}

// Only what this user may do without another password gets into the menu.
void LockScreen::askForChoices()
{
    if (m_login) { // is somebody else still signed in, at this computer or over the network?
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask(QStringLiteral("ListSessionsEx"))), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            w->deleteLater();
            m_othersHere = w->isError();
            if (w->isError())
                return;
            const auto list = w->reply().arguments().value(0).value<QDBusArgument>();
            for (list.beginArray(); !list.atEnd();) {
                QString id, name, seat, kind, terminal;
                uint uid, process;
                bool idle;
                qulonglong since;
                QDBusObjectPath path;
                list.beginStructure();
                list >> id >> uid >> name >> seat >> process >> kind >> terminal >> idle >> since >> path;
                list.endStructure();
                m_othersHere |= kind.startsWith(u"user");
            }
            list.endArray();
        });
    }
    static const Choice all[] = {
        {tr("Sleep"), QStringLiteral("Suspend"), {}, {}},
        {tr("Shut down"), QStringLiteral("PowerOff"), tr("Someone else is still using this PC. If you shut down now, they could lose unsaved work."), tr("Shut down anyway")},
        {tr("Restart"), QStringLiteral("Reboot"), tr("Someone else is still using this PC. If you restart now, they could lose unsaved work."), tr("Restart anyway")},
    };
    for (size_t i = 0; i < std::size(all); ++i) {
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask(QStringLiteral("Can") + all[i].method)), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, i] {
            w->deleteLater();
            const QDBusPendingReply<QString> r = *w;
            m_allowed.setBit(i, r.isValid() && r.value() == u"yes");
            if (m_menu == PowerMenu || m_question >= 0) // it must not change while somebody points at it
                return;
            m_choices.clear();
            for (size_t k = 0; k < std::size(all); ++k)
                if (m_allowed.testBit(k))
                    m_choices << all[k];
            updateAll();
        });
    }
}

void LockScreen::choose(int index, bool confirmed)
{
    if (index < 0 || index >= m_choices.size())
        return;
    const Choice c = m_choices[index];
    dismissMenu();
    if (!c.warning.isEmpty() && !confirmed && m_othersHere) {
        m_question = index;
        return;
    }
    QDBusMessage m = ask(c.method);
    m << false; // nobody could answer another question now
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        if (w->isError() && m_open)
            tell(w->error().message());
    });
}
