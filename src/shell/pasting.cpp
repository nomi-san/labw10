// SPDX-License-Identifier: GPL-2.0-or-later
#include "pasting.h"
#include "clipboard.h"
#include "common/apps.h"
#include "common/toplevels.h"

#include <QGuiApplication>
#include <qguiapplication_platform.h>

#include <cstring>
#include <ctime>
#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <unistd.h>

extern "C" {
#include "labw10-text-cursor-v1.h"
#include "virtual-keyboard-unstable-v1.h"
}

// The keys have the numbers of a real keyboard, because some programs look at these and not at the letter.
static constexpr char keymap[] = R"(xkb_keymap {
xkb_keycodes "labw10" { minimum = 8; maximum = 255; <CTRL> = 37; <SHFT> = 50; <V> = 55; <INS> = 118; };
xkb_types "labw10" { include "complete" };
xkb_compatibility "labw10" { include "complete" };
xkb_symbols "labw10" {
	key <CTRL> { [ Control_L ] };
	key <SHFT> { [ Shift_L ] };
	key <V> { [ v, V ] };
	key <INS> { [ Insert ] };
	modifier_map Control { <CTRL> };
	modifier_map Shift { <SHFT> };
};
};)";
static constexpr uint shift = 1, control = 4; // as they are in every keymap

struct PastingEvents {
    static inline const labw10_text_cursor_v1_listener cursor = {
        .place = [](void *data, auto *, int32_t x, int32_t y, int32_t w, int32_t h) { static_cast<Pasting *>(data)->found({x, y, qMax(w, 1), h}); },
        .unknown = [](void *data, auto *) { static_cast<Pasting *>(data)->found({}); },
    };
    static inline const wl_registry_listener registry = {
        .global = [](void *data, wl_registry *r, uint32_t name, const char *interface, uint32_t) {
            auto *p = static_cast<Pasting *>(data);
            if (!std::strcmp(interface, labw10_text_cursor_v1_interface.name)) {
                p->m_cursor = static_cast<labw10_text_cursor_v1 *>(wl_registry_bind(r, name, &labw10_text_cursor_v1_interface, 1));
                labw10_text_cursor_v1_add_listener(p->m_cursor, &cursor, p);
            } else if (!std::strcmp(interface, zwp_virtual_keyboard_manager_v1_interface.name)) {
                p->m_manager = static_cast<zwp_virtual_keyboard_manager_v1 *>(wl_registry_bind(r, name, &zwp_virtual_keyboard_manager_v1_interface, 1));
            }
        },
        .global_remove = [](void *, wl_registry *, uint32_t) {},
    };
};

static QNativeInterface::QWaylandApplication *wayland() { return qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>(); }

Pasting *Pasting::instance()
{
    static auto *p = new Pasting;
    return p;
}

Pasting::Pasting()
{
    if (auto *app = wayland())
        wl_registry_add_listener(wl_display_get_registry(app->display()), &PastingEvents::registry, this);
}

void Pasting::findCursor(std::function<void(const QRect &)> answer)
{
    if (!m_cursor)
        return answer({});
    m_waiting << std::move(answer);
    labw10_text_cursor_v1_get(m_cursor);
}

void Pasting::found(QRect at)
{
    // A list of files tells the place of an entry, because that can get a new name. Our style for Qt makes the height 0 where no text
    // can be entered at all.
    if (at.width() > 64 || at.height() < 1 || at.height() > 240)
        at = {};
    if (!m_waiting.isEmpty())
        m_waiting.takeFirst()(at);
}

void Pasting::press(const Toplevel *window, const QByteArray &text)
{
    const QString id = window ? window->appId.toLower() : QString();
    const App *app = window ? Apps::instance()->byAppId(window->appId) : nullptr;
    if (id == u"xterm" || id == u"uxterm" || id == u"urxvt") { // They know only the text that was marked last.
        Clipboard::instance()->offerMarked(text);
        press(shift, KEY_INSERT);
    } else {
        press(app && app->categories.contains(QStringLiteral("TerminalEmulator")) ? control | shift : control, KEY_V);
    }
}

void Pasting::press(uint modifiers, uint key)
{
    if (!m_keyboard && m_manager) {
        const int fd = memfd_create("labw10-keys", MFD_CLOEXEC);
        if (fd < 0 || ::write(fd, keymap, sizeof keymap) != sizeof keymap)
            return;
        m_keyboard = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(m_manager, wayland()->seat());
        zwp_virtual_keyboard_v1_keymap(m_keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, sizeof keymap);
        close(fd);
    }
    if (!m_keyboard)
        return qWarning("labwc does not let the shell press keys");
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    const auto send = [this, time = uint32_t(now.tv_sec * 1000 + now.tv_nsec / 1000000)](uint code, bool down) {
        zwp_virtual_keyboard_v1_key(m_keyboard, time, code, down ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
    };
    const std::pair<uint, uint> held[] = {{control, KEY_LEFTCTRL}, {shift, KEY_LEFTSHIFT}};
    for (const auto &[bit, code] : held)
        if (modifiers & bit)
            send(code, true);
    zwp_virtual_keyboard_v1_modifiers(m_keyboard, modifiers, 0, 0, 0);
    send(key, true);
    send(key, false);
    for (const auto &[bit, code] : held)
        if (modifiers & bit)
            send(code, false);
    zwp_virtual_keyboard_v1_modifiers(m_keyboard, 0, 0, 0, 0);
}
