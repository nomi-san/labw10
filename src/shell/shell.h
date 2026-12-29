// SPDX-License-Identifier: GPL-2.0-or-later
// Ties the parts together: which popups are open, what was typed into the search box, and the commands
// that key bindings send with "labw10-shell <command>".
#pragma once
#include <QDBusContext>
#include <QDBusUnixFileDescriptor>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantList>

class DeskView;
class Flyout;
class QKeyEvent;
class QScreen;
class Standby;
class Taskbar;
class Watermark;

class Shell : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.labw10.Shell")
public:
    static Shell *instance();
    void start();

    enum Popup { Start, Search, CalendarInfo, NotificationList, Volume, NetworkList, BatteryInfo, BluetoothList, Overflow, Project, ClipboardList, PopupCount };
    // "along" matters only for Overflow. It is the place of its arrow on the taskbar.
    void toggle(Popup popup, QScreen *screen, int along = 0);
    bool isOpen(Popup popup, const QScreen *screen = nullptr) const; // on that screen, or on any
    bool anyOpen(const QScreen *screen) const;
    // The screen with the main taskbar, where the key bindings open popups and notifications appear.
    QScreen *mainScreen() const { return m_main; }
    QRect deskArea(QScreen *screen) const; // where icons can stand

    // While the start menu is open, the search box has the caret. Text that arrives there opens the search. Returns false for
    // any other key.
    bool takeTyping(QKeyEvent *e);
    // The right-click menu of the search box, while the search or the start menu is open
    void searchBoxMenu(const QPoint &pointer);
    void openSettings(const QString &page = {}); // the Settings app
    void applyHistory(); // turns the history of the clipboard on or off, as it is set

    QString searchText() const { return m_searchText; }
    void setSearchText(const QString &text); // called by the search panel
    class QLineEdit *searchInput() const;
    int unread() const { return m_unread; }
    void setUnread(int n);

public Q_SLOTS:
    // Called over D-Bus. Returns false for an unknown command.
    Q_SCRIPTABLE bool Run(const QString &command);
    Q_SCRIPTABLE QString Picture(); // the desktop picture that is shown now
    Q_SCRIPTABLE QVariantList TrayIcons(int size); // see Tray::list()
    // The last snips: their numbers with the newest one last, the picture of one of them as PNG into a pipe, and a new state of it from one.
    Q_SCRIPTABLE QList<uint> Snips();
    Q_SCRIPTABLE void SnipPicture(uint number, const QDBusUnixFileDescriptor &pipe);
    Q_SCRIPTABLE void SetSnip(uint number, const QDBusUnixFileDescriptor &pipe);
    Q_SCRIPTABLE bool HasCopies(); // whether "clear-clipboard" would delete anything

Q_SIGNALS:
    Q_SCRIPTABLE void pictureChanged(const QString &file);
    Q_SCRIPTABLE void trayChanged();
    Q_SCRIPTABLE void spotlightChanged(); // today's picture is there
    Q_SCRIPTABLE void copiesChanged(bool any);
    void settingsChanged();
    void openStateChanged();
    void searchTextChanged(); // or its caret or selection
    void unreadChanged();

private:
    void updateScreens();
    void removeScreen(QScreen *s);
    void pickMain();
    void applyLook();
    void showClipboard();
    void createPopups();
    void prepareSearch(QScreen *screen);

    struct Desk { Taskbar *bar = nullptr; DeskView *wallpaper = nullptr; Watermark *watermark = nullptr; };
    QHash<QScreen *, Desk> m_desks;
    QScreen *m_main = nullptr;
    Flyout *m_popups[PopupCount] = {};
    QString m_searchText, m_font, m_titles;
    bool m_vary = false; // the refresh rate, for games
    int m_effects = 0; // those that labwc and programs made with GTK take part in
    int m_unread = 0;
    bool m_copies = false;
    Standby *m_standby = nullptr;
    QTimer m_screensLater;
};
