// SPDX-License-Identifier: GPL-2.0-or-later
#include "idle.h"
#include "ext-idle-notify-v1.h"
#include "outputs.h"
#include "wlr-output-power-management-unstable-v1.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QGuiApplication>
#include <QScreen>
#include <cstring>

static ext_idle_notifier_v1 *notifier;
static zwlr_output_power_manager_v1 *power;

// Asks labwc for both, once. The answer comes on a queue of its own, so that nothing else happens meanwhile.
static QNativeInterface::QWaylandApplication *wayland()
{
    auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    static bool asked = false;
    if (!app || std::exchange(asked, true))
        return app;
    wl_event_queue *queue = wl_display_create_queue(app->display());
    auto *display = static_cast<wl_display *>(wl_proxy_create_wrapper(app->display()));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(display), queue);
    wl_registry *registry = wl_display_get_registry(display);
    wl_proxy_wrapper_destroy(display);
    static constexpr wl_registry_listener listener{
        [](void *, wl_registry *r, uint32_t name, const char *interface, uint32_t) {
            if (!std::strcmp(interface, ext_idle_notifier_v1_interface.name))
                notifier = static_cast<ext_idle_notifier_v1 *>(wl_registry_bind(r, name, &ext_idle_notifier_v1_interface, 1));
            else if (!std::strcmp(interface, zwlr_output_power_manager_v1_interface.name))
                power = static_cast<zwlr_output_power_manager_v1 *>(wl_registry_bind(r, name, &zwlr_output_power_manager_v1_interface, 1));
        },
        [](void *, wl_registry *, uint32_t) {}};
    wl_registry_add_listener(registry, &listener, nullptr);
    wl_display_roundtrip_queue(app->display(), queue);
    for (void *p : {static_cast<void *>(notifier), static_cast<void *>(power)})
        if (p)
            wl_proxy_set_queue(static_cast<wl_proxy *>(p), nullptr); // from now on together with everything else
    wl_registry_destroy(registry);
    wl_event_queue_destroy(queue);
    return app;
}

void Idle::setTime(qint64 ms)
{
    m_idle = false;
    if (m_watch)
        ext_idle_notification_v1_destroy(std::exchange(m_watch, nullptr));
    const auto *app = ms > 0 ? wayland() : nullptr;
    if (!app || !notifier || !app->seat())
        return;
    m_watch = ext_idle_notifier_v1_get_idle_notification(notifier, uint32_t(qMin<qint64>(ms, UINT32_MAX)), app->seat());
    static constexpr ext_idle_notification_v1_listener listener{
        [](void *me, ext_idle_notification_v1 *) {
            static_cast<Idle *>(me)->m_idle = true;
            Q_EMIT static_cast<Idle *>(me)->began();
        },
        [](void *me, ext_idle_notification_v1 *) {
            static_cast<Idle *>(me)->m_idle = false;
            Q_EMIT static_cast<Idle *>(me)->ended();
        }};
    ext_idle_notification_v1_add_listener(m_watch, &listener, this);
}

void Idle::lightScreens(bool on)
{
    if (!wayland() || !power)
        return;
    for (QScreen *s : QGuiApplication::screens()) {
        const auto *native = s->nativeInterface<QNativeInterface::QWaylandScreen>();
        if (!native || !native->output())
            continue;
        zwlr_output_power_v1 *p = zwlr_output_power_manager_v1_get_output_power(power, native->output());
        zwlr_output_power_v1_set_mode(p, on ? ZWLR_OUTPUT_POWER_V1_MODE_ON : ZWLR_OUTPUT_POWER_V1_MODE_OFF);
        zwlr_output_power_v1_destroy(p);
    }
    if (on)
        Outputs::instance()->awake();
}

bool Idle::isVirtualComputer()
{
    static const bool is = [] {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        m << QStringLiteral("org.freedesktop.systemd1.Manager") << QStringLiteral("Virtualization"); // empty on a real computer
        const QDBusReply<QDBusVariant> r = QDBusConnection::systemBus().call(m, QDBus::Block, 500);
        return r.isValid() && !r.value().variant().toString().isEmpty();
    }();
    return is;
}
