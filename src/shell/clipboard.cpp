// SPDX-License-Identifier: GPL-2.0-or-later
#include "clipboard.h"

#include <QGuiApplication>
#include <QThreadPool>
#include <qguiapplication_platform.h>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

extern "C" {
#include "ext-data-control-v1.h"
}

static const char *const type = "image/png";

// Runs in a thread of its own
static void write(int fd, const QByteArray &data)
{
    sigset_t pipe;
    sigemptyset(&pipe);
    sigaddset(&pipe, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe, nullptr); // the program that pastes may stop reading at any time
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    for (qsizetype at = 0; at < data.size();) {
        pollfd ready{fd, POLLOUT, 0};
        if (poll(&ready, 1, 10000) <= 0 || ready.revents & (POLLERR | POLLNVAL))
            break;
        const ssize_t n = ::write(fd, data.constData() + at, size_t(data.size() - at));
        if (n < 0 && errno != EAGAIN && errno != EINTR)
            break;
        at += qMax<ssize_t>(n, 0);
    }
    close(fd);
}

struct ClipboardEvents {
    static inline const ext_data_control_source_v1_listener source = {
        .send = [](void *data, auto *source, const char *mime, int32_t fd) {
            auto *c = static_cast<Clipboard *>(data);
            if (source != c->m_source || std::strcmp(mime, type)) {
                close(fd);
                return;
            }
            c->m_read = true;
            static QThreadPool pool;
            pool.start([fd, png = c->m_png] { write(fd, png()); });
        },
        .cancelled = [](void *data, auto *source) {
            auto *c = static_cast<Clipboard *>(data);
            ext_data_control_source_v1_destroy(source);
            if (c->m_source == source) {
                c->m_source = nullptr;
                c->m_png = {};
            }
        },
    };
    static inline const ext_data_control_device_v1_listener device = {
        .data_offer = [](void *, auto *, ext_data_control_offer_v1 *offer) { static const ext_data_control_offer_v1_listener none = {.offer = [](void *, auto *, const char *) {}}; ext_data_control_offer_v1_add_listener(offer, &none, nullptr); },
        .selection = [](void *, auto *, ext_data_control_offer_v1 *offer) { if (offer) ext_data_control_offer_v1_destroy(offer); },
        .finished = [](void *, auto *) {},
        .primary_selection = [](void *, auto *, ext_data_control_offer_v1 *offer) { if (offer) ext_data_control_offer_v1_destroy(offer); },
    };
    static inline const wl_registry_listener registry = {
        .global = [](void *data, wl_registry *r, uint32_t name, const char *interface, uint32_t) {
            auto *c = static_cast<Clipboard *>(data);
            wl_seat *seat = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->seat();
            if (std::strcmp(interface, ext_data_control_manager_v1_interface.name) || !seat)
                return;
            c->m_manager = static_cast<ext_data_control_manager_v1 *>(wl_registry_bind(r, name, &ext_data_control_manager_v1_interface, 1));
            c->m_device = ext_data_control_manager_v1_get_data_device(c->m_manager, seat);
            ext_data_control_device_v1_add_listener(c->m_device, &device, c);
        },
        .global_remove = [](void *, wl_registry *, uint32_t) {},
    };
};

Clipboard *Clipboard::instance()
{
    static auto *c = new Clipboard;
    return c;
}

Clipboard::Clipboard()
{
    if (auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>())
        wl_registry_add_listener(wl_display_get_registry(app->display()), &ClipboardEvents::registry, this);
}

void Clipboard::change(std::function<QByteArray()> png)
{
    if (m_source && !m_read)
        m_png = std::move(png);
    else
        offer(std::move(png));
}

void Clipboard::offer(std::function<QByteArray()> png)
{
    if (!m_device) {
        qWarning("labwc does not let the shell use the clipboard");
        return;
    }
    m_png = std::move(png);
    m_read = false;
    m_source = ext_data_control_manager_v1_create_data_source(m_manager); // The one before gets "cancelled".
    ext_data_control_source_v1_add_listener(m_source, &ClipboardEvents::source, this);
    ext_data_control_source_v1_offer(m_source, type);
    ext_data_control_device_v1_set_selection(m_device, m_source);
}
