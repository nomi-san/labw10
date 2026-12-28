// SPDX-License-Identifier: GPL-2.0-or-later
#include "canvas.h"

#include <QGuiApplication>
#include <QPainter>
#include <QPlatformSurfaceEvent>
#include <cstring>
#include <qpa/qplatformnativeinterface.h> // only a virtual function is called, so the shell does not depend on the exact version of Qt
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

static wl_shm *sharedMemory()
{
    static wl_shm *const found = [] {
        wl_shm *shm = nullptr;
        const auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
        if (!app)
            return shm;
        // asked for on a queue of its own, so that nothing else happens while it waits for the answer
        wl_event_queue *queue = wl_display_create_queue(app->display());
        auto *display = static_cast<wl_display *>(wl_proxy_create_wrapper(app->display()));
        wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(display), queue);
        wl_registry *registry = wl_display_get_registry(display);
        wl_proxy_wrapper_destroy(display);
        static const wl_registry_listener listener = {
            .global = [](void *data, wl_registry *r, uint32_t name, const char *interface, uint32_t) {
                if (!std::strcmp(interface, wl_shm_interface.name))
                    *static_cast<wl_shm **>(data) = static_cast<wl_shm *>(wl_registry_bind(r, name, &wl_shm_interface, 1));
            },
            .global_remove = [](void *, wl_registry *, uint32_t) {},
        };
        wl_registry_add_listener(registry, &listener, &shm);
        wl_display_roundtrip_queue(app->display(), queue);
        wl_registry_destroy(registry);
        if (shm)
            wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(shm), nullptr); // its buffers belong to the main thread
        wl_event_queue_destroy(queue);
        return shm;
    }();
    return found;
}

Canvas::Buffer::Buffer(Canvas *owner, const QSize &size) : owner(owner), old(QRect({}, size))
{
    const int line = size.width() * 4;
    bytes = qsizetype(line) * size.height();
    const int fd = memfd_create("labw10-canvas", MFD_CLOEXEC);
    if (fd < 0)
        return;
    void *m = ftruncate(fd, bytes) ? MAP_FAILED : mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m != MAP_FAILED) {
        memory = m;
        image = QImage(static_cast<uchar *>(memory), size.width(), size.height(), line, QImage::Format_RGB32);
        wl_shm_pool *pool = wl_shm_create_pool(sharedMemory(), fd, int(bytes));
        handle = wl_shm_pool_create_buffer(pool, 0, size.width(), size.height(), line, WL_SHM_FORMAT_XRGB8888);
        wl_shm_pool_destroy(pool);
        static const wl_buffer_listener listener = {.release = [](void *data, wl_buffer *) {
            auto *b = static_cast<Buffer *>(data);
            b->busy = false;
            if (!b->owner->m_dirty.isEmpty())
                b->owner->update({});
        }};
        wl_buffer_add_listener(handle, &listener, this);
    }
    close(fd);
}

Canvas::Buffer::~Buffer()
{
    if (handle)
        wl_buffer_destroy(handle);
    if (memory)
        munmap(memory, bytes);
}

bool Canvas::possible() { return sharedMemory() && QGuiApplication::platformNativeInterface(); }

Canvas::Canvas(QWindow *window, const Paint &paint, QObject *parent) : QObject(parent), m_window(window), m_paint(paint)
{
    for (const auto &[timer, time] : {std::pair(&m_soon, 0), std::pair(&m_covered, 200), std::pair(&m_rest, 1000)}) {
        timer->setSingleShot(true);
        timer->setInterval(time);
    }
    connect(&m_soon, &QTimer::timeout, this, &Canvas::paint);
    connect(&m_covered, &QTimer::timeout, this, &Canvas::frameDone); // labwc does not draw what lies below a large window
    connect(&m_rest, &QTimer::timeout, this, [this] {
        if (m_spare && m_spare->busy)
            return m_rest.start();
        m_spare.reset();
    });
    window->installEventFilter(this);
}

Canvas::~Canvas()
{
    if (m_frame)
        wl_callback_destroy(m_frame);
}

QSize Canvas::size() const { return (QSizeF(m_window->size()) * m_window->devicePixelRatio()).toSize(); }

wl_surface *Canvas::surfaceOf(QWindow *window)
{
    return window && window->handle() ? static_cast<wl_surface *>(QGuiApplication::platformNativeInterface()->nativeResourceForWindow("surface", window)) : nullptr;
}

void Canvas::update(const QRegion &parts)
{
    m_dirty |= parts;
    if (!m_frame) // With a new scale, the size and the pixel ratio come one after the other. A picture in between would be for nothing.
        m_soon.start(fits() ? 0 : 50);
}

bool Canvas::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == QEvent::Expose && m_window && m_window->isExposed()) {
        const bool same = m_shown && fits() && m_surface == surface();
        update(same ? QRegion() : QRect({}, size())); // and what could not be painted before
    }
    if (e->type() == QEvent::Resize && m_shown && m_surface == surface())
        wl_surface_commit(m_surface); // stretches the last picture to the new size until the next one is there
    if (e->type() == QEvent::PlatformSurface && static_cast<QPlatformSurfaceEvent *>(e)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
        if (m_frame)
            wl_callback_destroy(std::exchange(m_frame, nullptr));
        m_surface = nullptr;
        m_shown.reset();
        m_spare.reset();
    }
    return QObject::eventFilter(o, e);
}

void Canvas::paint()
{
    if (!m_window || !m_window->isExposed() || size().isEmpty())
        return; // it goes on when the window appears
    wl_surface *const on = surface();
    if (!on) {
        Q_EMIT failed();
        return;
    }
    const QRect all({}, size());
    std::unique_ptr<Buffer> former, formerSpare; // they go when the new one is there
    if (on != m_surface || (m_shown && m_shown->image.size() != all.size())) {
        former = std::move(m_shown);
        formerSpare = std::move(m_spare);
        m_surface = on;
    }
    if (!m_shown)
        m_dirty = all;
    m_dirty &= all;
    if (m_dirty.isEmpty())
        return;

    if (!m_shown || m_shown->busy) {
        if (m_spare && m_spare->busy)
            return; // one of them is released soon
        if (!m_spare)
            m_spare = std::make_unique<Buffer>(this, all.size());
        if (!m_spare->handle) {
            Q_EMIT failed();
            return;
        }
        if (m_shown) {
            QPainter p(&m_spare->image);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            for (const QRect &r : m_spare->old - m_dirty)
                p.drawImage(r.topLeft(), m_shown->image, r);
        }
        std::swap(m_shown, m_spare);
    }
    const QRegion now = std::exchange(m_dirty, {});
    {
        QPainter p(&m_shown->image);
        p.setClipRegion(now);
        m_paint(p, now);
    }
    m_shown->old = {};
    if (m_spare)
        m_spare->old |= now;

    wl_surface_attach(on, m_shown->handle, 0, 0);
    if (now.rectCount() > 60)
        wl_surface_damage_buffer(on, now.boundingRect().x(), now.boundingRect().y(), now.boundingRect().width(), now.boundingRect().height());
    else
        for (const QRect &r : now)
            wl_surface_damage_buffer(on, r.x(), r.y(), r.width(), r.height());
    static const wl_callback_listener listener = {.done = [](void *data, wl_callback *, uint32_t) { static_cast<Canvas *>(data)->frameDone(); }};
    m_frame = wl_surface_frame(on);
    wl_callback_add_listener(m_frame, &listener, this);
    wl_surface_commit(on);
    m_shown->busy = true;
    m_covered.start();
    m_rest.start();
    Q_EMIT painted();
}

void Canvas::frameDone()
{
    m_covered.stop();
    if (m_frame)
        wl_callback_destroy(std::exchange(m_frame, nullptr));
    if (!m_dirty.isEmpty())
        fits() ? paint() : update({});
}
