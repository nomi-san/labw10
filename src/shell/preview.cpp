// SPDX-License-Identifier: GPL-2.0-or-later
#include "preview.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/toplevels.h"
#include "look.h"

#include <QDropEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QWindow>

using W = LayerShellQt::Window;

// A card is as wide as the picture in it, plus the margin. The picture has the shape of the window.
static constexpr int cardHeight = 148, header = 32, pad = 8, pictureHeight = cardHeight - header - pad, pictureWidth = 200, leastWidth = 140;

Preview *Preview::instance()
{
    static auto *p = new Preview;
    return p;
}

Preview::Preview()
{
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    Look::panel(this, QStringLiteral("labw10-preview"), W::LayerOverlay, W::Anchors(W::AnchorBottom | W::AnchorLeft), 0);
    setAcceptDrops(true);
    for (QTimer *t : {&m_open, &m_close, &m_rest})
        t->setSingleShot(true);
    m_open.setInterval(400);
    m_close.setInterval(300);
    m_rest.setInterval(rest);
    m_live.setInterval(1000);
    connect(&m_open, &QTimer::timeout, this, &Preview::popUp);
    connect(&m_close, &QTimer::timeout, this, &Preview::hideNow);
    connect(&m_live, &QTimer::timeout, this, &Preview::refresh);
    connect(&m_rest, &QTimer::timeout, this, [this] {
        if (m_hover < 0 || m_hover >= m_items.size() || !m_items[m_hover].window)
            return;
        m_items[m_hover].window->activate();
        hideNow();
    });
    connect(Toplevels::instance(), &Toplevels::removed, this, [this](Toplevel *t) {
        for (qsizetype i = 0; i < m_items.size(); ++i) {
            if (m_items[i].window == t) {
                m_items.removeAt(i);
                if (isVisible())
                    m_items.isEmpty() ? hideNow() : popUp();
                break;
            }
        }
    });
}

void Preview::showFor(const QList<Toplevel *> &windows, QScreen *screen, int along, bool now)
{
    m_close.stop();
    if (windows.isEmpty()) {
        hideSoon();
        return;
    }
    m_items.clear();
    for (Toplevel *t : windows)
        m_items.append(Item{t, {}, {}});
    m_screen = screen;
    m_anchor = along;
    m_hover = -1;
    if (now || isVisible()) { // moving along the taskbar switches at once
        popUp();
    } else {
        refresh(); // so that the pictures and their shapes are known when it opens
        m_open.start();
    }
}

void Preview::popUp()
{
    m_open.stop();
    if (!m_screen || m_items.isEmpty())
        return;
    if (isVisible() && windowHandle()->screen() != m_screen) // the pointer went to the taskbar of another screen
        hide();
    layOut();
    show();
    refresh();
    m_live.start();
    update();
}

void Preview::layOut()
{
    const Look::Dock &bar = Look::dock;
    int widest = 0;
    QSize all;
    for (Item &i : m_items) {
        const QSize picture = i.image.isNull() ? QSize(pictureHeight * 16 / 10, pictureHeight) : i.image.deviceIndependentSize().toSize();
        i.card.setSize({qMax(leastWidth, picture.width() + 2 * pad), cardHeight});
        widest = qMax(widest, i.card.width());
    }
    for (Item &i : m_items) {
        if (bar.upright())
            i.card.setWidth(widest);
        i.card.moveTo(bar.upright() ? QPoint(0, all.height()) : QPoint(all.width(), 0));
        all = {i.card.right() + 1, i.card.bottom() + 1};
    }
    const QSize screen = m_screen->size();
    all = all.boundedTo(screen);
    const int size = bar.along(all), at = qBound(0, m_anchor - size / 2, bar.along(screen) - size);
    Look::placePanel(this, m_screen, all);
    auto *ls = W::get(windowHandle());
    ls->setAnchors(W::Anchors(bar.edge == Look::Edge::Bottom ? W::AnchorBottom : W::AnchorTop) | (bar.edge == Look::Edge::Right ? W::AnchorRight : W::AnchorLeft));
    ls->setMargins(bar.room() + (bar.upright() ? QMargins(0, at, 0, 0) : QMargins(at, 0, 0, 0)));
}

int Preview::at(const QPoint &pos) const
{
    for (int i = 0; i < m_items.size(); ++i)
        if (m_items[i].card.contains(pos))
            return i;
    return -1;
}

void Preview::refresh()
{
    const qreal dpr = m_screen ? m_screen->devicePixelRatio() : devicePixelRatioF();
    const QSize fit = QSizeF(QSizeF(pictureWidth, pictureHeight) * dpr).toSize();
    for (const Item &item : std::as_const(m_items)) {
        if (!item.window)
            continue;
        Toplevels::instance()->capture(item.window, fit, [this, dpr, w = item.window](const QImage &img) {
            for (Item &i : m_items) {
                if (i.window == w && w && !img.isNull()) {
                    i.image = img;
                    i.image.setDevicePixelRatio(dpr);
                    if (isVisible() && m_screen)
                        layOut();
                    update();
                }
            }
        });
    }
}

void Preview::hideSoon()
{
    m_open.stop();
    if (isVisible())
        m_close.start();
}

void Preview::hideNow()
{
    m_open.stop();
    m_close.stop();
    m_live.stop();
    hide();
}

QRect Preview::closeButton(int i) const { return {m_items[i].card.right() + 1 - header, m_items[i].card.y(), header, header}; }

void Preview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    Look::clear(p, rect());
    const qreal dpr = devicePixelRatioF();
    for (int i = 0; i < m_items.size(); ++i) {
        const Item &item = m_items[i];
        if (!item.window)
            continue;
        const QRect r = item.card;
        const QColor back = item.window->active && !item.window->minimized ? Look::barActive : Look::bar;
        p.fillRect(r, i == m_hover ? Look::over(back, 0x19) : back);
        const App *app = Apps::instance()->byAppId(item.window->appId);
        p.drawPixmap(r.x() + pad, r.y() + 9, Look::pixmap(Look::appIcon(app ? app->icon : item.window->appId), 16, dpr));
        p.setPen(Qt::white);
        p.setFont(Labw10::uiFont());
        const int right = i == m_hover ? header : pad;
        Look::text(p, QRect(r.x() + pad + 24, r.y(), r.width() - pad - 24 - right, header), Qt::AlignLeft,
                   p.fontMetrics().elidedText(item.window->title, Qt::ElideRight, r.width() - pad - 24 - right), Look::Ink::Taskbar);
        if (i == m_hover) {
            if (m_hoverClose)
                p.fillRect(closeButton(i), QColor(0xe8, 0x11, 0x23));
            p.drawPixmap(closeButton(i).center() - QPoint(4, 4), Labw10::symbol(QStringLiteral("close"), 10, Qt::white, dpr));
        }
        const QRect area = r.adjusted(pad, header, -pad, -pad);
        if (!item.image.isNull()) {
            QRect target(QPoint(), item.image.deviceIndependentSize().toSize());
            target.moveCenter(area.center());
            p.drawImage(target, item.image);
        } else { // no picture (yet): show the program's icon
            p.drawPixmap(area.center() - QPoint(24, 24), Look::pixmap(Look::appIcon(app ? app->icon : item.window->appId), 48, dpr));
        }
    }
}

void Preview::enterEvent(QEnterEvent *) { m_close.stop(); }
void Preview::leaveEvent(QEvent *) { m_hover = -1; update(); hideSoon(); }

void Preview::mouseMoveEvent(QMouseEvent *e)
{
    const int i = at(e->position().toPoint());
    const bool c = i >= 0 && closeButton(i).contains(e->position().toPoint());
    if (i != m_hover || c != m_hoverClose) {
        m_hover = i;
        m_hoverClose = c;
        update();
    }
}

void Preview::mousePressEvent(QMouseEvent *e)
{
    const int i = at(e->position().toPoint());
    if (i < 0 || !m_items[i].window)
        return;
    if (e->button() == Qt::MiddleButton || closeButton(i).contains(e->position().toPoint())) {
        m_items[i].window->close();
    } else {
        m_items[i].window->activate();
        hideNow();
    }
}

// The pictures take no files either, see TaskButton.
void Preview::dragEnterEvent(QDragEnterEvent *e)
{
    m_close.stop();
    dragMoveEvent(e);
}

void Preview::dragMoveEvent(QDragMoveEvent *e)
{
    if (const int i = at(e->position().toPoint()); i != m_hover) {
        m_hover = i;
        m_hoverClose = false;
        m_rest.start();
        update();
    }
}

void Preview::dragLeaveEvent(QDragLeaveEvent *)
{
    m_rest.stop();
    m_hover = -1;
    update();
    hideSoon();
}
