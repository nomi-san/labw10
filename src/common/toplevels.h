// SPDX-License-Identifier: GPL-2.0-or-later
// The open windows, as labwc reports them to taskbars, and pictures of their contents.
#pragma once
#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QObject>
#include <functional>

class QScreen;
struct wl_output;
struct wl_surface;
struct zwlr_foreign_toplevel_handle_v1;

class Toplevel : public QObject
{
    Q_OBJECT
public:
    QString title, appId;
    bool active = false, minimized = false, maximized = false;
    int pid = 0; // the process of the window. Known shortly after added().
    QElapsedTimer deactivated;

    // Also true right after a click took the focus away, so that it still counts for that click.
    bool wasActive() const;
    // A window that is on no screen right now belongs to the one it was on last. If that is gone, the answer is "otherwise".
    bool isOn(const QScreen *screen, bool otherwise) const;

    void activate();
    void minimize();
    void setMaximized(bool on);
    void close();
    // Where its button is on the taskbar. With patch 0027 for labwc, the window shrinks into it when it is minimized.
    void setButton(wl_surface *bar, const QRect &at);

private:
    friend struct ToplevelsPrivate;
    zwlr_foreign_toplevel_handle_v1 *handle = nullptr;
    Toplevel *owner = nullptr; // the window that this one belongs to
    bool known = false, focused = false;
    QList<wl_output *> screens;
    wl_output *lastScreen = nullptr;
    wl_surface *buttonOn = nullptr;
    QRect button;
};

class Toplevels : public QObject
{
    Q_OBJECT
public:
    static Toplevels *instance();

    // Dialogs and others that belong to one of the windows are not in the list. It is active while one of them is.
    const QList<Toplevel *> &windows() const;
    Toplevel *active() const;

    // Minimizes everything, or brings it back. With patch 0019 for labwc, Win+D and this know of each other.
    void toggleShowDesktop();
    bool isDesktopShown() const;

    bool canCapture() const;
    // Calls back once, with a null image if the window cannot be captured.
    void capture(Toplevel *window, const QSize &fitInto, std::function<void(const QImage &)> done);

    // Where the windows are, the topmost one first, with title bar and border. Minimized ones are not among them, dialogs are.
    // With patch 0038 for labwc. Without it, the answer is an empty list.
    struct Place { QRect frame; bool active; };
    bool knowsPlaces() const;
    void places(std::function<void(const QList<Place> &)> answer);

Q_SIGNALS:
    void added(Toplevel *window);
    void changed(Toplevel *window);
    void removed(Toplevel *window); // the object is deleted right after

private:
    Toplevels();
    friend struct ToplevelsPrivate;
    struct ToplevelsPrivate *d;
};
