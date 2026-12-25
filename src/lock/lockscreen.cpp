// SPDX-License-Identifier: GPL-2.0-or-later
#include "lockscreen.h"
#include "check.h"
#include "common/battery.h"
#include "common/data.h"
#include "lockwindow.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QGuiApplication>
#include <QImageReader>
#include <QKeyEvent>
#include <QProcess>
#include <QScreen>
#include <QSettings>
#include <QTime>
#include <fcntl.h>
#include <pwd.h>
#include <unistd.h>

static const auto login = QStringLiteral("org.freedesktop.login1");
static const auto manager = QStringLiteral("org.freedesktop.login1.Manager");
static const auto session = QStringLiteral("org.freedesktop.login1.Session");

static QDBusMessage ask(const QString &method)
{
    return QDBusMessage::createMethodCall(login, QStringLiteral("/org/freedesktop/login1"), manager, method);
}

// The picture of the lock screen, which is not the one of the desktop
static QImage loadPicture()
{
    QString file = Labw10::settings().value(QStringLiteral("lock/wallpaper")).toString();
    if (file.startsWith(u"~/"))
        file.replace(0, 1, QDir::homePath());
    QImageReader r(file.isEmpty() ? Labw10::dataPath(QStringLiteral("lockscreen.jpg")) : file);
    r.setAutoTransform(true);
    return r.read();
}

LockScreen::LockScreen(int ready) : m_ready(ready)
{
    const passwd *user = getpwuid(getuid());
    m_userName = user ? QString::fromLocal8Bit(user->pw_gecos).section(u',', 0, 0) : QString();
    if (m_userName.isEmpty() && user)
        m_userName = QString::fromLocal8Bit(user->pw_name);
    for (const QString &f : {QDir::homePath() + QStringLiteral("/.face"), QStringLiteral("/var/lib/AccountsService/icons/") + (user ? QString::fromLocal8Bit(user->pw_name) : QString())})
        if (m_face.isNull())
            m_face = QImageReader(f).read();

    for (QVariantAnimation *a : {&m_move, &m_clock}) {
        a->setStartValue(0.0);
        a->setEndValue(1.0);
        connect(a, &QVariantAnimation::valueChanged, this, &LockScreen::updateAll);
    }
    m_move.setDuration(500);
    m_clock.setDuration(300);
    m_minute.setSingleShot(true);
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
    m_blurs = Labw10::settings().value(QStringLiteral("lock/blur"), true).toBool();
    m_picture = loadPicture(); // before locking, so that the screen does not turn black in between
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

    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(login, QStringLiteral("/org/freedesktop/login1"), manager, QStringLiteral("PrepareForSleep"), this, SLOT(prepareForSleep(bool)));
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
    QDBusMessage m = QDBusMessage::createMethodCall(login, QStringLiteral("/org/freedesktop/login1/session/auto"), session, QStringLiteral("SetLockedHint"));
    m << locked;
    if (locked)
        QDBusConnection::systemBus().asyncCall(m);
    else
        QDBusConnection::systemBus().call(m, QDBus::Block, 300); // this program ends right after it
}

void LockScreen::unlock()
{
    if (!m_session.isLocked()) // ending now would leave a covered screen without a lock screen
        return;
    m_session.unlock();
    setLockedHint(false);
    QCoreApplication::exit(Unlocked);
}

void LockScreen::prepareForSleep(bool sleeping)
{
    if (sleeping)
        close();
    else
        m_minute.start(0); // the clock is wrong after waking up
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
    if (m_check)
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
            activate(Choices + m_choice);
        else if (m_menu && (k == Qt::Key_Down || k == Qt::Key_Up || k == Qt::Key_Tab || k == Qt::Key_Backtab)) {
            const int n = int(m_choices.size()), step = k == Qt::Key_Down || k == Qt::Key_Tab ? 1 : -1;
            m_choice = m_choice < 0 ? (step > 0 ? 0 : n - 1) : (m_choice + step + n) % n;
            updateAll();
        }
        return;
    }
    if (k == Qt::Key_Escape) {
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
    if (item != Power && item != Anyway && item < Choices)
        dismissMenu();
    switch (item) {
    case Nothing: break;
    case Field: m_focus = Field; m_selected = false; break;
    case Eye: break;
    case Submit: submit(); break;
    case Ok: cancel(); break;
    case Power:
        m_question = -1;
        m_menu = !m_menu;
        m_choice = m_menu && m_byKeyboard ? 0 : -1;
        break;
    case Anyway: choose(m_question, true); break;
    default: choose(item - Choices, false); break;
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
    p->start(QStringLiteral("/proc/self/exe"), {QStringLiteral("--check")});
    ::close(pipe[0]);
}

void LockScreen::checked(bool right)
{
    m_check.clear();
    if (right)
        return unlock();
    tell(m_message.isEmpty() ? tr("The password is incorrect. Try again.") : m_message);
}

// ------------------------------------------------------------------------------------------------- the power menu

void LockScreen::dismissMenu()
{
    if (!m_menu && m_question < 0)
        return;
    m_menu = false;
    m_choice = m_question = -1;
    updateAll();
}

// Only what this user may do without another password gets into the menu.
void LockScreen::askForChoices()
{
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
            if (m_menu || m_question >= 0) // it must not change while somebody points at it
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
    if (!c.warning.isEmpty() && !confirmed) {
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
