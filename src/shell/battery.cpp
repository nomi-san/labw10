// SPDX-License-Identifier: GPL-2.0-or-later
#include "battery.h"
#include "common/data.h"
#include "look.h"

#include <QPainter>

BatteryPanel::BatteryPanel() { connect(Battery::instance(), &Battery::changed, this, qOverload<>(&QWidget::update)); }

void BatteryPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
    const Battery *b = Battery::instance();
    p.drawPixmap(20, 32, Labw10::symbol(b->symbol(), 48, Qt::white, devicePixelRatioF()));
    QFont f = Labw10::uiFont(9, QFont::Light);
    f.setPixelSize(40);
    p.setFont(f);
    p.setPen(Qt::white);
    const QString n = QStringLiteral("%1%").arg(b->percent());
    p.drawText(QPoint(88, 70), n);
    const int x = 88 + p.fontMetrics().horizontalAdvance(n) + 14;
    f = Labw10::uiFont();
    f.setPixelSize(14);
    p.setFont(f);
    p.setPen(QColor(0xc8, 0xc8, 0xc8));
    Look::paragraph(&p, f, QRect(x, 30, width() - x - 12, 50), b->summary(), 2, Qt::AlignVCenter);
}
