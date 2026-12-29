// SPDX-License-Identifier: GPL-2.0-or-later
#include "capture.h"

#include <QGuiApplication>
#include <QPainter>
#include <QTimer>
#include <QTransform>
#include <qguiapplication_platform.h>
#include <qscreen_platform.h>

#include <cmath>
#include <cstring>
#include <memory>
#include <sys/mman.h>
#include <unistd.h>

extern "C" {
#include "ext-image-capture-source-v1.h"
#include "ext-image-copy-capture-v1.h"
}

static wl_shm *shm;
static ext_image_copy_capture_manager_v1 *copier;
static ext_output_image_capture_source_manager_v1 *outputs;

namespace {
// A picture on its way
struct Shot {
    std::function<void(QImage)> done;
    ext_image_capture_source_v1 *source = nullptr;
    ext_image_copy_capture_session_v1 *session = nullptr;
    ext_image_copy_capture_frame_v1 *frame = nullptr;
    wl_buffer *buffer = nullptr;
    QImage picture; // gives its memory back by itself
    int width = 0, height = 0;
    QImage::Format format = QImage::Format_Invalid;
    uint32_t wlFormat = 0, turned = WL_OUTPUT_TRANSFORM_NORMAL;

    void finish(bool ok)
    {
        if (frame) ext_image_copy_capture_frame_v1_destroy(frame);
        if (session) ext_image_copy_capture_session_v1_destroy(session);
        if (source) ext_image_capture_source_v1_destroy(source);
        if (buffer) wl_buffer_destroy(buffer);
        const auto callback = std::move(done);
        QImage result = ok ? std::move(picture) : QImage();
        if (!result.isNull() && turned % 4)
            result = result.transformed(QTransform().rotate(90 * (turned % 4)));
        if (!result.isNull() && turned >= WL_OUTPUT_TRANSFORM_FLIPPED)
            result = result.transformed(QTransform::fromScale(-1, 1));
        delete this;
        callback(std::move(result));
    }

    bool allocate()
    {
        struct Memory { void *at; size_t bytes; };
        const size_t bytes = size_t(width) * height * 4;
        const int fd = memfd_create("labw10-picture", MFD_CLOEXEC);
        if (fd < 0)
            return false;
        void *at = ftruncate(fd, bytes) == 0 ? mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
        if (at != MAP_FAILED) {
            picture = QImage(static_cast<uchar *>(at), width, height, width * 4, format, [](void *p) {
                auto *m = static_cast<Memory *>(p);
                munmap(m->at, m->bytes);
                delete m;
            }, new Memory{at, bytes});
            wl_shm_pool *pool = wl_shm_create_pool(shm, fd, bytes);
            buffer = wl_shm_pool_create_buffer(pool, 0, width, height, width * 4, wlFormat);
            wl_shm_pool_destroy(pool);
        }
        ::close(fd);
        return buffer;
    }
};
} // namespace

static const ext_image_copy_capture_frame_v1_listener frameListener = {
    .transform = [](void *s, auto *, uint32_t how) { static_cast<Shot *>(s)->turned = how; },
    .damage = [](void *, auto *, int32_t, int32_t, int32_t, int32_t) {},
    .presentation_time = [](void *, auto *, uint32_t, uint32_t, uint32_t) {},
    .ready = [](void *s, auto *) { static_cast<Shot *>(s)->finish(true); },
    .failed = [](void *s, auto *, uint32_t) { static_cast<Shot *>(s)->finish(false); },
};

static const ext_image_copy_capture_session_v1_listener sessionListener = {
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

static const wl_registry_listener registryListener = {
    .global = [](void *, wl_registry *r, uint32_t name, const char *interface, uint32_t) {
        const auto bind = [&](const wl_interface &i) { return std::strcmp(interface, i.name) ? nullptr : wl_registry_bind(r, name, &i, 1); };
        if (void *p = bind(wl_shm_interface))
            shm = static_cast<wl_shm *>(p);
        else if (void *p = bind(ext_image_copy_capture_manager_v1_interface))
            copier = static_cast<ext_image_copy_capture_manager_v1 *>(p);
        else if (void *p = bind(ext_output_image_capture_source_manager_v1_interface))
            outputs = static_cast<ext_output_image_capture_source_manager_v1 *>(p);
    },
    .global_remove = [](void *, wl_registry *, uint32_t) {},
};

void Capture::prepare()
{
    static bool asked = false;
    if (auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>(); app && !std::exchange(asked, true))
        wl_registry_add_listener(wl_display_get_registry(app->display()), &registryListener, nullptr);
}

bool Capture::isPossible() { return shm && copier; }

void Capture::take(ext_image_capture_source_v1 *source, std::function<void(QImage)> done)
{
    auto *s = new Shot{std::move(done), source};
    s->session = ext_image_copy_capture_manager_v1_create_session(copier, source, 0);
    ext_image_copy_capture_session_v1_add_listener(s->session, &sessionListener, s);
}

void Capture::screens(std::function<void(const QList<Screen> &)> done)
{
    struct All {
        QList<Screen> list;
        qsizetype open;
        std::function<void(const QList<Screen> &)> done;
        void finish()
        {
            if (!done)
                return;
            list.removeIf([](const Screen &s) { return !s.screen || s.picture.isNull(); });
            std::exchange(done, {})(list);
        }
    };
    const auto all = std::make_shared<All>();
    all->done = std::move(done);
    if (isPossible() && outputs)
        for (QScreen *s : QGuiApplication::screens())
            all->list.append(Screen{s, s->geometry(), {}});
    all->open = all->list.size();
    for (qsizetype i = 0; i < all->list.size(); ++i) {
        auto *native = all->list[i].screen->nativeInterface<QNativeInterface::QWaylandScreen>();
        take(ext_output_image_capture_source_manager_v1_create_source(outputs, native->output()), [all, i](QImage picture) {
            Screen &s = all->list[i];
            if (!all->done) // too late
                return;
            if (s.screen && !picture.isNull()) {
                s.picture = std::move(picture);
                s.picture.setDevicePixelRatio(qRound(s.picture.width() * 120.0 / s.place.width()) / 120.0); // Wayland counts scales in steps of 1/120
            }
            if (--all->open == 0)
                all->finish();
        });
    }
    QTimer::singleShot(all->list.isEmpty() ? 0 : 1000, qGuiApp, [all] { all->finish(); }); // a dark screen gives no answer
}

QRect Capture::around(const QList<Screen> &screens)
{
    QRect all;
    for (const Screen &s : screens)
        all |= s.place;
    return all;
}

namespace {
struct Piece {
    QImage picture;
    double scale = 1;
    QPointF from; // where its first pixel is among all screens
};
} // namespace

// The pixels that an area touches
static QRect pixels(const QRectF &r, double scale)
{
    const auto down = [scale](double v) { return int(std::floor(v * scale + 1e-6)); };
    const auto up = [scale](double v) { return int(std::ceil(v * scale - 1e-6)); };
    return {QPoint(down(r.left()), down(r.top())), QPoint(up(r.right()) - 1, up(r.bottom()) - 1)};
}

static Piece pieceOf(const QList<Capture::Screen> &screens, QRectF area)
{
    QList<const Capture::Screen *> on;
    QRectF there;
    double scale = 0;
    for (const Capture::Screen &s : screens) {
        if (!QRectF(s.place).intersects(area))
            continue;
        on << &s;
        there |= s.place;
        scale = qMax(scale, s.picture.devicePixelRatio());
    }
    area &= there;
    if (on.isEmpty() || area.isEmpty())
        return {};
    if (on.size() == 1) { // exactly the pixels of the screen
        const Capture::Screen &s = *on.constFirst();
        const QRect r = pixels(area.translated(-s.place.topLeft()), scale) & s.picture.rect();
        QImage picture = s.picture.copy(r);
        picture.setDevicePixelRatio(1);
        return {picture, scale, s.place.topLeft() + QPointF(r.topLeft()) / scale};
    }
    const QRect whole = pixels(area, scale);
    const QPointF from = QPointF(whole.topLeft()) / scale;
    QImage picture(whole.size(), QImage::Format_RGB32);
    picture.fill(Qt::black);
    QPainter p(&picture);
    for (const Capture::Screen *s : std::as_const(on)) {
        const double own = s->picture.devicePixelRatio();
        const QRectF part = area & s->place;
        p.setRenderHint(QPainter::SmoothPixmapTransform, own != scale);
        p.drawImage(QRectF((part.topLeft() - from) * scale, part.size() * scale), s->picture, QRectF((part.topLeft() - s->place.topLeft()) * own, part.size() * own));
    }
    return {picture, scale, from};
}

QImage Capture::cut(const QList<Screen> &screens, const QRectF &area) { return pieceOf(screens, area).picture; }

QImage Capture::cut(const QList<Screen> &screens, const QPainterPath &shape)
{
    Piece piece = pieceOf(screens, shape.boundingRect());
    if (piece.picture.isNull())
        return {};
    piece.picture = piece.picture.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QImage inside(piece.picture.size(), QImage::Format_ARGB32_Premultiplied);
    inside.fill(Qt::transparent);
    QPainter p(&inside);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(piece.scale, piece.scale);
    p.translate(-piece.from);
    p.fillPath(shape, Qt::black);
    p.end();
    p.begin(&piece.picture);
    p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    p.drawImage(0, 0, inside);
    return piece.picture;
}
