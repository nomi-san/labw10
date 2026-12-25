// SPDX-License-Identifier: GPL-2.0-only
#include "preview.h"
#include "apps.h"
#include "common/data.h"
#include "look.h"
#include "toplevels.h"

#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QWindow>

using W = LayerShellQt::Window;

static constexpr int cardWidth = 216, cardHeight = 160, header = 32, pad = 8;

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
    for (QTimer *t : {&m_open, &m_close})
        t->setSingleShot(true);
    m_open.setInterval(400);
    m_close.setInterval(300);
    m_live.setInterval(1000);
    connect(&m_open, &QTimer::timeout, this, &Preview::popUp);
    connect(&m_close, &QTimer::timeout, this, &Preview::hideNow);
    connect(&m_live, &QTimer::timeout, this, &Preview::refresh);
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

void Preview::showFor(const QList<Toplevel *> &windows, QScreen *screen, int anchorX, bool now)
{
    m_close.stop();
    if (windows.isEmpty()) {
        hideSoon();
        return;
    }
    m_items.clear();
    for (Toplevel *t : windows)
        m_items.append(Item{t, {}});
    m_screen = screen;
    m_anchor = anchorX;
    m_hover = -1;
    if (now || isVisible()) // moving along the taskbar switches at once
        popUp();
    else
        m_open.start();
}

void Preview::popUp()
{
    m_open.stop();
    if (!m_screen || m_items.isEmpty())
        return;
    const int width = qMin(int(m_items.size()) * cardWidth, m_screen->size().width());
    const int left = qBound(0, m_anchor - width / 2, m_screen->size().width() - width);
    setFixedSize(width, cardHeight);
    LayerShellQt::Window::get(windowHandle())->setMargins({left, 0, 0, 0});
    if (isVisible() && windowHandle()->screen() != m_screen) // the pointer went to the taskbar of another screen
        hide();
    if (!isVisible()) {
        windowHandle()->setScreen(m_screen);
        show();
    }
    refresh();
    m_live.start();
    update();
}

void Preview::refresh()
{
    const qreal dpr = devicePixelRatioF();
    const QSize fit = QSizeF(QSize(cardWidth - 2 * pad, cardHeight - header - pad) * dpr).toSize();
    for (const Item &item : std::as_const(m_items)) {
        if (!item.window)
            continue;
        Toplevels::instance()->capture(item.window, fit, [this, w = item.window](const QImage &img) {
            for (Item &i : m_items) {
                if (i.window == w && w && !img.isNull()) {
                    i.image = img;
                    i.image.setDevicePixelRatio(devicePixelRatioF());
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

QRect Preview::card(int i) const { return {i * cardWidth, 0, cardWidth, cardHeight}; }
QRect Preview::closeButton(int i) const { return {(i + 1) * cardWidth - header, 0, header, header}; }

void Preview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const qreal dpr = devicePixelRatioF();
    for (int i = 0; i < m_items.size(); ++i) {
        const Item &item = m_items[i];
        if (!item.window)
            continue;
        const QRect r = card(i);
        p.fillRect(r, i == m_hover ? Look::over(Look::bar, 0x28) : Look::bar);
        const App *app = Apps::instance()->byAppId(item.window->appId);
        p.drawPixmap(r.x() + pad, r.y() + 8, Look::pixmap(Look::appIcon(app ? app->icon : item.window->appId), 16, dpr));
        p.setPen(Qt::white);
        p.setFont(Labw10::uiFont());
        const int right = i == m_hover ? header : pad;
        Look::text(p, r.adjusted(pad + 22, 0, -right, header - cardHeight), Qt::AlignLeft,
                   p.fontMetrics().elidedText(item.window->title, Qt::ElideRight, cardWidth - pad - 24 - right));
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
    const int i = int(e->position().x()) / cardWidth;
    const bool c = i < m_items.size() && closeButton(i).contains(e->position().toPoint());
    if (i != m_hover || c != m_hoverClose) {
        m_hover = i;
        m_hoverClose = c;
        update();
    }
}

void Preview::mousePressEvent(QMouseEvent *e)
{
    const int i = int(e->position().x()) / cardWidth;
    if (i >= m_items.size() || !m_items[i].window)
        return;
    if (e->button() == Qt::MiddleButton || closeButton(i).contains(e->position().toPoint())) {
        m_items[i].window->close();
    } else {
        m_items[i].window->activate();
        hideNow();
    }
}
