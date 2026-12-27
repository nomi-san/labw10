// SPDX-License-Identifier: GPL-2.0-or-later
#include "desktop.h"
#include "background.h"
#include "canvas.h"
#include "common/data.h"
#include "look.h"

#include <QCoreApplication>
#include <QPainter>
#include <QSettings>
#include <QThreadPool>
#include <QWindow>

using W = LayerShellQt::Window;

Wallpaper::Wallpaper(QScreen *screen) : m_screen(screen)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setWindowFlag(Qt::WindowTransparentForInput);
    setScreen(screen);
    resize(screen->size());
    auto *ls = Look::panel(this, QStringLiteral("labw10-wallpaper"), W::LayerBackground,
                           W::Anchors(W::AnchorTop | W::AnchorBottom | W::AnchorLeft | W::AnchorRight), -1);
    Q_UNUSED(ls)
    windowHandle()->setScreen(screen);
    if (Canvas::possible()) {
        setUpdatesEnabled(false); // Qt then takes no buffers for this window
        m_canvas = new Canvas(windowHandle(), [this](QPainter &p, const QRegion &) { paint(p); }, this);
        connect(m_canvas, &Canvas::failed, this, [this] {
            m_canvas->deleteLater();
            m_canvas = nullptr;
            setUpdatesEnabled(true);
        });
    }
    // The canvas still holds what was painted, and it is rarely painted again.
    m_forget.setSingleShot(true);
    m_forget.setInterval(5000);
    connect(&m_forget, &QTimer::timeout, this, [this] { m_now = {}; });
    m_fade.setDuration(600);
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(1.0);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        if (v.toDouble() - m_part >= 0.08) { // a dozen steps
            m_part = v.toDouble();
            paintAgain();
        }
    });
    connect(&m_fade, &QVariantAnimation::finished, this, [this] {
        m_now = std::exchange(m_next, {});
        paintAgain();
    });
    m_scene = Background::instance()->scene();
    connect(Background::instance(), &Background::changed, this, &Wallpaper::change);
}

Wallpaper::Shot Wallpaper::shot(const Backdrop::Scene &scene) const
{
    const qreal dpr = devicePixelRatioF();
    const QSize own = (QSizeF(size()) * dpr).toSize();
    if (scene.fit != Backdrop::Span || !m_screen)
        return {scene, own, QRect({}, own)};
    const QRect all = m_screen->virtualGeometry();
    return {scene, (QSizeF(all.size()) * dpr).toSize(), QRect((QPointF(m_screen->geometry().topLeft() - all.topLeft()) * dpr).toPoint(), own)};
}

void Wallpaper::change()
{
    const Shot before = shot(m_scene), after = shot(Background::instance()->scene());
    m_scene = after.scene;
    m_fade.stop();
    m_next = {};
    // Reading a large photo takes a moment, in which the taskbar must not stand still.
    QThreadPool::globalInstance()->start([before, after, job = ++m_job, self = QPointer(this)] {
        const QImage a = Backdrop::paint(before.scene, before.desk, before.part), b = Backdrop::paint(after.scene, after.desk, after.part);
        QMetaObject::invokeMethod(qApp, [a, b, job, self] {
            if (!self || self->m_job != job)
                return;
            self->m_now = QPixmap::fromImage(a);
            self->m_next = QPixmap::fromImage(b);
            self->m_part = 0;
            self->m_forget.stop();
            self->m_fade.start();
        });
    });
}

void Wallpaper::screensMoved()
{
    if (m_scene.fit == Backdrop::Span) {
        m_now = {};
        paintAgain();
    }
}

void Wallpaper::paintAgain()
{
    if (m_canvas)
        m_canvas->update(QRect({}, (QSizeF(size()) * devicePixelRatioF()).toSize()));
    else
        update();
}

bool Wallpaper::event(QEvent *e)
{
    if (m_canvas && (e->type() == QEvent::Resize || e->type() == QEvent::DevicePixelRatioChange))
        paintAgain();
    return QWidget::event(e);
}

void Wallpaper::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.scale(1 / devicePixelRatioF(), 1 / devicePixelRatioF());
    paint(p);
}

void Wallpaper::paint(QPainter &p)
{
    const Shot s = shot(m_scene);
    if (m_next.isNull() && m_now.size() != s.part.size())
        m_now = QPixmap::fromImage(Backdrop::paint(s.scene, s.desk, s.part));
    p.drawPixmap(0, 0, m_now);
    if (!m_next.isNull()) {
        p.setOpacity(m_part);
        p.drawPixmap(0, 0, m_next);
    } else {
        m_forget.start();
    }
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
