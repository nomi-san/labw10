// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui.h"

#include <QFontMetricsF>
#include <QTextLayout>
#include <QtMath>

namespace Ui {

QColor ink(int percent)
{
    QColor c = theme().base;
    c.setAlphaF(float(percent) / 100);
    return c;
}

QColor accent(int shade)
{
    const QColor c = Labw10::accent();
    if (!shade)
        return c;
    // Windows' own shades of its blue keep the hue. The other colours follow the same steps.
    static constexpr float dark[] = {0.735f, 0.545f, 0.31f}, light[] = {0.26f, 0.49f, 0.71f};
    const float l = c.lightnessF();
    return QColor::fromHslF(qMax(0.0f, c.hslHueF()), c.hslSaturationF(), shade < 0 ? l * dark[-shade - 1] : l + (1 - l) * light[shade - 1]);
}

QFont font(int px, int weight)
{
    QFont f = Labw10::uiFont(px * 0.75, weight);
    f.setHintingPreference(QFont::PreferVerticalHinting);
    return f;
}

int widthOf(const QFont &f, const QString &text) { return qCeil(QFontMetricsF(f).horizontalAdvance(text)); }

// Letters reach 1.0791 em up from the line they stand on, and lines are 1.3301 em apart, as in Segoe UI.
static constexpr double up = 1.0791, pitch = 1.3301;

void line(QPainter &p, const QPointF &corner, const QString &text)
{
    p.drawText(corner + QPointF(0, qRound(QFontInfo(p.font()).pixelSize() * up)), text);
}

int paragraph(QPainter *p, int px, const QRect &r, const QString &text, int most)
{
    if (text.isEmpty())
        return 0;
    const QFont f = font(px);
    const QString all = QString(text).replace(u'\n', QChar::LineSeparator);
    QTextLayout layout(all, f);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    QStringList lines;
    layout.beginLayout();
    while (lines.size() < most) {
        QTextLine l = layout.createLine();
        if (!l.isValid())
            break;
        l.setLineWidth(r.width());
        lines << (lines.size() == most - 1 ? all.mid(l.textStart()) : all.mid(l.textStart(), l.textLength()));
    }
    layout.endLayout();
    const double high = px == small ? 16 : px * pitch, whole = double(lines.size()) * high;
    if (p) {
        p->setFont(f);
        double y = r.y() + qCeil(whole) - whole + px * up;
        for (qsizetype i = 0; i < lines.size(); ++i, y += high) {
            QString l = lines[i].replace(QChar::LineSeparator, u' ').trimmed();
            if (i == most - 1)
                l = QFontMetricsF(f).elidedText(l, Qt::ElideRight, r.width());
            p->drawText(QPointF(r.x(), qRound(y)), l);
        }
    }
    return qCeil(whole);
}

void headline(QPainter &p, const QFont &f, const QPointF &corner, const QString &text)
{
    if (text.isEmpty())
        return;
    p.setFont(f);
    line(p, corner - QPointF(QFontMetricsF(f).leftBearing(text.front()), 0), text);
}

} // namespace Ui
