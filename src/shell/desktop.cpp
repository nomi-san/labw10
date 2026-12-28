// SPDX-License-Identifier: GPL-2.0-or-later
#include "desktop.h"
#include "background.h"
#include "canvas.h"
#include "common/data.h"
#include "common/effects.h"
#include "look.h"

#include <QBackingStore>
#include <QCoreApplication>
#include <QPaintEvent>
#include <QPainter>
#include <QSettings>
#include <QThreadPool>
#include <QWindow>

using W = LayerShellQt::Window;

Wallpaper::Wallpaper(QScreen *screen) : m_screen(screen)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setScreen(screen);
    resize(screen->size());
    Look::panel(this, QStringLiteral("labw10-wallpaper"), W::LayerBackground, W::Anchors(W::AnchorTop | W::AnchorBottom | W::AnchorLeft | W::AnchorRight),
                -1, W::KeyboardInteractivityOnDemand);
    windowHandle()->setScreen(screen);
    if (Canvas::possible()) {
        setUpdatesEnabled(false); // Qt then takes no buffers for this window
        m_canvas = new Canvas(windowHandle(), [this](QPainter &p, const QRegion &dirty) { paint(p, dirty); }, this);
        connect(m_canvas, &Canvas::painted, this, &Wallpaper::appear);
        connect(m_canvas, &Canvas::failed, this, [this] {
            m_canvas->deleteLater();
            m_canvas = nullptr;
            m_complete = {};
            setUpdatesEnabled(true);
        });
    }
    // Wayland does not tell a window where it is, but menus are placed relative to it.
    const auto takePlace = [this, screen] { setGeometry(screen->geometry()); };
    takePlace();
    connect(screen, &QScreen::geometryChanged, this, takePlace);
    m_forget.setSingleShot(true);
    m_forget.setInterval(5000);
    connect(&m_forget, &QTimer::timeout, this, [this] {
        if (drawsElsewhere() || !m_next.isNull())
            return m_forget.start();
        keepPatches();
        m_now = {};
    });
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(1.0);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        if (v.toDouble() - m_part >= 0.08) { // a dozen steps
            m_part = v.toDouble();
            paintAgain(rect());
        }
    });
    connect(&m_fade, &QVariantAnimation::finished, this, [this] {
        m_now = std::exchange(m_next, {});
        paintAgain(rect());
    });
    m_scene = Background::instance()->scene();
    connect(Background::instance(), &Background::changed, this, &Wallpaper::change);
    QTimer::singleShot(3000, this, &Wallpaper::appear); // whatever happens
}

void Wallpaper::letFollow(QWidget *w)
{
    if (!m_there) {
        w->setUpdatesEnabled(false);
        m_followers << w;
    }
}

void Wallpaper::appear()
{
    m_there = true;
    for (const QPointer<QWidget> &w : std::exchange(m_followers, {})) {
        if (!w)
            continue;
        w->setUpdatesEnabled(true);
        if (w->windowHandle() && w->windowHandle()->isExposed()) // otherwise it is painted as soon as it is
            w->repaint(); // Qt does not notice by itself that everything is still to be painted
    }
}

Wallpaper::Shot Wallpaper::shot(const Backdrop::Scene &scene) const
{
    const qreal dpr = devicePixelRatioF();
    const QSize own = (QSizeF(size()) * dpr).toSize();
    const QString keep = m_screen && Backdrop::kind() != u"slideshow" ? m_screen->name() : QString();
    if (scene.fit != Backdrop::Span || !m_screen)
        return {scene, own, QRect({}, own), keep};
    const QRect all = m_screen->virtualGeometry();
    return {scene, (QSizeF(all.size()) * dpr).toSize(), QRect((QPointF(m_screen->geometry().topLeft() - all.topLeft()) * dpr).toPoint(), own), keep};
}

void Wallpaper::change()
{
    m_scene = Background::instance()->scene();
    m_again = m_reading;
    if (!m_reading)
        read();
}

// Reading a large photo takes a moment, in which the taskbar must not stand still. One after the other, because it also takes a lot of memory.
void Wallpaper::read()
{
    m_reading = true;
    QThreadPool::globalInstance()->start([s = shot(m_scene), self = QPointer(this)] {
        QMetaObject::invokeMethod(qApp, [picture = Backdrop::paintKept(s.scene, s.desk, s.part, s.keep), self] {
            if (!self)
                return;
            self->m_reading = false;
            if (std::exchange(self->m_again, false))
                self->read();
            else
                self->fadeTo(QPixmap::fromImage(picture));
        });
    });
}

void Wallpaper::fadeTo(const QPixmap &next)
{
    m_fade.stop();
    if (!m_next.isNull())
        m_now = std::exchange(m_next, {});
    if (m_now.size() != next.size())
        m_now = recall();
    if (m_now.size() != next.size()) { // the window has not been painted yet, or it has another size now
        m_now = next;
        return paintAgain(rect());
    }
    m_next = next;
    m_part = 0;
    m_forget.stop();
    m_fade.setDuration(Effects::time(Effects::Motion, 600));
    m_fade.start();
}

void Wallpaper::screensMoved()
{
    if (m_scene.fit == Backdrop::Span) {
        m_now = {};
        m_complete = {};
        paintAgain(rect());
    }
}

QRect Wallpaper::pixels(const QRect &r) const
{
    const qreal d = devicePixelRatioF();
    return QRectF(r.x() * d, r.y() * d, r.width() * d, r.height() * d).toAlignedRect();
}

QRect Wallpaper::part(const QRect &r) const
{
    const qreal d = devicePixelRatioF();
    return QRectF(r.x() / d, r.y() / d, r.width() / d, r.height() / d).toAlignedRect();
}

void Wallpaper::keepPatches()
{
    m_patches.clear();
    m_patched = {};
    if (m_now.isNull())
        return;
    for (const QRect &r : iconAreas()) {
        const QRect at = pixels(part(r)) & QRect(QPoint(), m_now.size());
        m_patches.append({at, m_now.copy(at).toImage()});
        m_patched += at;
    }
}

void Wallpaper::paintAgain(const QRegion &r)
{
    QRegion parts;
    for (const QRect &p : r)
        parts += pixels(p);
    if (m_now.isNull() && m_next.isNull() && !(parts - m_patched).isEmpty())
        m_now = recall(); // before Qt begins to paint, because it empties that part of the window first
    m_canvas ? m_canvas->update(parts) : update(r);
}

// The background without icons, from what the window shows and the patches behind the icons. That is much faster than reading the photo.
QPixmap Wallpaper::recall() const
{
    const QBackingStore *store = m_canvas ? nullptr : backingStore();
    const QImage *shown = !isComplete() ? nullptr : m_canvas ? m_canvas->shown() : store ? dynamic_cast<const QImage *>(const_cast<QBackingStore *>(store)->paintDevice()) : nullptr;
    if (!shown || shown->size() != (QSizeF(size()) * devicePixelRatioF()).toSize())
        return {};
    QImage whole = shown->copy();
    whole.setDevicePixelRatio(1);
    whole.reinterpretAsFormat(QImage::Format_RGB32);
    QPainter p(&whole);
    for (const Patch &k : m_patches)
        p.drawImage(k.at.topLeft(), k.picture);
    p.end();
    return QPixmap::fromImage(std::move(whole));
}

bool Wallpaper::event(QEvent *e)
{
    if (e->type() == QEvent::Resize || e->type() == QEvent::Hide || e->type() == QEvent::DevicePixelRatioChange || e->type() == QEvent::ScreenChangeInternal) {
        if (!m_canvas || e->type() == QEvent::Hide)
            m_complete = {};
        else
            paintAgain(rect()); // If only the scale is new, the pixels of the background stay the same.
    }
    return QWidget::event(e);
}

void Wallpaper::paintEvent(QPaintEvent *e)
{
    QRegion dirty;
    for (const QRect &r : e->region())
        dirty += pixels(r);
    QPainter p(this);
    p.scale(1 / devicePixelRatioF(), 1 / devicePixelRatioF());
    paint(p, dirty);
    QMetaObject::invokeMethod(this, &Wallpaper::appear, Qt::QueuedConnection);
}

void Wallpaper::paint(QPainter &p, const QRegion &dirty)
{
    const Shot s = shot(m_scene);
    if (m_next.isNull() && m_now.size() != s.part.size() && isComplete() && (dirty - m_patched).isEmpty()) {
        for (const Patch &k : std::as_const(m_patches))
            if (dirty.intersects(k.at))
                p.drawImage(k.at.topLeft(), k.picture);
    } else {
        if (m_next.isNull() && m_now.size() != s.part.size())
            m_now = QPixmap::fromImage(Backdrop::paintKept(s.scene, s.desk, s.part, s.keep));
        const auto draw = [&](const QPixmap &whole) {
            for (const QRect &r : dirty)
                p.drawPixmap(r.topLeft(), whole, r);
        };
        draw(m_now);
        if (!m_next.isNull()) {
            p.setOpacity(m_part);
            draw(m_next);
            p.setOpacity(1);
        } else {
            m_forget.start();
        }
    }
    if ((QRegion(pixels(rect())) - dirty).isEmpty())
        m_complete = pixels(rect()).size();
    paintIcons(p, dirty);
}

Watermark::Watermark(QScreen *screen)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlag(Qt::WindowTransparentForInput);
    setFixedSize(480, 90);
    setScreen(screen);
    auto *ls = Look::panel(this, QStringLiteral("labw10-watermark"), W::LayerOverlay, W::Anchors(W::AnchorBottom | W::AnchorRight), 0);
    Q_UNUSED(ls)
    windowHandle()->setScreen(screen);
    reload();
}

void Watermark::reload()
{
    const QString mode = Labw10::settings().value(QStringLiteral("watermark"), QStringLiteral("off")).toString().toLower();
    const QString what = mode == u"windows" ? QStringLiteral("Windows") : mode == u"linux" ? QStringLiteral("Linux") : QString();
    m_title = QStringLiteral("Activate ") + what;
    m_text = QStringLiteral("Go to Settings to activate %1.").arg(what);
    setVisible(!what.isEmpty());
    update();
}

void Watermark::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    Look::clear(p, rect());
    QFont large = Labw10::uiFont(), small = large;
    large.setPixelSize(20);
    small.setPixelSize(15);
    // The longer line ends 56 px from the edge of the screen. The lines stand 60 and 39 px above the taskbar.
    const int x = width() - 56 - qMax(QFontMetrics(large).horizontalAdvance(m_title), QFontMetrics(small).horizontalAdvance(m_text));
    // Drawn twice, a pixel apart, so that it stays readable on white windows too.
    for (const QColor &c : {QColor(0, 0, 0, 0x30), QColor(0xff, 0xff, 0xff, 0x8c)}) {
        const int o = c.red() ? 0 : 1;
        p.setPen(c);
        p.setFont(large);
        p.drawText(x + o, height() - 60 + o, m_title);
        p.setFont(small);
        p.drawText(x + o, height() - 39 + o, m_text);
    }
}
