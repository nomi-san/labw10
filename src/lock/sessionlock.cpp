// SPDX-License-Identifier: GPL-2.0-or-later
#include "sessionlock.h"

#include <QGuiApplication>
#include <QScreen>
#include <QWindow>
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>
#include <qguiapplication_platform.h>
#include <qscreen_platform.h>

#include <cstring>

extern "C" {
#include "ext-session-lock-v1.h"
}

using namespace QtWaylandClient;

// The part of a window that belongs to the lock. labwc tells it the size of its screen, which it must match exactly.
class LockSurface : public QWaylandShellSurface
{
public:
    LockSurface(QWaylandWindow *window, ext_session_lock_v1 *lock) : QWaylandShellSurface(window)
    {
        // Qt commits the empty surface once right after this. A surface of the lock may not do that, so it becomes one later.
        QMetaObject::invokeMethod(this, [this, lock] { join(lock); }, Qt::QueuedConnection);
    }
    ~LockSurface() override
    {
        if (m_surface)
            ext_session_lock_surface_v1_destroy(m_surface);
    }
    bool isExposed() const override { return m_ready; } // Qt does not draw before this

private:
    void join(ext_session_lock_v1 *lock)
    {
        const auto *screen = window()->window()->screen()->nativeInterface<QNativeInterface::QWaylandScreen>();
        if (!screen) // it was unplugged in the meantime
            return;
        static const ext_session_lock_surface_v1_listener listener = {
            .configure = [](void *self, auto *, uint32_t serial, uint32_t w, uint32_t h) { static_cast<LockSurface *>(self)->configure(serial, QSize(w, h)); },
        };
        m_surface = ext_session_lock_v1_get_lock_surface(lock, window()->wlSurface(), screen->output());
        ext_session_lock_surface_v1_add_listener(m_surface, &listener, this);
    }
    void configure(uint32_t serial, const QSize &size)
    {
        ext_session_lock_surface_v1_ack_configure(m_surface, serial);
        window()->resizeFromApplyConfigure(size);
        if (!std::exchange(m_ready, true))
            expose(window());
    }
    // Tells Qt that it may draw now. The function has another name since Qt 6.9.
    static void expose(auto *w)
    {
        if constexpr (requires { w->updateExposure(); })
            w->updateExposure();
        else
            w->sendRecursiveExposeEvent();
    }

    ext_session_lock_surface_v1 *m_surface = nullptr;
    bool m_ready = false;
};

static wl_display *display() { return qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->display(); }

bool SessionLock::lock()
{
    static const wl_registry_listener registryListener = {
        .global = [](void *self, wl_registry *registry, uint32_t name, const char *interface, uint32_t) {
            if (!std::strcmp(interface, ext_session_lock_manager_v1_interface.name))
                static_cast<SessionLock *>(self)->m_manager = static_cast<ext_session_lock_manager_v1 *>(wl_registry_bind(registry, name, &ext_session_lock_manager_v1_interface, 1));
        },
        .global_remove = [](void *, wl_registry *, uint32_t) {},
    };
    static const ext_session_lock_v1_listener lockListener = {
        .locked = [](void *self, auto *) {
            static_cast<SessionLock *>(self)->m_locked = true;
            Q_EMIT static_cast<SessionLock *>(self)->locked();
        },
        .finished = [](void *self, auto *) { Q_EMIT static_cast<SessionLock *>(self)->refused(); },
    };
    wl_registry *registry = wl_display_get_registry(display());
    wl_registry_add_listener(registry, &registryListener, this);
    wl_display_roundtrip(display());
    wl_registry_destroy(registry);
    if (!m_manager)
        return false;
    m_lock = ext_session_lock_manager_v1_lock(m_manager);
    ext_session_lock_v1_add_listener(m_lock, &lockListener, this);
    return true;
}

void SessionLock::cover(QWindow *window, QScreen *screen)
{
    window->setFlag(Qt::FramelessWindowHint);
    window->setScreen(screen);
    window->create();
    window->setScreen(screen); // Qt may have chosen another one while creating it
    if (auto *w = dynamic_cast<QWaylandWindow *>(window->handle()))
        w->setShellIntegration(this);
    window->resize(screen->size());
    window->show();
}

QWaylandShellSurface *SessionLock::createShellSurface(QWaylandWindow *window) { return new LockSurface(window, m_lock); }

void SessionLock::unlock()
{
    ext_session_lock_v1_unlock_and_destroy(m_lock);
    wl_display_roundtrip(display()); // the request must have arrived before this program ends
    m_locked = false;
}
