// SPDX-License-Identifier: GPL-2.0-or-later
#include "capslock.h"

#include <QGuiApplication>
#include <qguiapplication_platform.h>

#include <unistd.h>
#include <wayland-client.h>

CapsLock::~CapsLock()
{
    if (m_keyboard)
        wl_keyboard_destroy(m_keyboard);
}

void CapsLock::listen()
{
    const auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (m_keyboard || !app || !app->keyboard())
        return;
    static const wl_keyboard_listener listener = {
        .keymap = [](void *, wl_keyboard *, uint32_t, int fd, uint32_t) { close(fd); },
        .enter = [](void *, wl_keyboard *, uint32_t, wl_surface *, wl_array *) {},
        .leave = [](void *, wl_keyboard *, uint32_t, wl_surface *) {},
        .key = [](void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t) {},
        .modifiers = [](void *data, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t locked, uint32_t) {
            auto *self = static_cast<CapsLock *>(data);
            const bool on = locked & 2; // Caps Lock is the second modifier in every XKB keymap
            if (std::exchange(self->m_on, on) != on)
                Q_EMIT self->changed();
        },
        .repeat_info = [](void *, wl_keyboard *, int32_t, int32_t) {},
    };
    m_keyboard = wl_seat_get_keyboard(app->seat());
    wl_keyboard_add_listener(m_keyboard, &listener, this);
}
