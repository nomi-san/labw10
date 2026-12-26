// SPDX-License-Identifier: GPL-2.0-or-later
#include "scroll.h"

#include <QMouseEvent>
#include <QScrollBar>

ThinScroll::ThinScroll(QWidget *content, QWidget *parent, int barWidth) : QScrollArea(parent), m_bar(new QWidget(this)), m_barWidth(barWidth)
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

    m_bar->setAutoFillBackground(true);
    QPalette p;
    p.setColor(QPalette::Window, QColor(0x7a, 0x7a, 0x7a));
    m_bar->setPalette(p);
    m_bar->hide();
    m_bar->installEventFilter(this);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &ThinScroll::moveBar);
    connect(verticalScrollBar(), &QScrollBar::rangeChanged, this, &ThinScroll::moveBar);
}

void ThinScroll::moveBar()
{
    const QScrollBar *s = verticalScrollBar();
    const int total = s->maximum() + height();
    if (s->maximum() <= 0) {
        m_bar->hide();
        return;
    }
    const int len = qMax(24, height() * height() / total);
    m_bar->setGeometry(width() - 4, (height() - len) * s->value() / s->maximum(), m_barWidth, len);
    if (underMouse())
        m_bar->show();
}

void ThinScroll::enterEvent(QEnterEvent *) { moveBar(); }
void ThinScroll::leaveEvent(QEvent *) { if (m_grab < 0) m_bar->hide(); }
void ThinScroll::resizeEvent(QResizeEvent *e) { QScrollArea::resizeEvent(e); moveBar(); }

bool ThinScroll::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_bar) {
        if (e->type() == QEvent::MouseButtonPress) {
            m_grab = int(static_cast<QMouseEvent *>(e)->position().y());
        } else if (e->type() == QEvent::MouseMove && m_grab >= 0) {
            const int y = m_bar->mapToParent(static_cast<QMouseEvent *>(e)->position().toPoint()).y() - m_grab;
            verticalScrollBar()->setValue(verticalScrollBar()->maximum() * y / qMax(1, height() - m_bar->height()));
        } else if (e->type() == QEvent::MouseButtonRelease) {
            m_grab = -1;
        }
    }
    return QScrollArea::eventFilter(o, e);
}
