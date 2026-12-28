// SPDX-License-Identifier: GPL-2.0-or-later
#include "battery.h"
#include "common/powermode.h"
#include "common/ui.h"
#include "flyout.h"
#include "look.h"
#include "shell.h"

#include <QMouseEvent>
#include <QPainter>

void ModeSlider::write(QPainter &p, const QPointF &corner, const QString &text) const { Look::line(p, corner, text); }

BatteryPanel::BatteryPanel()
{
    setMouseTracking(true);
    connect(Battery::instance(), &Battery::changed, this, qOverload<>(&QWidget::update));
    connect(PowerMode::instance(), &PowerMode::changed, this, &BatteryPanel::refresh);
    refresh();
}

void BatteryPanel::refresh()
{
    m_slider->setGeometry({{12, 86}, m_slider->sizeHint()});
    m_slider->setVisible(PowerSlider::isUseful());
    updateGeometry();
}

QRect BatteryPanel::link() const { return {12, PowerSlider::isUseful() ? 216 : 90, Ui::widthOf(Ui::font(Ui::body), tr("Battery settings")), 24}; }

void BatteryPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
    const Battery *b = Battery::instance();
    p.drawPixmap(8, 2, Labw10::symbol(b->symbol(), 64, Qt::white, devicePixelRatioF()));
    const QFont large = Ui::font(46, QFont::Light), usual = Ui::font(Ui::body);
    const QString percent = QStringLiteral("%1%").arg(b->percent());
    p.setPen(Qt::white);
    p.setFont(large);
    Look::line(p, {84, 3.5}, percent);
    p.setPen(QColor(0xa5, 0xa5, 0xa5));
    p.setFont(usual);
    const QStringList time = b->time().split(u'\n');
    for (int i = 0; i < time.size(); ++i) // one line or two, with the same middle
        Look::line(p, {84.0 + Ui::widthOf(large, percent) + 14, 27 + 18.6 * i - 9.3 * (time.size() - 1)}, time[i]);
    p.setPen(m_hot ? Look::dim : Look::link);
    Look::line(p, link().topLeft() + QPoint(0, 3), tr("Battery settings"));
}

void BatteryPanel::mouseMoveEvent(QMouseEvent *e)
{
    if (const bool hot = link().contains(e->position().toPoint()); std::exchange(m_hot, hot) != hot)
        update();
}

void BatteryPanel::leaveEvent(QEvent *)
{
    m_hot = false;
    update();
}

void BatteryPanel::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || !link().contains(e->position().toPoint()))
        return;
    Flyout::dismissAll();
    Shell::instance()->openSettings(QStringLiteral("battery"));
}
