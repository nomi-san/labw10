// SPDX-License-Identifier: GPL-2.0-or-later
#include "calendar.h"
#include "common/data.h"
#include "flyout.h"
#include "look.h"
#include "shell.h"

#include <QDateTime>
#include <QLocale>
#include <QPainter>
#include <QSettings>
#include <QWheelEvent>

static const QRect dateLine(24, 72, 250, 20), up(260, 122, 32, 32), down(308, 122, 32, 32), settingsLink(24, 461, 220, 22);
static constexpr int gridTop = 195, gridLeft = 12, cellWidth = 48, cellHeight = 42;

static QFont px(int size, int weight = QFont::Normal)
{
    QFont f = Labw10::uiFont(9, weight);
    f.setPixelSize(size);
    return f;
}

Calendar::Calendar()
{
    setMouseTracking(true);
    connect(&m_tick, &QTimer::timeout, this, qOverload<>(&QWidget::update));
}

void Calendar::showEvent(QShowEvent *)
{
    const QDate today = QDate::currentDate();
    m_month = QDate(today.year(), today.month(), 1);
    m_picked = {};
    m_tick.start(1000);
}

QDate Calendar::firstCell() const
{
    const int start = QLocale().firstDayOfWeek();
    return m_month.addDays(-((m_month.dayOfWeek() - start + 7) % 7));
}

void Calendar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
    const QLocale l;
    const QDateTime now = QDateTime::currentDateTime();
    const qreal dpr = devicePixelRatioF();

    // 12-hour clocks put AM or PM next to the large digits
    const bool half = Labw10::settings().value(QStringLiteral("clock/time"), QStringLiteral("h:mm AP")).toString().contains(u'A', Qt::CaseInsensitive);
    const QString time = half ? now.toString(QStringLiteral("h:mm:ss AP")).section(u' ', 0, 0) : now.toString(QStringLiteral("HH:mm:ss"));
    p.setPen(Qt::white);
    p.setFont(px(46, QFont::Light));
    p.drawText(QPoint(22, 61), time);
    if (half) {
        const int x = 22 + p.fontMetrics().horizontalAdvance(time) + 9;
        p.setFont(px(20));
        p.setPen(Look::dim);
        p.drawText(QPoint(x, 61), now.toString(QStringLiteral("AP")));
    }
    p.setFont(px(14));
    p.setPen(dateLine.contains(m_mouse) ? Look::dim : Look::link);
    Look::text(p, dateLine.translated(0, -1), Qt::AlignLeft, l.toString(now.date(), QLocale::LongFormat));
    p.fillRect(0, 111, width(), 1, Look::flyoutLine);

    p.setFont(px(15));
    p.setPen(QColor(0xf2, 0xf2, 0xf2));
    Look::text(p, QRect(dpr > 1 ? 24 : 23, 126, 220, 24), Qt::AlignLeft, l.toString(m_month, QStringLiteral("MMMM yyyy")));
    for (const auto &[r, name] : {std::pair(up, "chevron-up"), std::pair(down, "chevron-down")})
        p.drawPixmap(r.center() - QPoint(7, 7), Labw10::symbol(QLatin1StringView(name), 16, r.contains(m_mouse) ? Look::dim : QColor(Qt::white), dpr));

    p.setFont(px(12));
    p.setPen(Qt::white);
    for (int i = 0; i < 7; ++i)
        Look::text(p, QRect(gridLeft + i * cellWidth, 166, cellWidth, 22), Qt::AlignHCenter, l.dayName((l.firstDayOfWeek() + i - 1) % 7 + 1, QLocale::ShortFormat).left(2));

    p.setFont(px(15));
    const QDate first = firstCell(), today = now.date();
    for (int i = 0; i < 42; ++i) {
        const QDate d = first.addDays(i);
        const QRect r = QRect(gridLeft + i % 7 * cellWidth, gridTop + i / 7 * cellHeight, cellWidth, cellHeight).adjusted(1, 2, -1, 0);
        const bool in = d.month() == m_month.month();
        if (d == today) {
            p.setPen(QPen(Labw10::accent(), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r.adjusted(1, 1, -1, -1));
            p.fillRect(r.adjusted(4, 4, -4, -4), Labw10::accent());
        } else if (d == m_picked) {
            p.setPen(QPen(Labw10::accent(), 2));
            p.drawRect(r.adjusted(1, 1, -1, -1));
        } else if (r.contains(m_mouse)) {
            p.setPen(QPen(QColor(0x8a, 0x8a, 0x8a), 2));
            p.drawRect(r.adjusted(1, 1, -1, -1));
        }
        QFont f = px(15, d == today ? QFont::DemiBold : QFont::Normal);
        p.setFont(f);
        p.setPen(in ? QColor(Qt::white) : QColor(0x72, 0x72, 0x72));
        Look::text(p, r.translated(0, -2), Qt::AlignHCenter, QString::number(d.day()));
    }

    p.setFont(px(14));
    p.setPen(settingsLink.contains(m_mouse) ? Look::dim : Look::link);
    Look::text(p, settingsLink.translated(0, -1), Qt::AlignLeft, tr("Date and time settings"));
}

void Calendar::wheelEvent(QWheelEvent *e)
{
    m_month = m_month.addMonths(e->angleDelta().y() > 0 ? -1 : 1);
    update();
}

void Calendar::mouseMoveEvent(QMouseEvent *e)
{
    m_mouse = e->position().toPoint();
    update();
}

void Calendar::mousePressEvent(QMouseEvent *e)
{
    const QPoint p = e->position().toPoint();
    if (up.contains(p))
        m_month = m_month.addMonths(-1);
    else if (down.contains(p))
        m_month = m_month.addMonths(1);
    else if (dateLine.contains(p))
        m_month = QDate(QDate::currentDate().year(), QDate::currentDate().month(), 1);
    else if (settingsLink.contains(p)) {
        Flyout::dismissAll();
        Shell::instance()->editSettings();
    } else if (const QRect grid(gridLeft, gridTop, 7 * cellWidth, 6 * cellHeight); grid.contains(p))
        m_picked = firstCell().addDays((p.y() - gridTop) / cellHeight * 7 + (p.x() - gridLeft) / cellWidth);
    update();
}
