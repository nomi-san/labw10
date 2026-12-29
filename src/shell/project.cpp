// SPDX-License-Identifier: GPL-2.0-or-later
#include "project.h"
#include "common/changescreens.h"
#include "common/data.h"
#include "common/screens.h"
#include "flyout.h"
#include "look.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>

// Measured on Windows 10
static constexpr int top = 55, high = 104, symbol = 48;

ProjectPanel::ProjectPanel()
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    connect(Outputs::instance(), &Outputs::changed, this, [this] { if (isVisible()) refresh(); });
}

void ProjectPanel::reset()
{
    refresh();
    m_at = m_now;
    m_pressed = -1;
    m_mouse = {-1, -1};
    setFocus();
}

void ProjectPanel::refresh()
{
    QStringList real;
    for (const ScreenInfo &s : Outputs::instance()->screens())
        if (!s.isVirtual())
            real << s.name;
    // The screen of the computer is the built-in one, which comes first, or else the main display.
    m_own = real.value(0);
    if (const ScreenInfo *first = Outputs::instance()->find(m_own); first && !first->isBuiltIn()) {
        const Displays::States states = Displays::extended(Displays::Real);
        for (const QString &name : std::as_const(real))
            if (states[name].at.isNull())
                m_own = name;
        if (const QString main = Labw10::settings().value(QStringLiteral("taskbar/screen")).toString(); real.contains(main))
            m_own = main;
    }
    real.removeOne(m_own);
    m_second = real.value(0);

    const auto isOn = [](const QString &name) { const ScreenInfo *s = Outputs::instance()->find(name); return s && s->now.on; };
    switch (Displays::use(Displays::Real)) {
    case Displays::Duplicated: m_now = Duplicate; break;
    case Displays::Extended: m_now = Extend; break;
    case Displays::Single: m_now = isOn(m_own) ? Own : isOn(m_second) ? Second : -1; break;
    case Displays::Mixed: m_now = -1;
    }
    m_at = qMin(m_at, count() - 1);
    update();
}

bool ProjectPanel::isOffered(int i) const { return i >= 0 && i < count() && (i != Duplicate || Displays::canDuplicate()); }

int ProjectPanel::rowAt(const QPoint &p) const
{
    const int i = rect().contains(p) && p.y() >= top ? (p.y() - top) / high : -1;
    return isOffered(i) ? i : -1;
}

void ProjectPanel::next()
{
    do
        m_at = (m_at + 1) % count();
    while (!isOffered(m_at));
    update();
}

void ProjectPanel::choose(int i)
{
    Flyout::dismissAll();
    if (!isOffered(i) || i == m_now)
        return;
    const auto to = i == Own ? Displays::only(m_own, Displays::Real) : i == Duplicate ? Displays::duplicated(Displays::Real) : i == Extend ? Displays::extended(Displays::Real) : Displays::only(m_second, Displays::Real);
    // Without the own screen, somebody could sit in front of a black one.
    changeScreens(nullptr, to, i == Second ? m_second : m_own, i == Second, [](bool) { Labw10::setUpScreens(); });
}

void ProjectPanel::paintEvent(QPaintEvent *)
{
    static const struct { const char *name, *own, *second; bool ownIsOn, secondIsOn; } rows[] = {
        {QT_TR_NOOP("PC screen only"), "laptop-on", "monitor-off", true, false},
        {QT_TR_NOOP("Duplicate"), "laptop-on", "monitor-on", true, true},
        {QT_TR_NOOP("Extend"), "laptop-on", "monitor-more", true, true},
        {QT_TR_NOOP("Second screen only"), "computer", "monitor-on", false, true},
    };
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
    QFont f = Labw10::uiFont(9, QFont::Bold);
    f.setPixelSize(14);
    f.setHintingPreference(QFont::PreferVerticalHinting); // keeps the natural width of the letters
    p.setFont(f);
    p.setPen(Qt::white);
    Look::line(p, {12, 18}, tr("PROJECT"));
    f.setWeight(QFont::Normal);
    p.setFont(f);
    const int hot = rowAt(m_mouse);
    const qreal dpr = devicePixelRatioF();
    for (int i = 0; i < count(); ++i) {
        const QRect r(0, top + i * high, width(), high);
        const bool held = i == hot && i == m_pressed;
        if (i == m_at) {
            QColor c = Look::selection;
            c.setAlphaF(held ? 0.9f : i == hot ? 0.8f : 0.6f);
            p.fillRect(r, c);
        } else if (i == hot) {
            p.fillRect(r, Look::over(Look::flyout, held ? 0x33 : 0x19));
        }
        const QColor on = isOffered(i) ? QColor(Qt::white) : QColor(255, 255, 255, 102), off(255, 255, 255, 102);
        p.drawPixmap(12, r.y() + (high - symbol) / 2, Labw10::symbol(QLatin1StringView(rows[i].own), symbol, rows[i].ownIsOn ? on : off, dpr));
        p.drawPixmap(12 + symbol, r.y() + (high - symbol) / 2, Labw10::symbol(QLatin1StringView(rows[i].second), symbol, rows[i].secondIsOn ? on : off, dpr));
        p.setPen(on);
        Look::text(p, r.adjusted(120, 0, -12, 0), Qt::AlignLeft, tr(rows[i].name));
    }
}

void ProjectPanel::mousePressEvent(QMouseEvent *e)
{
    m_pressed = e->button() == Qt::LeftButton ? rowAt(e->position().toPoint()) : -1;
    update();
}

void ProjectPanel::mouseMoveEvent(QMouseEvent *e)
{
    m_mouse = e->position().toPoint();
    update();
}

void ProjectPanel::mouseReleaseEvent(QMouseEvent *e)
{
    if (const int i = std::exchange(m_pressed, -1); i >= 0 && i == rowAt(e->position().toPoint()))
        choose(i);
    update();
}

void ProjectPanel::enterEvent(QEnterEvent *e)
{
    m_mouse = e->position().toPoint();
    update();
}

void ProjectPanel::leaveEvent(QEvent *)
{
    m_mouse = {-1, -1};
    update();
}

void ProjectPanel::keyPressEvent(QKeyEvent *e)
{
    const auto step = [this](int by) { // the first and the last one are always offered
        do
            m_at = qBound(0, m_at + by, count() - 1);
        while (!isOffered(m_at));
        update();
    };
    switch (e->key()) {
    case Qt::Key_Up: case Qt::Key_Backtab: step(-1); break;
    case Qt::Key_Down: case Qt::Key_Tab: step(1); break;
    case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space: choose(m_at); break;
    default: QWidget::keyPressEvent(e); // Escape closes it
    }
}
