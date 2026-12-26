// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui.h"

#include <QFontMetricsF>
#include <QtMath>

namespace Ui {

QColor heat(int level)
{
    static const QColor colours[] = {0xfff9e4, 0xfff4c4, 0xf9eca8, 0xffe487, 0xffd264, 0xffc63d, 0xfcb816, 0xfca71d, 0xfc682a, 0xfc682a};
    return colours[qBound(0, level, 9)];
}

QFont font(int px, int weight)
{
    QFont f = Labw10::uiFont(px * 0.75, weight);
    if (px == 11) // Windows rounds the width of each letter, which shows most at this size
        f.setLetterSpacing(QFont::AbsoluteSpacing, 0.2);
    return f;
}

int lineHeight(int px) { return px == 11 ? 13 : int(px * 1.33); }
int ascent(int px) { return px == 11 ? 11 : qRound(px * 1.079 - 0.6); }

int widthOf(const QFont &f, const QString &text) { return qCeil(QFontMetricsF(f).horizontalAdvance(text)); }

void text(QPainter &p, const QRectF &box, Qt::Alignment horizontal, const QString &text)
{
    if (text.isEmpty())
        return;
    const QFontMetricsF m(p.font());
    const int px = QFontInfo(p.font()).pixelSize();
    QString t = text;
    double w = m.horizontalAdvance(t);
    if (w > box.width() + 0.5) {
        t = m.elidedText(t, Qt::ElideRight, box.width());
        w = m.horizontalAdvance(t);
    }
    const double x = horizontal & Qt::AlignRight ? box.right() - w : horizontal & Qt::AlignHCenter ? box.x() + (box.width() - w) / 2 : box.x();
    p.drawText(QPointF(x, box.y() + qFloor((box.height() - lineHeight(px)) / 2) + ascent(px)), t);
}

} // namespace Ui
