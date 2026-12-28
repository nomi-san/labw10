// SPDX-License-Identifier: GPL-2.0-or-later
#include "toplevels.h"

#include <QGuiApplication>
#include <QHash>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <qguiapplication_platform.h>
#include <qscreen_platform.h>

#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

extern "C" {
#include "ext-foreign-toplevel-list-v1.h"
#include "ext-image-capture-source-v1.h"
#include "ext-image-copy-capture-v1.h"
#include "labw10-show-desktop-v1.h"
#include "labw10-window-process-v1.h"
#include "wlr-foreign-toplevel-management-unstable-v1.h"
}

// A second list of the same windows. Only these handles can be captured.
struct CaptureHandle {
    ext_foreign_toplevel_handle_v1 *handle;
    QString title, appId;
};

struct ToplevelsPrivate {
    Toplevels *q;
    wl_seat *seat = nullptr;
    wl_shm *shm = nullptr;
    zwlr_foreign_toplevel_manager_v1 *manager = nullptr;
    ext_foreign_toplevel_list_v1 *list = nullptr;
    ext_foreign_toplevel_image_capture_source_manager_v1 *sources = nullptr;
    ext_image_copy_capture_manager_v1 *copier = nullptr;
    labw10_window_process_v1 *processes = nullptr;
    labw10_show_desktop_v1 *desktop = nullptr;
    bool desktopShown = false; // as labwc tells it
    QHash<uint32_t, Toplevel *> asked; // for the process of a window
    uint32_t lastAsked = 0;
    QList<Toplevel *> windows, listed; // listed: without those that belong to another one
    QList<CaptureHandle *> captures;
    QList<QPointer<Toplevel>> hidden; // by toggleShowDesktop(), if labwc cannot do it

    static ToplevelsPrivate *self(void *p) { return static_cast<ToplevelsPrivate *>(p); }
    Toplevel *find(zwlr_foreign_toplevel_handle_v1 *h) const
    {
        for (Toplevel *t : windows)
            if (t->handle == h)
                return t;
        return nullptr;
    }
    void add(zwlr_foreign_toplevel_handle_v1 *h);
    void done(zwlr_foreign_toplevel_handle_v1 *h)
    {
        Toplevel *t = find(h);
        if (!t)
            return;
        if (!std::exchange(t->known, true) && processes) {
            asked.insert(++lastAsked, t);
            labw10_window_process_v1_get(processes, wl_proxy_get_id(reinterpret_cast<wl_proxy *>(h)), lastAsked);
        }
        if (t->owner) {
            if (listed.removeOne(t))
                Q_EMIT q->removed(t);
            if (updateActive(rootOf(t)))
                Q_EMIT q->changed(rootOf(t));
            return;
        }
        updateActive(t);
        if (listed.contains(t)) {
            Q_EMIT q->changed(t);
        } else {
            listed.append(t);
            Q_EMIT q->added(t);
        }
    }
    static Toplevel *rootOf(Toplevel *t)
    {
        while (t->owner)
            t = t->owner;
        return t;
    }
    // Returns whether anything changed
    bool updateActive(Toplevel *t)
    {
        const bool now = std::any_of(windows.cbegin(), windows.cend(), [t](Toplevel *w) { return w->focused && rootOf(w) == t; });
        if (std::exchange(t->active, now) == now)
            return false;
        if (!now)
            t->deactivated.start();
        return true;
    }
    void state(zwlr_foreign_toplevel_handle_v1 *h, const wl_array *states)
    {
        Toplevel *t = find(h);
        if (!t)
            return;
        t->focused = t->minimized = t->maximized = false;
        const auto *s = static_cast<const uint32_t *>(states->data);
        for (size_t i = 0; i < states->size / sizeof(uint32_t); ++i) {
            t->focused |= s[i] == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED;
            t->minimized |= s[i] == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED;
            t->maximized |= s[i] == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MAXIMIZED;
        }
    }
    void belongs(zwlr_foreign_toplevel_handle_v1 *h, zwlr_foreign_toplevel_handle_v1 *to)
    {
        if (Toplevel *t = find(h))
            t->owner = to ? find(to) : nullptr;
    }
    void moved(zwlr_foreign_toplevel_handle_v1 *h, wl_output *screen, bool there)
    {
        Toplevel *t = find(h);
        if (!t)
            return;
        t->screens.removeAll(screen);
        if (there)
            t->screens << screen;
        if (!t->screens.isEmpty())
            t->lastScreen = t->screens.last();
    }
    void remove(zwlr_foreign_toplevel_handle_v1 *h)
    {
        if (Toplevel *t = find(h)) {
            windows.removeOne(t);
            asked.removeIf([t](auto it) { return it.value() == t; });
            for (Toplevel *w : std::as_const(windows))
                if (w->owner == t)
                    w->owner = nullptr; // labwc tells it too, but later
            if (listed.removeOne(t))
                Q_EMIT q->removed(t);
            else if (t->owner && updateActive(rootOf(t)))
                Q_EMIT q->changed(rootOf(t));
            t->deleteLater();
        }
        zwlr_foreign_toplevel_handle_v1_destroy(h);
    }
    static wl_seat *seatOf() { return Toplevels::instance()->d->seat; }
    static zwlr_foreign_toplevel_handle_v1 *handleOf(const Toplevel *t) { return t->handle; }
};

static const zwlr_foreign_toplevel_handle_v1_listener handleListener = {
    .title = [](void *d, auto *h, const char *s) { if (Toplevel *t = ToplevelsPrivate::self(d)->find(h)) t->title = QString::fromUtf8(s); },
    .app_id = [](void *d, auto *h, const char *s) { if (Toplevel *t = ToplevelsPrivate::self(d)->find(h)) t->appId = QString::fromUtf8(s); },
    .output_enter = [](void *d, auto *h, wl_output *o) { ToplevelsPrivate::self(d)->moved(h, o, true); },
    .output_leave = [](void *d, auto *h, wl_output *o) { ToplevelsPrivate::self(d)->moved(h, o, false); },
    .state = [](void *d, auto *h, wl_array *states) { ToplevelsPrivate::self(d)->state(h, states); },
    .done = [](void *d, auto *h) { ToplevelsPrivate::self(d)->done(h); },
    .closed = [](void *d, auto *h) { ToplevelsPrivate::self(d)->remove(h); },
    .parent = [](void *d, auto *h, auto *p) { ToplevelsPrivate::self(d)->belongs(h, p); },
};

void ToplevelsPrivate::add(zwlr_foreign_toplevel_handle_v1 *h)
{
    auto *t = new Toplevel;
    t->setParent(q);
    t->handle = h;
    windows.append(t);
    zwlr_foreign_toplevel_handle_v1_add_listener(h, &handleListener, this);
}

static const zwlr_foreign_toplevel_manager_v1_listener managerListener = {
    .toplevel = [](void *d, auto *, zwlr_foreign_toplevel_handle_v1 *h) { ToplevelsPrivate::self(d)->add(h); },
    .finished = [](void *, auto *) {},
};

static const labw10_window_process_v1_listener processListener = {
    .process = [](void *data, auto *, uint32_t cookie, int32_t pid) {
        auto *d = ToplevelsPrivate::self(data);
        if (Toplevel *t = d->asked.take(cookie)) {
            t->pid = pid;
            if (d->listed.contains(t))
                Q_EMIT d->q->changed(t);
        }
    },
};

static const labw10_show_desktop_v1_listener desktopListener = {
    .state = [](void *d, auto *, uint32_t shown) { ToplevelsPrivate::self(d)->desktopShown = shown; },
};

static const ext_foreign_toplevel_handle_v1_listener captureHandleListener = {
    .closed = [](void *d, auto *h) {
        auto &l = ToplevelsPrivate::self(d)->captures;
        for (qsizetype i = 0; i < l.size(); ++i) {
            if (l[i]->handle == h) {
                delete l.takeAt(i);
                break;
            }
        }
        ext_foreign_toplevel_handle_v1_destroy(h);
    },
    .done = [](void *, auto *) {},
    .title = [](void *d, auto *h, const char *s) { for (auto *c : ToplevelsPrivate::self(d)->captures) if (c->handle == h) c->title = QString::fromUtf8(s); },
    .app_id = [](void *d, auto *h, const char *s) { for (auto *c : ToplevelsPrivate::self(d)->captures) if (c->handle == h) c->appId = QString::fromUtf8(s); },
    .identifier = [](void *, auto *, const char *) {},
};

static const ext_foreign_toplevel_list_v1_listener listListener = {
    .toplevel = [](void *d, auto *, ext_foreign_toplevel_handle_v1 *h) {
        ToplevelsPrivate::self(d)->captures.append(new CaptureHandle{h, {}, {}});
        ext_foreign_toplevel_handle_v1_add_listener(h, &captureHandleListener, d);
    },
    .finished = [](void *, auto *) {},
};

static const wl_registry_listener registryListener = {
    .global = [](void *data, wl_registry *r, uint32_t name, const char *interface, uint32_t version) {
        auto *d = ToplevelsPrivate::self(data);
        const auto is = [interface](const wl_interface &i) { return !std::strcmp(interface, i.name); };
        const auto bind = [&](const wl_interface &i, uint32_t max) { return wl_registry_bind(r, name, &i, qMin(version, max)); };
        if (is(wl_seat_interface) && !d->seat)
            d->seat = static_cast<wl_seat *>(bind(wl_seat_interface, 1));
        else if (is(wl_shm_interface))
            d->shm = static_cast<wl_shm *>(bind(wl_shm_interface, 1));
        else if (is(zwlr_foreign_toplevel_manager_v1_interface)) {
            d->manager = static_cast<zwlr_foreign_toplevel_manager_v1 *>(bind(zwlr_foreign_toplevel_manager_v1_interface, 3));
            zwlr_foreign_toplevel_manager_v1_add_listener(d->manager, &managerListener, d);
        } else if (is(ext_foreign_toplevel_list_v1_interface)) {
            d->list = static_cast<ext_foreign_toplevel_list_v1 *>(bind(ext_foreign_toplevel_list_v1_interface, 1));
            ext_foreign_toplevel_list_v1_add_listener(d->list, &listListener, d);
        } else if (is(ext_foreign_toplevel_image_capture_source_manager_v1_interface))
            d->sources = static_cast<ext_foreign_toplevel_image_capture_source_manager_v1 *>(bind(ext_foreign_toplevel_image_capture_source_manager_v1_interface, 1));
        else if (is(labw10_window_process_v1_interface)) {
            d->processes = static_cast<labw10_window_process_v1 *>(bind(labw10_window_process_v1_interface, 1));
            labw10_window_process_v1_add_listener(d->processes, &processListener, d);
        } else if (is(labw10_show_desktop_v1_interface)) {
            d->desktop = static_cast<labw10_show_desktop_v1 *>(bind(labw10_show_desktop_v1_interface, 1));
            labw10_show_desktop_v1_add_listener(d->desktop, &desktopListener, d);
        } else if (is(ext_image_copy_capture_manager_v1_interface))
            d->copier = static_cast<ext_image_copy_capture_manager_v1 *>(bind(ext_image_copy_capture_manager_v1_interface, 1));
    },
    .global_remove = [](void *, wl_registry *, uint32_t) {},
};

static const wl_output *outputOf(const QScreen *s)
{
    const auto *native = s ? s->nativeInterface<QNativeInterface::QWaylandScreen>() : nullptr;
    return native ? native->output() : nullptr;
}

bool Toplevel::isOn(const QScreen *screen, bool otherwise) const
{
    if (!screens.isEmpty())
        return screens.contains(outputOf(screen));
    const auto all = QGuiApplication::screens();
    const bool there = std::any_of(all.begin(), all.end(), [this](const QScreen *s) { return lastScreen && outputOf(s) == lastScreen; });
    return there ? outputOf(screen) == lastScreen : otherwise;
}

Toplevels *Toplevels::instance()
{
    static auto *t = new Toplevels;
    return t;
}

Toplevels::Toplevels() : d(new ToplevelsPrivate{this})
{
    auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!app)
        return;
    wl_registry *registry = wl_display_get_registry(app->display());
    wl_registry_add_listener(registry, &registryListener, d);
}

const QList<Toplevel *> &Toplevels::windows() const { return d->listed; }

Toplevel *Toplevels::active() const
{
    for (Toplevel *t : d->listed)
        if (t->active && !t->minimized)
            return t;
    return nullptr;
}

bool Toplevel::wasActive() const { return active || (deactivated.isValid() && !deactivated.hasExpired(100)); }

void Toplevel::activate()
{
    if (minimized)
        zwlr_foreign_toplevel_handle_v1_unset_minimized(handle);
    zwlr_foreign_toplevel_handle_v1_activate(handle, ToplevelsPrivate::seatOf());
}
void Toplevel::minimize() { zwlr_foreign_toplevel_handle_v1_set_minimized(handle); }
void Toplevel::close() { zwlr_foreign_toplevel_handle_v1_close(handle); }
void Toplevel::setMaximized(bool on)
{
    if (on)
        zwlr_foreign_toplevel_handle_v1_set_maximized(handle);
    else
        zwlr_foreign_toplevel_handle_v1_unset_maximized(handle);
}

void Toplevel::setButton(wl_surface *bar, const QRect &at)
{
    const bool same = bar == buttonOn && at == button;
    buttonOn = bar;
    button = at;
    if (bar && !same)
        zwlr_foreign_toplevel_handle_v1_set_rectangle(handle, bar, at.x(), at.y(), at.width(), at.height());
}

bool Toplevels::isDesktopShown() const
{
    if (d->desktop)
        return d->desktopShown;
    return !d->hidden.isEmpty() && std::all_of(d->windows.cbegin(), d->windows.cend(), [](const Toplevel *t) { return t->minimized; });
}

void Toplevels::toggleShowDesktop()
{
    if (d->desktop) {
        labw10_show_desktop_v1_toggle(d->desktop);
        return;
    }
    const bool shown = isDesktopShown();
    const auto hidden = std::exchange(d->hidden, {});
    if (shown) {
        for (const auto &t : hidden)
            if (t)
                t->activate();
        return;
    }
    for (Toplevel *t : std::as_const(d->windows)) {
        if (!t->minimized) {
            d->hidden.append(t);
            t->minimize();
        }
    }
}

// --- capture ------------------------------------------------------------------------------------

namespace {
struct Shot {
    wl_shm *shm;
    ext_image_capture_source_v1 *source = nullptr;
    ext_image_copy_capture_session_v1 *session = nullptr;
    ext_image_copy_capture_frame_v1 *frame = nullptr;
    wl_buffer *buffer = nullptr;
    void *memory = MAP_FAILED;
    size_t bytes = 0;
    int width = 0, height = 0;
    QImage::Format format = QImage::Format_Invalid;
    uint32_t wlFormat = 0;
    QSize fit;
    std::function<void(const QImage &)> done;

    void finish(bool ok)
    {
        QImage img;
        if (ok) {
            const QImage full(static_cast<const uchar *>(memory), width, height, width * 4, format);
            img = full.scaled(full.size().boundedTo(fit) == full.size() ? full.size() : full.size().scaled(fit, Qt::KeepAspectRatio),
                              Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
        auto callback = std::move(done);
        if (frame) ext_image_copy_capture_frame_v1_destroy(frame);
        if (session) ext_image_copy_capture_session_v1_destroy(session);
        if (source) ext_image_capture_source_v1_destroy(source);
        if (buffer) wl_buffer_destroy(buffer);
        if (memory != MAP_FAILED) munmap(memory, bytes);
        delete this;
        callback(img);
    }

    bool allocate()
    {
        bytes = size_t(width) * height * 4;
        const int fd = memfd_create("labw10-preview", MFD_CLOEXEC);
        if (fd < 0)
            return false;
        if (ftruncate(fd, bytes) == 0)
            memory = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (memory != MAP_FAILED) {
            wl_shm_pool *pool = wl_shm_create_pool(shm, fd, bytes);
            buffer = wl_shm_pool_create_buffer(pool, 0, width, height, width * 4, wlFormat);
            wl_shm_pool_destroy(pool);
        }
        ::close(fd);
        return buffer;
    }
};

const ext_image_copy_capture_frame_v1_listener frameListener = {
    .transform = [](void *, auto *, uint32_t) {},
    .damage = [](void *, auto *, int32_t, int32_t, int32_t, int32_t) {},
    .presentation_time = [](void *, auto *, uint32_t, uint32_t, uint32_t) {},
    .ready = [](void *s, auto *) { static_cast<Shot *>(s)->finish(true); },
    .failed = [](void *s, auto *, uint32_t) { static_cast<Shot *>(s)->finish(false); },
};

const ext_image_copy_capture_session_v1_listener sessionListener = {
    .buffer_size = [](void *s, auto *, uint32_t w, uint32_t h) { static_cast<Shot *>(s)->width = w; static_cast<Shot *>(s)->height = h; },
    .shm_format = [](void *p, auto *, uint32_t f) {
        auto *s = static_cast<Shot *>(p);
        QImage::Format q = QImage::Format_Invalid;
        switch (f) {
        case WL_SHM_FORMAT_ARGB8888: q = QImage::Format_ARGB32_Premultiplied; break;
        case WL_SHM_FORMAT_XRGB8888: q = QImage::Format_RGB32; break;
        case WL_SHM_FORMAT_ABGR8888: q = QImage::Format_RGBA8888_Premultiplied; break;
        case WL_SHM_FORMAT_XBGR8888: q = QImage::Format_RGBX8888; break;
        default: return;
        }
        if (s->format == QImage::Format_Invalid || f == WL_SHM_FORMAT_ARGB8888) {
            s->format = q;
            s->wlFormat = f;
        }
    },
    .dmabuf_device = [](void *, auto *, wl_array *) {},
    .dmabuf_format = [](void *, auto *, uint32_t, wl_array *) {},
    .done = [](void *p, auto *session) {
        auto *s = static_cast<Shot *>(p);
        if (s->frame) // the window was resized while waiting; the first size is good enough
            return;
        if (s->format == QImage::Format_Invalid || s->width <= 0 || s->height <= 0 || !s->allocate())
            return s->finish(false);
        s->frame = ext_image_copy_capture_session_v1_create_frame(session);
        ext_image_copy_capture_frame_v1_add_listener(s->frame, &frameListener, s);
        ext_image_copy_capture_frame_v1_attach_buffer(s->frame, s->buffer);
        ext_image_copy_capture_frame_v1_damage_buffer(s->frame, 0, 0, s->width, s->height);
        ext_image_copy_capture_frame_v1_capture(s->frame);
    },
    .stopped = [](void *s, auto *) { static_cast<Shot *>(s)->finish(false); },
};
} // namespace

bool Toplevels::canCapture() const { return d->list && d->sources && d->copier && d->shm; }

void Toplevels::capture(Toplevel *window, const QSize &fitInto, std::function<void(const QImage &)> done)
{
    // The two window lists have no common id, so match by program and title, and by order among equals.
    int nth = 0;
    for (Toplevel *t : std::as_const(d->windows)) {
        if (t == window)
            break;
        nth += t->appId == window->appId && t->title == window->title;
    }
    CaptureHandle *match = nullptr;
    for (CaptureHandle *c : std::as_const(d->captures)) {
        if (c->appId == window->appId && c->title == window->title && nth-- == 0) {
            match = c;
            break;
        }
    }
    if (!canCapture() || !match) {
        QTimer::singleShot(0, this, [done] { done({}); });
        return;
    }
    auto *s = new Shot{d->shm};
    s->fit = fitInto;
    s->done = std::move(done);
    s->source = ext_foreign_toplevel_image_capture_source_manager_v1_create_source(d->sources, match->handle);
    s->session = ext_image_copy_capture_manager_v1_create_session(d->copier, s->source, 0);
    ext_image_copy_capture_session_v1_add_listener(s->session, &sessionListener, s);
}
