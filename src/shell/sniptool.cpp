// SPDX-License-Identifier: GPL-2.0-or-later
#include "sniptool.h"
#include "common/accent.h"
#include "common/data.h"
#include "common/effects.h"
#include "common/frames.h"
#include "common/pipes.h"
#include "flyout.h"
#include "look.h"
#include "preview.h"
#include "shell.h"
#include "snips.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QKeyEvent>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QToolTip>
#include <QWindow>

using W = LayerShellQt::Window;

// Measured on Windows 10, in ms and in pixels at 100%
static constexpr int coming = 350, going = 250, darkGoing = 200, lineGoing = 100, flashing = 300;
static constexpr int cell = 48, symbolSize = 16, barWidth = 5 * cell + 1;
static constexpr double darkness = 0.6;
static const struct { const char *symbol, *name; } buttons[] = {
    {"snip-rectangle", QT_TRANSLATE_NOOP("SnipTool", "Rectangular Snip")},
    {"snip-freeform", QT_TRANSLATE_NOOP("SnipTool", "Freeform Snip")},
    {"snip-window", QT_TRANSLATE_NOOP("SnipTool", "Window Snip")},
    {"fit", QT_TRANSLATE_NOOP("SnipTool", "Fullscreen Snip")},
    {"snip-close", QT_TRANSLATE_NOOP("SnipTool", "Close Snipping")},
};

// Covers one screen with its frozen picture
class SnipView : public QWidget
{
public:
    SnipView(SnipTool *tool, const Capture::Screen &screen, bool main) : m_tool(tool), m_screen(screen), m_main(main)
    {
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAttribute(Qt::WA_DeleteOnClose);
        setMouseTracking(true);
        setWindowTitle(SnipTool::tr("Screen snip"));
        setScreen(screen.screen);
        resize(screen.place.size());
        Look::panel(this, QStringLiteral("labw10-snip"), W::LayerOverlay, W::Anchors(W::AnchorTop | W::AnchorBottom | W::AnchorLeft | W::AnchorRight), -1,
                    main ? W::KeyboardInteractivityExclusive : W::KeyboardInteractivityNone);
        windowHandle()->setScreen(screen.screen);
        setGeometry(screen.place);
        point();
    }

    // Everything that differs between two bright areas
    void change(const QRectF &a, const QRectF &b) { QWidget::update((QRegion(local(a)) ^ QRegion(local(b))) + frame(a) + frame(b)); }
    void change(const QRectF &all) { QWidget::update(local(all).adjusted(-glow, -glow, glow, glow)); }
    void stopInput()
    {
        windowHandle()->setFlag(Qt::WindowTransparentForInput);
        W::get(windowHandle())->setKeyboardInteractivity(W::KeyboardInteractivityNone);
    }
    void point() { setCursor(m_over >= 0 || m_tool->m_mode == SnipTool::Window ? Qt::ArrowCursor : Qt::CrossCursor); }

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton || m_tool->m_leaving)
            return;
        m_focus = -1;
        m_held = m_over;
        if (m_held < 0)
            m_tool->press(among(e));
        QWidget::update(bar());
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        const int over = m_tool->m_drawing ? -1 : buttonAt(e->position().toPoint());
        if (std::exchange(m_over, over) != over) {
            QWidget::update(bar());
            point();
        }
        m_tool->move(over < 0 ? among(e) : QPointF(-1e6, -1e6)); // no window lights up below the bar
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton || m_tool->m_leaving)
            return;
        const int held = std::exchange(m_held, -1);
        if (held < 0)
            m_tool->release(among(e));
        else if (held == m_over)
            m_tool->choose(held);
    }
    void leaveEvent(QEvent *) override
    {
        m_over = -1;
        QWidget::update(bar());
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        const int step = e->key() == Qt::Key_Tab || e->key() == Qt::Key_Right ? 1 : e->key() == Qt::Key_Backtab || e->key() == Qt::Key_Left ? SnipTool::ButtonCount - 1 : 0;
        if (e->key() == Qt::Key_Escape)
            m_tool->leave();
        else if (step)
            m_focus = m_focus < 0 ? m_tool->m_mode : (m_focus + step) % SnipTool::ButtonCount;
        else if (m_focus >= 0 && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || e->key() == Qt::Key_Space))
            m_tool->choose(m_focus);
        QWidget::update(bar());
    }
    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::ToolTip && m_main) {
            auto *h = static_cast<QHelpEvent *>(e);
            if (const int i = buttonAt(h->pos()); i >= 0)
                QToolTip::showText(h->globalPos(), SnipTool::tr(buttons[i].name), this, button(i));
            else
                QToolTip::hideText();
            return true;
        }
        return QWidget::event(e);
    }

private:
    static constexpr int glow = 9;
    QPointF among(QMouseEvent *e) const { return e->position() + m_screen.place.topLeft(); }
    QRect local(const QRectF &r) const { return r.translated(-m_screen.place.topLeft()).toAlignedRect(); }
    QRegion frame(const QRectF &r) const { const QRect l = local(r); return QRegion(l.adjusted(-glow, -glow, glow, glow)) - l.adjusted(1, 1, -1, -1); }
    QRect bar() const { return m_main ? QRect(qRound((width() - barWidth - 2) / 2.0) + 1, 1 - qRound(cell * (1 - m_tool->m_bar)), barWidth, cell) : QRect(); }
    QRect button(int i) const { return {bar().x() + i * cell + (i == SnipTool::Close), bar().y(), cell, cell}; }
    int buttonAt(const QPoint &p) const
    {
        for (int i = 0; m_main && i < SnipTool::ButtonCount; ++i)
            if (button(i).contains(p))
                return i;
        return -1;
    }
    void paintLine(QPainter &p, const QRectF &bright) const;
    void paintBar(QPainter &p) const;

    SnipTool *const m_tool;
    const Capture::Screen m_screen;
    const bool m_main;
    int m_over = -1, m_held = -1, m_focus = -1; // buttons
};

void SnipView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QImage &picture = m_screen.picture;
    const double scale = picture.devicePixelRatio();
    p.drawImage(0, 0, picture);
    p.fillRect(rect(), QColor::fromRgbF(0, 0, 0, float(darkness * m_tool->m_dark)));
    if (m_tool->m_mode == SnipTool::Freeform && !m_tool->m_shape.isEmpty()) {
        p.save();
        p.translate(-m_screen.place.topLeft());
        p.setClipPath(m_tool->m_shape);
        p.drawImage(m_screen.place.topLeft(), picture);
        p.setClipping(false);
        p.setRenderHint(QPainter::Antialiasing);
        p.setOpacity(m_tool->m_line);
        for (const int wide : {13, 9, 5})
            p.strokePath(m_tool->m_shape, QPen(QColor(255, 255, 255, 12), wide, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.strokePath(m_tool->m_shape, QPen(Qt::white, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.restore();
    } else if (const QRectF area = m_tool->m_area.translated(-m_screen.place.topLeft()); area.intersects(rect())) {
        const QRect source = Capture::pixels(area, scale);
        const QRectF bright(QPointF(source.topLeft()) / scale, QSizeF(source.size()) / scale);
        p.drawImage(bright, picture, source);
        paintLine(p, bright);
    }
    if (m_tool->m_white > 0) {
        p.fillRect(rect(), QColor::fromRgbF(1, 1, 1, float(0.4 * m_tool->m_white)));
        p.setPen(QPen(QColor::fromRgbF(1, 1, 1, float(m_tool->m_white)), 8));
        p.drawRect(rect());
    }
    if (m_main && m_tool->m_bar > 0)
        paintBar(p);
}

// A white line around the bright area, with a soft glow outside
void SnipView::paintLine(QPainter &p, const QRectF &bright) const
{
    static constexpr double around[glow] = {1, .13, .11, .08, .055, .033, .018, .009, .004};
    for (int i = 0; i < glow; ++i) {
        const QColor c = QColor::fromRgbF(1, 1, 1, float(around[i] * m_tool->m_line));
        const QRectF o = bright.adjusted(-i - 1, -i - 1, i + 1, i + 1);
        p.fillRect(QRectF(o.left(), o.top(), o.width(), 1), c);
        p.fillRect(QRectF(o.left(), o.bottom() - 1, o.width(), 1), c);
        p.fillRect(QRectF(o.left(), o.top() + 1, 1, o.height() - 2), c);
        p.fillRect(QRectF(o.right() - 1, o.top() + 1, 1, o.height() - 2), c);
    }
}

void SnipView::paintBar(QPainter &p) const
{
    p.fillRect(bar(), QColor(0xe6, 0xe6, 0xe6));
    for (int i = 0; i < SnipTool::ButtonCount; ++i) {
        const QRect r = button(i);
        const bool chosen = i == m_tool->m_mode;
        if (chosen)
            p.fillRect(r, Labw10::accent());
        else if (i == m_over)
            p.fillRect(r, QColor(0x8a, 0x8a, 0x8a));
        p.drawPixmap(r.topLeft() + QPoint(cell - symbolSize, cell - symbolSize) / 2, Labw10::symbol(QLatin1StringView(buttons[i].symbol), symbolSize, chosen ? Qt::white : Qt::black, devicePixelRatioF()));
        if (i == m_focus) {
            p.setPen(QPen(chosen ? Qt::white : Qt::black, 2));
            p.drawRect(r.adjusted(1, 1, -1, -1));
        }
    }
    p.fillRect(QRect(button(SnipTool::Close).x() - 1, bar().y() + (cell - 20) / 2, 1, 20), QColor(0, 0, 0, 51));
}

SnipTool *SnipTool::instance()
{
    static auto *t = new SnipTool;
    return t;
}

SnipTool::SnipTool() : QObject(qApp)
{
    m_later.setSingleShot(true);
    connect(&m_later, &QTimer::timeout, this, [this] {
        // Keys do nothing while the screen is locked, but this can happen then.
        QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1/session/auto"), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        ask << QStringLiteral("org.freedesktop.login1.Session") << QStringLiteral("LockedHint");
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask, 1000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            w->deleteLater();
            if (const QDBusPendingReply<QDBusVariant> locked = *w; !locked.isValid() || !locked.value().variant().toBool())
                open();
        });
    });
    m_motion.setStartValue(0);
    connect(&m_motion, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        const double ms = v.toInt();
        static const QEasingCurve curve = [] {
            QEasingCurve c(QEasingCurve::BezierSpline);
            c.addCubicBezierSegment({.1, .9}, {.2, 1}, {1, 1});
            return c;
        }();
        if (!m_leaving) {
            m_dark = ms / coming;
            m_bar = curve.valueForProgress(ms / coming);
        } else {
            m_dark = qMin(m_dark, qMax(0.0, 1 - ms / (m_flash ? lineGoing : darkGoing)));
            m_bar = qMin(m_bar, qMax(0.0, 1 - curve.valueForProgress(qMin(1.0, ms / going))));
            m_line = qMax(0.0, 1 - ms / lineGoing);
            if (m_flash)
                m_white = ms < 167 ? ms / 167 : qMax(0.0, 1 - (ms - 167) / (flashing - 167));
        }
        update();
    });
    connect(&m_motion, &QVariantAnimation::finished, this, [this] {
        if (m_leaving)
            cancel();
    });
    // The pictures no longer fit.
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &SnipTool::cancel);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &SnipTool::cancel);
}

bool SnipTool::isHeld()
{
    const bool held = m_key.isValid() && m_key.elapsed() < 700;
    m_key.start();
    return held;
}

bool SnipTool::run(const QString &what)
{
    bool number = false;
    const int seconds = what.toInt(&number);
    if (number || what.isEmpty()) {
        m_later.stop();
        if (seconds > 0)
            m_later.start(qMin(seconds, 60) * 1000);
        else
            open();
    } else if (what == u"screens") {
        if (!isHeld())
            Capture::screens([](const QList<Capture::Screen> &all) { Snips::instance()->add(Capture::cut(all, Capture::around(all))); });
    } else if (what == u"window") {
        if (!isHeld())
            Toplevels::instance()->places([](const QList<Toplevels::Place> &windows) {
                const auto active = std::find_if(windows.cbegin(), windows.cend(), [](const Toplevels::Place &w) { return w.active; });
                const QRect frame = active == windows.cend() ? QRect() : active->frame; // without a window it is the whole desktop
                Capture::screens([frame](const QList<Capture::Screen> &all) { Snips::instance()->add(Capture::cut(all, frame.isNull() ? Capture::around(all) : frame)); });
            });
    } else {
        return false;
    }
    return true;
}

void SnipTool::saveScreens()
{
    if (isHeld())
        return;
    Capture::screens([](const QList<Capture::Screen> &all) {
        QThreadPool::globalInstance()->start([picture = Capture::cut(all, Capture::around(all))] {
            const QString folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QStringLiteral("/Screenshots");
            QDir().mkpath(folder);
            QSaveFile file(folder + QDateTime::currentDateTime().toString(QStringLiteral("'/Screenshot 'yyyy-MM-dd HHmmss'.png'")));
            if (!file.open(QIODevice::WriteOnly) || file.write(Pipes::png(picture)) < 0 || !file.commit())
                qWarning("cannot save the picture of the screens: %s", qPrintable(file.errorString()));
        });
    });
}

void SnipTool::open()
{
    if (m_leaving)
        cancel();
    if (!m_views.isEmpty())
        return;
    const uint turn = ++m_turn;
    Toplevels::instance()->places([this, turn](const QList<Toplevels::Place> &windows) {
        Capture::screens([this, turn, windows](const QList<Capture::Screen> &screens) {
            if (turn != m_turn || screens.isEmpty())
                return;
            m_windows = windows;
            show(screens);
        });
    });
}

void SnipTool::show(const QList<Capture::Screen> &screens)
{
    // Menus and popups are in the picture now. Their windows would lie above it.
    Flyout::dismissAll();
    Preview::instance()->hideNow();
    while (QWidget *w = QApplication::activePopupWidget())
        if (!w->close())
            break;
    m_screens = screens;
    m_mode = Rectangle;
    m_drawing = m_leaving = m_flash = false;
    m_area = {};
    m_shape = {};
    m_dark = m_bar = m_white = 0;
    m_line = 1;
    QScreen *main = Shell::instance()->mainScreen();
    if (std::none_of(screens.cbegin(), screens.cend(), [main](const Capture::Screen &s) { return s.screen == main; }))
        main = screens.constFirst().screen;
    QList<Capture::Screen> order = screens;
    std::stable_partition(order.begin(), order.end(), [main](const Capture::Screen &s) { return s.screen == main; });
    QList<QRect> covered; // Duplicated screens lie at the same place. A second window there would only hide the bar.
    for (const Capture::Screen &s : std::as_const(order))
        if (std::none_of(covered.cbegin(), covered.cend(), [&s](const QRect &c) { return c.contains(s.place); })) {
            covered << s.place;
            m_views << new SnipView(this, s, s.screen == main);
        }
    const int time = Effects::time(Effects::Popups, coming);
    if (time) {
        Frames::after(m_views.constFirst()->windowHandle());
        m_motion.setEndValue(time);
        m_motion.setDuration(time);
    } else {
        m_dark = m_bar = 1;
    }
    for (SnipView *v : std::as_const(m_views))
        v->show();
    if (time)
        m_motion.start();
}

void SnipTool::leave()
{
    if (m_views.isEmpty() || m_leaving)
        return;
    const int time = Effects::time(Effects::Popups, m_flash ? flashing : going);
    if (!time)
        return cancel();
    m_motion.stop();
    m_leaving = true;
    m_drawing = false;
    for (SnipView *v : std::as_const(m_views))
        v->stopInput(); // the desktop can be used again
    m_motion.setEndValue(time);
    m_motion.setDuration(time);
    m_motion.start();
}

void SnipTool::cancel()
{
    ++m_turn;
    m_later.stop();
    m_leaving = false;
    m_motion.stop();
    for (SnipView *v : std::exchange(m_views, {}))
        v->close();
    m_screens.clear();
    m_windows.clear();
}

void SnipTool::take(const QImage &picture)
{
    if (picture.isNull())
        return;
    leave();
    Snips::instance()->add(picture);
}

void SnipTool::update()
{
    for (SnipView *v : std::as_const(m_views))
        v->update();
}

void SnipTool::light(const QRectF &area)
{
    const QRectF before = std::exchange(m_area, area);
    if (before != area)
        for (SnipView *v : std::as_const(m_views))
            v->change(before, area);
}

QRectF SnipTool::windowAt(const QPointF &at) const
{
    for (const Toplevels::Place &w : m_windows)
        if (QRectF(w.frame).contains(at))
            return w.frame & Capture::around(m_screens);
    for (const Capture::Screen &s : m_screens)
        if (QRectF(s.place).contains(at))
            return s.place;
    return {};
}

void SnipTool::choose(int button)
{
    if (button == Close)
        return leave();
    if (button == Full) {
        m_flash = true;
        return take(Capture::cut(m_screens, Capture::around(m_screens)));
    }
    m_mode = button;
    light({});
    for (SnipView *v : std::as_const(m_views)) {
        v->point();
        v->update();
    }
}

void SnipTool::press(const QPointF &at)
{
    m_drawing = true;
    m_from = at;
    m_shape = QPainterPath(at);
    m_shape.setFillRule(Qt::WindingFill);
}

void SnipTool::move(const QPointF &at)
{
    if (m_leaving)
        return;
    if (m_mode == Window)
        return light(windowAt(at));
    if (!m_drawing)
        return;
    if (m_mode == Rectangle)
        return light(QRectF(m_from, at).normalized() & QRectF(Capture::around(m_screens)));
    if (QLineF(m_shape.currentPosition(), at).length() < 1)
        return;
    const QRectF before = m_shape.boundingRect();
    m_shape.lineTo(at);
    for (SnipView *v : std::as_const(m_views))
        v->change(before | m_shape.boundingRect());
}

void SnipTool::release(const QPointF &at)
{
    if (!m_drawing)
        return;
    move(at);
    m_drawing = false;
    const QRectF area = m_mode == Freeform ? m_shape.boundingRect() : m_area;
    if (area.width() >= 3 && area.height() >= 3) // less is only a click
        return take(m_mode == Freeform ? Capture::cut(m_screens, m_shape) : Capture::cut(m_screens, area));
    m_shape = {};
    light({});
    update();
}
