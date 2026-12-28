// SPDX-License-Identifier: GPL-2.0-or-later
#include "powerslider.h"
#include "battery.h"
#include "powermode.h"
#include "ui.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalBlocker>

static constexpr int thumb = 8, track = 38; // where the line is

PowerSlider::PowerSlider(bool dark, QWidget *parent) : QAbstractSlider(parent), m_dark(dark)
{
    setAttribute(Qt::WA_Hover);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setPageStep(1);
    setAccessibleName(tr("Power mode"));
    connect(PowerMode::instance(), &PowerMode::changed, this, &PowerSlider::refresh);
    connect(Battery::instance(), &Battery::changed, this, &PowerSlider::refresh);
    refresh();
}

bool PowerSlider::isUseful() { return PowerMode::instance()->all().size() > 1; }

void PowerSlider::refresh()
{
    if (isSliderDown())
        return;
    const PowerMode *p = PowerMode::instance();
    const Battery *b = Battery::instance();
    const int saver = b->onBattery(); // battery saver is the first stop then
    const QSignalBlocker quiet(this);
    setRange(0, qMax(0, int(p->all().size()) - 1 + saver));
    setValue(b->saving() ? 0 : int(p->all().indexOf(p->now())) + saver);
    setAccessibleDescription(title());
    update();
}

QString PowerSlider::title() const
{
    const QString names[] = {tr("Better battery"), tr("Better performance"), tr("Best performance")};
    const Battery *b = Battery::instance();
    const int at = value() - b->onBattery();
    const QString mode = at < 0 ? tr("Battery saver") : names[PowerMode::instance()->all().value(at, PowerMode::BetterPerformance)];
    return (!b->present() ? tr("Power mode: %1") : b->onBattery() ? tr("Power mode (on battery): %1") : tr("Power mode (plugged in): %1")).arg(mode);
}

void PowerSlider::write(QPainter &p, const QPointF &corner, const QString &text) const { Ui::line(p, corner, text); }

void PowerSlider::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const qreal dpr = devicePixelRatioF();
    const bool held = isSliderDown(), hot = !held && underMouse() && mapFromGlobal(QCursor::pos()).y() > 20;
    const QColor text = m_dark ? Qt::white : Qt::black, grey = m_dark ? QColor(0xa5, 0xa5, 0xa5) : QColor(0x66, 0x66, 0x66);
    const QColor line = hot ? grey : m_dark ? QColor(0x79, 0x79, 0x79) : QColor(0x99, 0x99, 0x99);
    const auto at = [this](int i) { return (width() - thumb) * i / double(qMax(1, maximum())); };
    p.setPen(text);
    p.setFont(Ui::font(Ui::body));
    write(p, {}, title());
    p.fillRect(0, track, width(), 2, line);
    p.fillRect(QRectF(0, track, at(value()), 2), Ui::accent());
    for (int i = 0; i <= maximum(); ++i) // as thin as the screen can draw them
        p.fillRect(QRectF(qRound((at(i) + thumb / 2) * dpr) / dpr, track + 6, 1 / dpr, 4), line);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(held ? m_dark ? QColor(0x76, 0x76, 0x76) : QColor(0xcc, 0xcc, 0xcc) : hot ? m_dark ? QColor(0xf2, 0xf2, 0xf2) : QColor(0x17, 0x17, 0x17) : Ui::accent());
    p.drawRoundedRect(QRectF(qRound(at(value()) * dpr) / dpr, track - 11, thumb, 24), thumb / 2, thumb / 2);
    p.drawPixmap(0, 55, Labw10::symbol(QStringLiteral("leaf"), 16, grey, dpr));
    p.drawPixmap(width() - 16, 55, Labw10::symbol(QStringLiteral("lightning"), 16, grey, dpr));
    const QFont small = Ui::font(Ui::small);
    const QString best = tr("Best performance");
    p.setPen(grey);
    p.setFont(small);
    write(p, {0, 73}, Battery::instance()->present() ? tr("Best battery life") : tr("Best energy savings"));
    write(p, {double(width() - Ui::widthOf(small, best)), 73}, best);
}

void PowerSlider::follow(double x)
{
    setValue(qRound((x - thumb / 2) * maximum() / qMax(1, width() - thumb)));
    update();
}

// Only when the thumb is let go, not at every mode that it passes.
void PowerSlider::choose()
{
    PowerMode *p = PowerMode::instance();
    Battery *b = Battery::instance();
    const int at = value() - b->onBattery();
    const PowerMode::Mode mode = p->all().value(at, p->now());
    if (b->saving() != (at < 0))
        b->setSaving(at < 0);
    if (at >= 0)
        p->set(mode);
}

void PowerSlider::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || e->position().y() < 20 || e->position().y() > 55)
        return;
    setSliderDown(true);
    follow(e->position().x());
}

void PowerSlider::mouseMoveEvent(QMouseEvent *e)
{
    if (isSliderDown())
        follow(e->position().x());
    update();
}

void PowerSlider::mouseReleaseEvent(QMouseEvent *)
{
    if (!isSliderDown())
        return;
    setSliderDown(false);
    choose();
    refresh();
}

void PowerSlider::keyPressEvent(QKeyEvent *e)
{
    QAbstractSlider::keyPressEvent(e);
    choose();
    update();
}
