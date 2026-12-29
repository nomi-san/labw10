// SPDX-License-Identifier: GPL-2.0-or-later
#include "warmscreens.h"
#include "clockwatch.h"
#include "nightlight.h"
#include "screenfacts.h"
#include "wlr-gamma-control-unstable-v1.h"

#include <QGuiApplication>
#include <QScreen>
#include <algorithm>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

// Its answers come on a queue of their own, so that nothing else happens while somebody waits for them.
static wl_event_queue *queue;
static zwlr_gamma_control_manager_v1 *manager;

static wl_display *display()
{
    auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!app || queue)
        return app ? app->display() : nullptr;
    queue = wl_display_create_queue(app->display());
    auto *own = static_cast<wl_display *>(wl_proxy_create_wrapper(app->display()));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(own), queue);
    wl_registry *registry = wl_display_get_registry(own);
    wl_proxy_wrapper_destroy(own);
    static constexpr wl_registry_listener listener{
        [](void *, wl_registry *r, uint32_t name, const char *interface, uint32_t) {
            if (!std::strcmp(interface, zwlr_gamma_control_manager_v1_interface.name))
                manager = static_cast<zwlr_gamma_control_manager_v1 *>(wl_registry_bind(r, name, &zwlr_gamma_control_manager_v1_interface, 1));
        },
        [](void *, wl_registry *, uint32_t) {}};
    wl_registry_add_listener(registry, &listener, nullptr);
    wl_display_roundtrip_queue(app->display(), queue);
    wl_registry_destroy(registry);
    return app->display();
}

WarmScreens *WarmScreens::instance()
{
    static auto *w = new WarmScreens;
    return w;
}

WarmScreens::WarmScreens() : QObject(qApp)
{
    m_wait.setSingleShot(true);
    m_wait.setTimerType(Qt::PreciseTimer);
    m_preview.setSingleShot(true);
    m_preview.setInterval(700);
    m_fade.setInterval(50);
    for (QTimer *t : {&m_wait, &m_preview})
        connect(t, &QTimer::timeout, this, &WarmScreens::refresh);
    connect(&m_fade, &QTimer::timeout, this, [this] {
        m_shown += m_step;
        if (qAbs(m_goal - m_shown) < qAbs(m_step) / 2) {
            m_shown = m_goal;
            m_fade.stop();
        }
        apply();
    });
    connect(ClockWatch::instance(), &ClockWatch::set, this, &WarmScreens::refresh); // also when the computer wakes up
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &WarmScreens::refresh);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen *s) { put(m_lamps.take(s)); });
}

void WarmScreens::refresh()
{
    if (m_preview.isActive())
        return;
    m_wait.stop();
    if (!NightLight::available())
        return;
    const NightLight::Plan p = NightLight::plan();
    const QDateTime now = QDateTime::currentDateTime();
    const bool on = NightLight::isOn(p, now), news = std::exchange(m_on, on) != on;
    show(on ? p.strength : 0, !std::exchange(m_first, false));
    if (const QDateTime next = NightLight::nextSwitch(p, now); next.isValid())
        m_wait.start(int(std::clamp<qint64>(now.msecsTo(next) + 20, 100, 3600000))); // the time zone could change meanwhile
    if (news)
        Q_EMIT changed();
}

void WarmScreens::preview(int strength)
{
    if (!NightLight::available())
        return;
    m_preview.start();
    show(qBound(0, strength, 100), false);
}

void WarmScreens::show(double strength, bool softly)
{
    if (softly && std::exchange(m_goal, strength) == strength && m_fade.isActive())
        return; // on the way already
    m_goal = strength;
    if (softly && strength != m_shown) { // every step costs labwc some milliseconds, and more than twenty look no better
        m_step = (strength - m_shown) / 20;
        m_fade.start();
        return;
    }
    m_fade.stop();
    m_shown = strength;
    apply();
}

WarmScreens::Lamp *WarmScreens::lamp(QScreen *s)
{
    Lamp *&l = m_lamps[s];
    if (l)
        return l;
    l = new Lamp;
    const auto *native = s->nativeInterface<QNativeInterface::QWaylandScreen>();
    wl_display *d = display();
    if (!native || !native->output() || !d || !manager || !Labw10::canTint(s->name()))
        return l;
    l->control = zwlr_gamma_control_manager_v1_get_gamma_control(manager, native->output());
    static constexpr zwlr_gamma_control_v1_listener listener{
        [](void *me, zwlr_gamma_control_v1 *, uint32_t size) { static_cast<Lamp *>(me)->steps = size; },
        [](void *me, zwlr_gamma_control_v1 *c) {
            zwlr_gamma_control_v1_destroy(c);
            static_cast<Lamp *>(me)->control = nullptr;
        }};
    zwlr_gamma_control_v1_add_listener(l->control, &listener, l);
    wl_display_roundtrip_queue(d, queue);
    if (l->control)
        wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(l->control), nullptr); // from now on together with everything else
    return l;
}

void WarmScreens::put(Lamp *l)
{
    if (l && l->control)
        zwlr_gamma_control_v1_destroy(l->control);
    delete l;
}

void WarmScreens::apply()
{
    if (m_shown <= 0) {
        for (Lamp *l : std::as_const(m_lamps))
            put(l);
        m_lamps.clear();
        return;
    }
    const auto color = NightLight::color(m_shown);
    for (QScreen *s : QGuiApplication::screens()) {
        const Lamp *l = lamp(s);
        if (!l->control || l->steps < 2)
            continue;
        QList<uint16_t> table; // what the hardware makes of every shade of red, then green, then blue
        table.reserve(3 * l->steps);
        for (double part : color)
            for (uint32_t i = 0; i < l->steps; ++i)
                table << uint16_t(qRound(65535 * part * i / (l->steps - 1)));
        const int file = memfd_create("labw10-colors", MFD_CLOEXEC);
        const qsizetype bytes = table.size() * qsizetype(sizeof(uint16_t));
        if (file >= 0 && write(file, table.constData(), bytes) == bytes && lseek(file, 0, SEEK_SET) == 0)
            zwlr_gamma_control_v1_set_gamma(l->control, file);
        if (file >= 0)
            close(file);
    }
}
