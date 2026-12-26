// SPDX-License-Identifier: GPL-2.0-or-later
#include "graph.h"
#include "ui.h"

#include <QPainterPath>

namespace Ui {
// From the theme of Windows 10, class CHARTVIEW
const GraphColors processorGraph{0x117dbb, 0xd9eaf4, QColor(0x11, 0x7d, 0xbb, 225), QColor(0x33, 0x86, 0xb5, 18), QColor(0x81b3d2), {}};
const GraphColors memoryGraph{0x8b12ae, 0xecdef0, QColor(0x95, 0x28, 0xb4, 225), QColor(0x81, 0x72, 0x85, 23), {}, {}};
const GraphColors diskGraph{0x4da60c, 0xdbedce, QColor(0x4d, 0xa6, 0x0c, 225), QColor(0x4d, 0xa6, 0x0c, 23), QColor(0x79d50d), QColor(0xa4de9a)};
const GraphColors networkGraph{0xa74f01, 0xeedecf, QColor(0xa7, 0x4f, 0x01, 225), QColor(0xe0, 0x82, 0x2f, 25), QColor(0xdf672c), QColor(0xd2a883)};
} // namespace Ui

void Graph::paint(QPainter &p, const QRect &r, const GraphColors &c) const
{
    p.save();
    const QRect in = r.adjusted(1, 1, -1, -1);
    p.fillRect(r, Qt::white);
    p.setClipRect(in, Qt::IntersectClip);

    const double step = in.width() / 59.0, right = in.x() + in.width();
    const int every = in.width() > 800 ? 3 : in.width() > 450 ? 4 : 10; // values between two lines of the grid
    for (int k = round % every; k < 61; k += every)
        p.fillRect(QRect(int(right - k * step) - 1, in.y(), 1, in.height()), c.grid);
    for (int i = 1; i < 10; ++i)
        p.fillRect(QRect(in.x(), in.y() + in.height() * i / 10 - 1, in.width(), 1), c.grid);

    const auto height = [&](double v) { return in.y() + in.height() - in.height() * qMin(v / most, 1.2); };
    if (mark > 0)
        p.fillRect(QRect(in.x(), int(height(mark)), in.width(), 1), c.mark);
    p.setRenderHint(QPainter::Antialiasing);
    for (const Line &l : lines) {
        if (l.values.isEmpty())
            continue;
        const qsizetype n = l.values.size();
        const double floor = in.y() + in.height();
        // before the first value there was nothing, so the line rises from the bottom to it
        QPainterPath path(QPointF(right - double(n < 61 ? n : 60) * step, n < 61 ? floor : height(l.values.first()) - 0.5));
        for (qsizetype i = 0; i < n; ++i)
            path.lineTo(right - double(n - 1 - i) * step, height(l.values[i]) - 0.5);
        QPainterPath area = path;
        area.lineTo(right, floor);
        area.lineTo(path.elementAt(0).x, floor);
        area.closeSubpath();
        p.fillPath(area, l.fill);
        QPen pen(l.color, 1);
        if (l.dashed)
            pen.setDashPattern({3, 1.5});
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }
    p.setRenderHint(QPainter::Antialiasing, false);
    if (mark > 0) {
        p.setPen(Ui::label);
        p.setFont(Ui::font(11));
        const int y = int(height(mark)), above = y - 16;
        Ui::text(p, QRectF(in.x(), above > in.y() ? above : y + 2, in.width() - 4, 13), Qt::AlignRight, markText);
    }
    p.setClipping(false);
    p.restore();
    for (const QRect &side : {QRect(r.x(), r.y(), r.width(), 1), QRect(r.x(), r.bottom(), r.width(), 1), QRect(r.x(), r.y(), 1, r.height()), QRect(r.right(), r.y(), 1, r.height())})
        p.fillRect(side, c.edge);
}
