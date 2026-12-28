// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/capslock.h"
#include "common/idle.h"
#include "common/users.h"
#include "desktops.h"
#include "networkstate.h"
#include "secret.h"
#include "sessionlock.h"

#include <QBitArray>
#include <QElapsedTimer>
#include <QHash>
#include <QPixmap>
#include <QPointer>
#include <QTimer>
#include <QVariantAnimation>

class LockWindow;
class QKeyEvent;
class QProcess;

// What the lock screen does. It has two pages, like Windows: the clock, and behind it the sign-in page with the password.
// How they look is in LockWindow. It is also the login screen: then it signs one of the users in instead of unlocking.
class LockScreen : public QObject
{
    Q_OBJECT
public:
    enum Result { Unlocked = 77, CannotLock, AlreadyLocked }; // exit codes. Any other one means that it crashed.
    enum State { Typing, Checking, Telling }; // the sign-in page shows the password box, the waiting ring or a message
    // Everything on the sign-in page that reacts to the mouse or gets the focus. Choices + 1 is the second entry of the power menu,
    // Desktops + 1 the second desktop, Users + 1 the second user in the list, and so on.
    enum Item { Nothing, Field, Eye, Submit, Ok, Power, Anyway, List, Switch, Choices, Desktops = 50, Users = 100 };
    enum Menu { NoMenu, PowerMenu, DesktopMenu };
    struct Choice { QString text, method, warning, anyway; };

    // A byte is written to the file ready as soon as the screen is locked.
    LockScreen(int ready, bool login);
    ~LockScreen() override;
    bool start();

    LockWindow *main() const { return m_main; } // the window with the clock and the password. The others show the picture only.
    void moveTo(LockWindow *window);
    QSize pixelsOf(const QString &screen) const; // what the screen really has. Null: unknown
    QPixmap picture(const QString &screen, const QSize &pixels); // behind everything on this screen. Null: there is only a colour
    bool pictureOnSignIn() const { return m_pictureOnSignIn; }
    const QList<User> &users() const { return m_users; } // more than one only on the login screen
    int user() const { return m_user; } // the one whose password is asked for
    const QList<Desktop> &desktops() const { return m_desktops; } // the ones to choose from. Empty if there is only labw10.
    int desktop() const { return m_desktop; } // the one that starts after signing in
    const NetworkState &network() const { return m_network; }

    bool isOpen() const { return m_open; }
    qreal progress() const { return m_move.currentValue().toReal(); } // 0 is the clock, 1 the sign-in page
    qreal clockProgress() const { return m_clock.currentValue().toReal(); } // of the clock that fades in
    State state() const { return m_state; }
    QString message() const { return m_message; }
    qint64 waited() const { return m_waiting.elapsed(); }
    const Secret &secret() const { return m_secret; }
    bool isSelected() const { return m_selected; }
    bool caretVisible() const { return m_caret; }
    bool capsLock() const { return m_caps.isOn(); }
    const QList<Choice> &choices() const { return m_choices; }
    Menu menu() const { return m_menu; }
    int choice() const { return m_choice; } // the entry reached with the arrow keys, or -1
    const Choice *question() const { return m_question >= 0 ? &m_choices[m_question] : nullptr; }
    Item focus() const { return m_focus; }
    bool showsFocus() const { return m_byKeyboard; }

    void open();
    void close();
    void key(QKeyEvent *e);
    void insert(const QString &text);
    void activate(int item);
    void dismissMenu();
    void busy() { m_idle.start(); } // the user is still there
    void painted();

private Q_SLOTS:
    void prepareForSleep(bool sleeping);
    void unlock();

private:
    void prepare();
    void addScreen(QScreen *screen);
    void removeScreen(QScreen *screen);
    void pickMain();
    void updateAll();
    void submit();
    void cancel();
    void checked(bool right);
    void tell(const QString &message);
    void askForChoices();
    void choose(int index, bool confirmed);
    void nextFocus(int step);
    void setLockedHint(bool locked);
    void countAgain();
    void selectUser(int index);
    void recallDesktop();
    void signedIn();

    const bool m_login;
    QList<User> m_users;
    QList<Desktop> m_desktops;
    int m_user = 0, m_desktop = 0;
    SessionLock m_session;
    NetworkState m_network;
    CapsLock m_caps;
    Secret m_secret;
    QHash<QScreen *, LockWindow *> m_windows;
    LockWindow *m_main = nullptr;
    QString m_file; // of the picture
    QHash<QString, QPixmap> m_pictures; // for each screen, until its window takes it
    QString m_message;
    QVariantAnimation m_move, m_clock;
    QTimer m_minute, m_idle, m_blink, m_frame;
    Idle m_unused; // the computer
    QElapsedTimer m_waiting;
    QPointer<QProcess> m_check;
    QList<Choice> m_choices;
    QBitArray m_allowed{3};
    State m_state = Typing;
    Item m_focus = Field;
    Menu m_menu = NoMenu;
    int m_choice = -1, m_question = -1, m_ready, m_tries = 0;
    bool m_othersHere = true, m_pictureOnSignIn = true, m_open = false, m_selected = false, m_caret = true, m_byKeyboard = false;
};
