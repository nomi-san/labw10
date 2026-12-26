// SPDX-License-Identifier: GPL-2.0-or-later
#include "scroll.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>

// Sizes, colours and times are those of Windows' own style files.
const OverlayBar::Style OverlayBar::light{16, 0, 2000, Qt::black, QColor(0x7a, 0x7a, 0x7a), QColor(0xe6, 0xe6, 0xe6, 0xe5)};
const OverlayBar::Style OverlayBar::dark{16, 0, 2000, Qt::white, QColor(0x85, 0x85, 0x85), QColor(0x1f, 0x1f, 0x1f, 0xe5)};
const OverlayBar::Style OverlayBar::start{12, 1, 3000, Qt::white, QColor(0xff, 0xff, 0xff, 0x99), QColor(0xff, 0xff, 0xff, 0x19)};

OverlayBar::OverlayBar(const Style &style, QWidget *in) : QWidget(in), m_style(style)
{
    setCursor(Qt::ArrowCursor);
    hide();
    in->installEventFilter(this);
    for (auto [a, value] : {std::pair(&m_fade, &m_shown), std::pair(&m_grow, &m_open)}) {
        a->setDuration(100);
        connect(a, &QVariantAnimation::valueChanged, this, [this, value](const QVariant &v) { *value = v.toReal(); update(); });
    }
    const auto later = [this](QTimer &t, int ms, auto what) {
        t.setSingleShot(true);
        t.setInterval(ms);
        connect(&t, &QTimer::timeout, this, what);
    };
    later(m_openSoon, 400, [this] { run(m_grow, m_open, 1); });
    later(m_closeSoon, 2000, [this] { run(m_grow, m_open, 0); });
    later(m_hideSoon, m_style.stay, [this] { run(m_fade, m_shown, 0); });
    connect(&m_repeat, &QTimer::timeout, this, &OverlayBar::step);
}

void OverlayBar::run(QVariantAnimation &a, qreal &value, qreal to)
{
    if (value == to && a.state() == QAbstractAnimation::Stopped)
        return;
    a.stop();
    a.setStartValue(value);
    a.setEndValue(to);
    a.start();
}

void OverlayBar::setNumbers(int total, const QRect &area)
{
    m_total = total;
    m_area = area;
    const int w = m_style.size + 2 * m_style.margin;
    setGeometry(area.right() + 1 - w, area.y(), w, area.height());
    setVisible(total > area.height());
    raise();
    setValue(m_value);
    update();
}

void OverlayBar::setValue(int value)
{
    value = qBound(0, value, qMax(0, m_total - m_area.height()));
    if (value == m_value)
        return;
    m_value = value;
    if (parentWidget()->underMouse()) { // also after a turn of the wheel
        m_fade.stop();
        m_shown = 1;
        if (!m_over && m_down == None)
            m_hideSoon.start();
    }
    update();
    emit moved(value);
}

QRect OverlayBar::thumb() const
{
    const int room = height() - 2 * m_style.size, most = m_total - height();
    if (room <= m_style.size || most <= 0)
        return {};
    const int len = qMax(m_style.size, room * height() / m_total);
    return {m_style.margin, m_style.size + int(qint64(room - len) * m_value / most), m_style.size, len};
}

OverlayBar::Part OverlayBar::partAt(int y) const
{
    const QRect t = thumb();
    return y < m_style.size ? Up : y >= height() - m_style.size ? Down : t.isEmpty() ? None : y < t.top() ? PageUp : y > t.bottom() ? PageDown : Thumb;
}

void OverlayBar::pointerAt(const QPoint &p)
{
    if (isHidden())
        return;
    const bool over = geometry().contains(p);
    if (m_area.contains(p)) {
        m_fade.stop();
        m_shown = 1;
        m_hideSoon.start();
    }
    if (over) {
        if (!m_over)
            emit entered();
        m_hideSoon.stop();
        m_closeSoon.stop();
        if (m_open < 1 && !m_openSoon.isActive() && m_grow.state() == QAbstractAnimation::Stopped)
            m_openSoon.start();
    } else if (m_over) {
        m_openSoon.stop();
        m_closeSoon.start();
        m_hideSoon.start();
    }
    m_over = over;
    m_part = over ? partAt(p.y() - y()) : None;
    update();
}

bool OverlayBar::eventFilter(QObject *o, QEvent *e)
{
    if (o == parent()) {
        if (e->type() == QEvent::Enter) {
            qApp->installEventFilter(this); // most widgets do not report the mouse while no button is held
        } else if (e->type() == QEvent::Leave) {
            qApp->removeEventFilter(this);
            if (m_down == None)
                pointerAt({-1, -1});
        } else if (e->type() == QEvent::Hide) {
            qApp->removeEventFilter(this);
            for (QTimer *t : {&m_openSoon, &m_closeSoon, &m_hideSoon, &m_repeat})
                t->stop();
            m_fade.stop();
            m_grow.stop();
            m_shown = m_open = 0;
            m_over = false;
            m_part = m_down = None;
        }
    }
    if (e->type() == QEvent::MouseMove && o->isWidgetType() && !static_cast<QMouseEvent *>(e)->buttons())
        pointerAt(parentWidget()->mapFromGlobal(static_cast<QMouseEvent *>(e)->globalPosition()).toPoint());
    return QWidget::eventFilter(o, e);
}

void OverlayBar::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || m_down != None)
        return;
    const int y = int(e->position().y());
    for (QTimer *t : {&m_openSoon, &m_closeSoon, &m_hideSoon})
        t->stop();
    m_fade.stop();
    m_shown = 1;
    run(m_grow, m_open, 1);
    m_down = m_part = partAt(y);
    m_grab = y - thumb().top();
    if (m_down != Thumb && m_down != None) {
        step();
        m_repeat.start(500);
    }
    update();
}

// An arrow or the empty room above or below the thumb is held down.
void OverlayBar::step()
{
    m_repeat.setInterval(50);
    if (m_part != m_down)
        return; // the pointer has left it, or the thumb has arrived there
    const int page = height();
    setValue(m_value + (m_down == Up ? -16 : m_down == Down ? 16 : m_down == PageUp ? -page : page));
    m_part = partAt(mapFromGlobal(QCursor::pos()).y());
}

void OverlayBar::mouseMoveEvent(QMouseEvent *e)
{
    if (m_down == Thumb) {
        const int room = height() - 2 * m_style.size - thumb().height();
        if (room > 0)
            setValue(qRound(double(e->position().y() - m_grab - m_style.size) * (m_total - height()) / room));
    } else if (m_down != None) {
        m_part = rect().contains(e->position().toPoint()) ? partAt(int(e->position().y())) : None;
        update();
    }
}

void OverlayBar::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    m_repeat.stop();
    m_down = None;
    m_over = true; // so that it notices when the pointer is somewhere else by now
    pointerAt(mapToParent(e->position().toPoint()));
}

void OverlayBar::paintEvent(QPaintEvent *)
{
    if (m_shown <= 0)
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto ink = [this](int percent) { QColor c = m_style.ink; c.setAlpha(255 * percent / 100); return c; };
    const int size = m_style.size, left = m_style.margin;
    if (m_open > 0) {
        p.setOpacity(m_shown * m_open);
        p.fillRect(left, 0, size, height(), m_style.track);
        for (const Part part : {Up, Down}) {
            const QRect r(left, part == Up ? 0 : height() - size, size, size);
            const bool down = m_down == part && m_part == part;
            if (down || (m_part == part && m_down == None))
                p.fillRect(r, ink(down ? 60 : 10));
            // The arrow's strokes are half a pixel wide. A pen would fade such a thin line.
            const qreal x = r.x() + size / 2.0, up = part == Up ? 1 : -1, y = r.y() + size / 2.0 - (part == Up ? 2 : -1.74);
            p.setPen(Qt::NoPen);
            p.setBrush(!down ? m_style.ink : m_style.ink == QColor(Qt::black) ? Qt::white : Qt::black);
            p.drawPolygon(QPolygonF({{x - 4.08, y + 3.72 * up}, {x, y - .36 * up}, {x + 4.08, y + 3.72 * up}, {x + 3.72, y + 4.08 * up}, {x, y + .36 * up}, {x - 3.72, y + 4.08 * up}}));
        }
    }
    p.setOpacity(m_shown);
    // The line becomes the thumb by growing to the left and turning paler.
    const QRect t = thumb();
    const qreal w = size * (.125 + .875 * m_open), right = left + size - 2 * (1 - m_open);
    QColor c = m_style.line;
    if (m_open > 0) {
        const QColor to = ink(m_down == Thumb ? 60 : m_part == Thumb && m_down == None ? 40 : 20);
        const auto mix = [this](int a, int b) { return qRound(a + (b - a) * m_open); };
        c = QColor(mix(c.red(), to.red()), mix(c.green(), to.green()), mix(c.blue(), to.blue()), mix(c.alpha(), to.alpha()));
    }
    p.fillRect(QRectF(right - w, t.y(), w, t.height()), c);
}

// -------------------------------------------------------------------------------------------------

ThinScroll::ThinScroll(QWidget *content, QWidget *parent, const OverlayBar::Style &style) : QScrollArea(parent), m_bar(new OverlayBar(style, this))
{
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setWidgetResizable(true);
    setFocusPolicy(Qt::NoFocus);
    viewport()->setAutoFillBackground(false);
    setWidget(content);
    content->setAutoFillBackground(false);
    verticalScrollBar()->setSingleStep(36);

    connect(verticalScrollBar(), &QScrollBar::rangeChanged, this, &ThinScroll::refresh);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, m_bar, &OverlayBar::setValue);
    connect(m_bar, &OverlayBar::moved, verticalScrollBar(), &QScrollBar::setValue);
}

void ThinScroll::refresh() { m_bar->setNumbers(verticalScrollBar()->maximum() + height(), rect()); }
void ThinScroll::resizeEvent(QResizeEvent *e) { QScrollArea::resizeEvent(e); refresh(); }

bool ThinScroll::event(QEvent *e)
{
    if (e->type() == QEvent::Wheel) // from the bar, which lies over the content
        return QCoreApplication::sendEvent(verticalScrollBar(), e);
    return QScrollArea::event(e);
}
