// SPDX-License-Identifier: GPL-2.0-or-later
#include "arrangement.h"
#include "common/arrange.h"
#include "common/ui.h"

#include <LayerShellQt/window.h>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <QtMath>

Arrangement::Arrangement()
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(tr("Monitor layout"));
}

QString Arrangement::numbers(const QList<ScreenInfo> &screens, const QString &name)
{
    const ScreenInfo *own = nullptr;
    for (const ScreenInfo &s : screens)
        if (s.name == name)
            own = &s;
    QStringList all;
    for (int i = 0; own && i < screens.size(); ++i)
        if (screens[i].name == name || (own->now.on && screens[i].now.on && screens[i].now.at == own->now.at))
            all << QString::number(i + 1);
    return all.join(u'|');
}

void Arrangement::show(const QList<ScreenInfo> &screens, const QString &chosen)
{
    m_tiles.clear();
    m_drag = -1;
    int right = 0;
    for (const ScreenInfo &s : screens) {
        if (!s.now.on)
            continue;
        const QRect r(s.now.at, s.now.room());
        right = qMax(right, r.right() + 1);
        const auto same = std::find_if(m_tiles.begin(), m_tiles.end(), [&](const Tile &t) { return t.real.topLeft() == r.topLeft(); });
        if (same != m_tiles.end())
            same->copies << s.name;
        else
            m_tiles << Tile{s.name, numbers(screens, s.name), r, r, true};
    }
    for (const ScreenInfo &s : screens) // screens that are off stand at the right
        if (!s.now.on) {
            const ScreenMode *m = s.preferred();
            const QRect r(QPoint(right, 0), m ? m->size : QSize(1920, 1080));
            right = r.right() + 1;
            m_tiles << Tile{s.name, numbers(screens, s.name), r, r, false};
        }
    choose(chosen);
}

void Arrangement::choose(const QString &name)
{
    m_chosen = name;
    for (const Tile &t : std::as_const(m_tiles))
        if (t.copies.contains(name)) // the tile stands for all screens with this picture
            m_chosen = t.name;
    update();
}

void Arrangement::reset()
{
    for (Tile &t : m_tiles)
        t.at = t.real;
    update();
}

bool Arrangement::isMoved() const
{
    return std::any_of(m_tiles.cbegin(), m_tiles.cend(), [](const Tile &t) { return t.at != t.real; });
}

QHash<QString, QPoint> Arrangement::places() const
{
    QHash<QString, QPoint> all;
    for (const Tile &t : m_tiles)
        if (t.on)
            all.insert(t.name, t.at.topLeft());
    return all;
}

// All screens together take half of the height at most, so that there is room to drag them.
double Arrangement::scale() const
{
    QRect all;
    for (const Tile &t : m_tiles)
        all |= t.real;
    return all.isEmpty() ? 1 : qMin(0.5 * (height() - 2) / all.height(), 0.625 * (width() - 2) / all.width());
}

QRectF Arrangement::rectOf(const Tile &t) const
{
    QRect all;
    for (const Tile &x : m_tiles)
        all |= m_drag >= 0 ? x.real : x.at; // the picture does not move while dragging
    const double s = scale();
    const QPointF corner(width() / 2.0 - (all.x() + all.width() / 2.0) * s, height() / 2.0 - (all.y() + all.height() / 2.0) * s);
    return {corner.x() + t.at.x() * s, corner.y() + t.at.y() * s, t.at.width() * s, t.at.height() * s};
}

int Arrangement::tileAt(const QPointF &p) const
{
    for (int i = 0; i < m_tiles.size(); ++i)
        if (rectOf(m_tiles[i]).contains(p))
            return i;
    return -1;
}

void Arrangement::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Ui::theme().popup);
    QList<int> order;
    for (int i = 0; i < m_tiles.size(); ++i)
        if (i != m_drag)
            order << i;
    if (m_drag >= 0)
        order << m_drag; // on top
    for (int i : std::as_const(order)) {
        const Tile &t = m_tiles[i];
        const QRect r = rectOf(t).adjusted(0, 0, -2, 0).toAlignedRect();
        const bool own = t.name == m_chosen, hot = i == m_hover;
        const QRect in = r.adjusted(2, 2, -2, -2);
        p.fillRect(r, Ui::theme().popup); // so that a dragged tile hides what is below it
        p.fillRect(r, Ui::ink(own && hasFocus() ? 100 : 80));
        p.fillRect(in, own ? Ui::accent(hot && m_drag < 0 ? 1 : 0) : Ui::theme().popup);
        if (!own)
            p.fillRect(in, Ui::ink(!t.on || hot ? 20 : 10));
        p.setPen(own ? QColor(Qt::white) : Ui::ink(t.on ? 100 : 40));
        const int px = qMax(10, qMin(qRound(r.height() * 0.71), qRound(r.width() * 1.2 / qMax<qsizetype>(1, t.label.size()))));
        const QFont f = Ui::font(px, QFont::Light);
        p.setFont(f);
        const QFontMetricsF m(f);
        p.drawText(QPointF(r.x() + (r.width() - m.horizontalAdvance(t.label)) / 2, r.y() + (r.height() + px * 0.7) / 2), t.label);
    }
}

void Arrangement::mousePressEvent(QMouseEvent *e)
{
    const int i = tileAt(e->position());
    if (e->button() != Qt::LeftButton || i < 0)
        return;
    if (std::exchange(m_chosen, m_tiles[i].name) != m_tiles[i].name)
        Q_EMIT chosen(m_chosen);
    m_dragged = false;
    if (m_tiles[i].on && m_tiles.size() > 1) {
        m_grab = e->position() - rectOf(m_tiles[i]).topLeft();
        m_drag = i;
    }
    update();
}

void Arrangement::mouseMoveEvent(QMouseEvent *e)
{
    if (m_drag >= 0 && e->buttons() & Qt::LeftButton) {
        Tile &t = m_tiles[m_drag];
        const QPointF to = e->position() - m_grab;
        const QRectF now = rectOf(t);
        if (!m_dragged && (to - now.topLeft()).manhattanLength() < 4)
            return;
        m_dragged = true;
        const double s = scale();
        const QPointF in(qBound(0.0, to.x(), width() - now.width()), qBound(0.0, to.y(), height() - now.height()));
        t.at.translate(qRound((in.x() - now.x()) / s), qRound((in.y() - now.y()) / s));
        update();
        return;
    }
    if (const int i = tileAt(e->position()); std::exchange(m_hover, i) != i)
        update();
}

void Arrangement::drop(int i, int nearly)
{
    QList<QRect> on;
    QList<int> index;
    int moved = -1;
    for (int k = 0; k < m_tiles.size(); ++k)
        if (m_tiles[k].on) {
            if (k == i)
                moved = int(on.size());
            on << m_tiles[k].at;
            index << k;
        }
    on = Arrange::join(on, moved, nearly);
    for (int k = 0; k < index.size(); ++k)
        m_tiles[index[k]].at = on[k];
}

void Arrangement::mouseReleaseEvent(QMouseEvent *)
{
    const int i = std::exchange(m_drag, -1);
    if (i >= 0 && std::exchange(m_dragged, false)) {
        drop(i, qRound(10 / scale()));
        Q_EMIT moved();
    }
    update();
}

void Arrangement::leaveEvent(QEvent *)
{
    m_hover = -1;
    update();
}

// The arrow keys put the chosen screen on that side of the others. Page up and down choose another one.
void Arrangement::keyPressEvent(QKeyEvent *e)
{
    int i = 0;
    while (i < m_tiles.size() && m_tiles[i].name != m_chosen)
        ++i;
    if (i == m_tiles.size())
        return QWidget::keyPressEvent(e);
    if (e->key() == Qt::Key_PageUp || e->key() == Qt::Key_PageDown || e->key() == Qt::Key_Space) {
        i = (i + (e->key() == Qt::Key_PageUp ? int(m_tiles.size()) - 1 : 1)) % int(m_tiles.size());
        m_chosen = m_tiles[i].name;
        Q_EMIT chosen(m_chosen);
        return update();
    }
    QRect others;
    for (int k = 0; k < m_tiles.size(); ++k)
        if (k != i && m_tiles[k].on)
            others |= m_tiles[k].at;
    QRect &r = m_tiles[i].at;
    switch (e->key()) {
    case Qt::Key_Left: r.moveTopLeft({others.x() - r.width(), others.y()}); break;
    case Qt::Key_Right: r.moveTopLeft({others.right() + 1, others.y()}); break;
    case Qt::Key_Up: r.moveTopLeft({others.x(), others.y() - r.height()}); break;
    case Qt::Key_Down: r.moveTopLeft({others.x(), others.bottom() + 1}); break;
    default: return QWidget::keyPressEvent(e);
    }
    if (!m_tiles[i].on || others.isEmpty())
        return;
    drop(i, 0);
    Q_EMIT moved();
    update();
}

// -------------------------------------------------------------------------------------------------

namespace {
class Number : public QWidget
{
public:
    Number(QScreen *screen, const QString &text) : m_text(text)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowFlag(Qt::FramelessWindowHint);
        setWindowFlag(Qt::WindowTransparentForInput);
        setScreen(screen);
        const QFont f = font();
        setFixedSize(qMax(180, Ui::widthOf(f, text) + 60), 200);
        winId();
        windowHandle()->setScreen(screen);
        using W = LayerShellQt::Window;
        auto *l = W::get(windowHandle());
        l->setScope(QStringLiteral("labw10-settings-number"));
        l->setLayer(W::LayerOverlay);
        l->setAnchors(W::Anchors(W::AnchorLeft | W::AnchorBottom));
        l->setMargins({40, 0, 0, 40});
        l->setKeyboardInteractivity(W::KeyboardInteractivityNone);
        show();
        QTimer::singleShot(3000, this, &QWidget::close);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(0x1f, 0x1f, 0x1f));
        p.setPen(Qt::white);
        const QFont f = font();
        p.setFont(f);
        p.drawText(QPointF((width() - QFontMetricsF(f).horizontalAdvance(m_text)) / 2, (height() + 140 * 0.7) / 2), m_text);
    }

private:
    static QFont font() { return Ui::font(140, QFont::Light); }
    QString m_text;
};
} // namespace

void identifyScreens()
{
    const auto &all = Outputs::instance()->screens();
    QStringList done;
    for (QScreen *s : QGuiApplication::screens()) {
        const QString n = Arrangement::numbers(all, s->name());
        if (n.isEmpty() || done.contains(n))
            continue;
        done << n;
        new Number(s, n);
    }
}
