// SPDX-License-Identifier: GPL-2.0-or-later
#include "frames.h"

#include <QScreen>
#include <QWidget>
#include <utility>

static Frames *installed = nullptr;

void Frames::install(QCoreApplication *app)
{
    auto *f = installed = new Frames(app);
    f->m_timer.setSingleShot(true);
    f->m_timer.setTimerType(Qt::PreciseTimer);
    connect(&f->m_timer, &QTimer::timeout, f, [f] { f->m_window = nullptr; f->advance(); });
    f->QAnimationDriver::install();
}

void Frames::after(QWindow *window)
{
    if (installed && !installed->isRunning())
        installed->m_first = window;
}

void Frames::start()
{
    QAnimationDriver::start();
    m_time = 0;
    m_since.start();
    qApp->installEventFilter(this);
    draw();
}

void Frames::stop()
{
    QAnimationDriver::stop();
    m_timer.stop();
    if (!m_window)
        qApp->removeEventFilter(this);
}

// Draws what has changed
void Frames::draw()
{
    m_drawn = std::exchange(m_first, nullptr);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
    if (!isRunning())
        return;
    m_timer.start(qMax(1, qRound(m_frame - m_since.nsecsElapsed() / 1e6)));
    follow();
}

// The window that was drawn sets the pace: the compositor asks for its next picture as soon as it has used this one.
void Frames::follow()
{
    if (!isRunning() || m_window || !m_drawn || !m_drawn->isExposed())
        return;
    m_window = m_drawn;
    m_frame = 1000 / qBound(30.0, double(m_window->screen()->refreshRate()), 500.0);
    m_window->requestUpdate();
    m_timer.start(100); // it may be hidden before that
}

void Frames::advance()
{
    // Even steps. After a slow picture it rather takes longer than that it jumps.
    m_time += m_frame * qBound(1, qRound(m_since.nsecsElapsed() / 1e6 / m_frame), 2);
    m_since.start();
    advanceAnimation();
    if (isRunning())
        draw();
}

bool Frames::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == QEvent::Paint && o->isWidgetType()) {
        m_drawn = static_cast<QWidget *>(o)->window()->windowHandle();
    } else if (e->type() == QEvent::UpdateRequest && o == m_window) {
        m_window = nullptr;
        if (isRunning())
            advance();
        else
            qApp->removeEventFilter(this);
        return true; // Qt would draw the whole window
    } else if (e->type() == QEvent::UpdateRequest && o->isWindowType()) { // one without widgets, which draws itself now
        m_drawn = static_cast<QWindow *>(o);
        QMetaObject::invokeMethod(this, &Frames::follow, Qt::QueuedConnection);
    }
    return false;
}
