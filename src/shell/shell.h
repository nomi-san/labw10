// SPDX-License-Identifier: GPL-2.0-or-later
// Ties the parts together: which popups are open, what was typed into the search box, and the commands
// that key bindings send with "labw10-shell <command>".
#pragma once
#include <QHash>
#include <QObject>
#include <QTimer>

class Flyout;
class QScreen;
class Taskbar;
class Wallpaper;
class Watermark;

class Shell : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.labw10.Shell")
public:
    static Shell *instance();
    void start();

    enum Popup { Start, Search, CalendarInfo, NotificationList, Volume, NetworkList, BatteryInfo, BluetoothList, Overflow, PopupCount };
    // anchorX matters only for Overflow, which opens above its arrow.
    void toggle(Popup popup, QScreen *screen, int anchorX = 0);
    bool isOpen(Popup popup, const QScreen *screen = nullptr) const; // on that screen, or on any
    // The screen with the main taskbar, where the key bindings open popups and notifications appear.
    QScreen *mainScreen() const { return m_main; }

    // Opens the search panel with text that was typed in the start menu.
    void startTyping(const QString &text);
    void openSettings(const QString &page = {}); // the Settings app
    void editSettings(); // the settings file, for what the app does not have yet

    QString searchText() const { return m_searchText; }
    void setSearchText(const QString &text); // called by the search panel
    class QLineEdit *searchInput() const;
    int unread() const { return m_unread; }
    void setUnread(int n);

public Q_SLOTS:
    // Called over D-Bus. Returns false for an unknown command.
    Q_SCRIPTABLE bool Run(const QString &command);
    Q_SCRIPTABLE QString Picture(); // the desktop picture that is shown now

Q_SIGNALS:
    Q_SCRIPTABLE void pictureChanged(const QString &file);
    void settingsChanged();
    void openStateChanged();
    void searchTextChanged(); // or its caret or selection
    void unreadChanged();

private:
    void updateScreens();
    void removeScreen(QScreen *s);
    void pickMain();
    void applyLook();
    void createPopups();

    struct Desk { Taskbar *bar; Wallpaper *wallpaper; Watermark *watermark; };
    QHash<QScreen *, Desk> m_desks;
    QScreen *m_main = nullptr;
    Flyout *m_popups[PopupCount] = {};
    QString m_searchText, m_font, m_titles;
    int m_unread = 0;
    QTimer m_screensLater;
};
