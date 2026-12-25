// SPDX-License-Identifier: GPL-2.0-only
// Ties the parts together: which popups are open, what was typed into the search box, and the commands
// that key bindings send with "labw10-shell <command>".
#pragma once
#include <QHash>
#include <QObject>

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

    void toggleStart(QScreen *screen);
    void toggleSearch(QScreen *screen);
    // Opens the search panel with text that was typed in the start menu.
    void startTyping(const QString &text);
    void toggleCalendar(QScreen *screen);
    void toggleNotifications(QScreen *screen);
    void openSettings();

    bool isStartOpen() const;
    bool isSearchOpen() const;
    bool isCalendarOpen() const;
    bool isNotificationsOpen() const;

    QString searchText() const { return m_searchText; }
    void setSearchText(const QString &text); // called by the search panel
    int unread() const { return m_unread; }
    void setUnread(int n);

public Q_SLOTS:
    // Called over D-Bus. Returns false for an unknown command.
    Q_SCRIPTABLE bool Run(const QString &command);

Q_SIGNALS:
    void settingsChanged();
    void openStateChanged();
    void searchTextChanged();
    void unreadChanged();

private:
    void addScreen(QScreen *s);
    void removeScreen(QScreen *s);
    QScreen *currentScreen() const;
    void watch(Flyout *f);

    struct Desk { Taskbar *bar; Wallpaper *wallpaper; Watermark *watermark; };
    QHash<QScreen *, Desk> m_desks;
    Flyout *m_start = nullptr, *m_search = nullptr, *m_calendar = nullptr, *m_notifications = nullptr;
    QString m_searchText;
    int m_unread = 0;
};
