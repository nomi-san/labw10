// SPDX-License-Identifier: GPL-2.0-or-later
#include "frame.h"

#include <QGuiApplication>
#include <qpa/qplatformnativeinterface.h>

#include <cstring>

extern "C" {
#include "server-decoration.h"
}

using Manager = org_kde_kwin_server_decoration_manager;

static Manager *manager()
{
    static Manager *const found = [] {
        static Manager *m = nullptr;
        static const wl_registry_listener listener = {
            .global = [](void *, wl_registry *r, uint32_t name, const char *interface, uint32_t) {
                if (!std::strcmp(interface, org_kde_kwin_server_decoration_manager_interface.name))
                    m = static_cast<Manager *>(wl_registry_bind(r, name, &org_kde_kwin_server_decoration_manager_interface, 1));
            },
            .global_remove = [](void *, wl_registry *, uint32_t) {},
        };
        if (const auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()) {
            wl_registry_add_listener(wl_display_get_registry(app->display()), &listener, nullptr);
            wl_display_roundtrip(app->display());
        }
        return m;
    }();
    return found;
}

static org_kde_kwin_server_decoration *taken;

void Frame::take(QWindow *window)
{
    auto *surface = static_cast<wl_surface *>(QGuiApplication::platformNativeInterface()->nativeResourceForWindow("surface", window));
    if (taken || !surface || !manager())
        return;
    taken = org_kde_kwin_server_decoration_manager_create(manager(), surface);
    org_kde_kwin_server_decoration_request_mode(taken, ORG_KDE_KWIN_SERVER_DECORATION_MODE_NONE);
}

void Frame::giveBack()
{
    if (!taken)
        return;
    org_kde_kwin_server_decoration_request_mode(taken, ORG_KDE_KWIN_SERVER_DECORATION_MODE_SERVER);
    org_kde_kwin_server_decoration_release(taken);
    taken = nullptr;
}
