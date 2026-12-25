// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QtWaylandClient/private/qwaylandshellintegration_p.h>

class QScreen;
class QWindow;
struct ext_session_lock_manager_v1;
struct ext_session_lock_v1;

// Asks labwc to lock the session (ext-session-lock-v1). After that, only the windows given to cover() are visible. If this
// program ends without unlock(), labwc keeps the screens black and waits for the next program that takes over the lock.
class SessionLock : public QObject, private QtWaylandClient::QWaylandShellIntegration
{
    Q_OBJECT
public:
    using QObject::QObject;
    bool lock(); // false if the compositor has no such protocol
    void cover(QWindow *window, QScreen *screen);
    void unlock(); // only after locked()
    bool isLocked() const { return m_locked; }

Q_SIGNALS:
    void locked();
    void refused(); // the session is locked already

private:
    bool initialize(QtWaylandClient::QWaylandDisplay *) override { return true; }
    QtWaylandClient::QWaylandShellSurface *createShellSurface(QtWaylandClient::QWaylandWindow *window) override;

    ext_session_lock_manager_v1 *m_manager = nullptr;
    ext_session_lock_v1 *m_lock = nullptr;
    bool m_locked = false;
};
