// SPDX-License-Identifier: GPL-2.0-or-later
#include "calendar.h"
#include "common/data.h"
#include "common/effects.h"
#include "look.h"

#include <QDateTime>
#include <QLocale>
#include <QPainter>
#include <QSet>
#include <QSettings>
#include <QWheelEvent>
#include <QtMath>

// The places are those of the calendar control in Windows, which this one follows. pages: the part below the title
static const QRect dateLine(24, 72, 250, 20), titleBar(12, 118, 240, 40), up(252, 118, 48, 40), down(300, 118, 48, 40), pages(12, 158, 336, 290);
static constexpr int weekdays = 38; // the height of their names above the days
static constexpr int leaving = 233, changing = 733; // ms: the old page is gone, the new one is there

static QFont px(int size, int weight = QFont::Normal)
{
    QFont f = Labw10::uiFont(9, weight);
    f.setPixelSize(size);
    return f;
}

// Moves the page by whole rows
class Rows : public Glide
{
public:
    explicit Rows(Calendar *c) : Glide(c), m_calendar(c) {}

protected:
    double value() const override { return m_calendar->m_at; }
    double most() const override { return m_calendar->most(); }
    double rest(double at) const override { return qRound(at / m_calendar->grid().pitch) * m_calendar->grid().pitch; }
    void take(double at) override
    {
        m_calendar->m_at = qBound(0.0, at, most());
        m_calendar->update();
    }

private:
    Calendar *m_calendar;
};

Calendar::Calendar() : m_rows(new Rows(this))
{
    setMouseTracking(true);
    connect(&m_tick, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    connect(m_rows, &QAbstractAnimation::stateChanged, this, qOverload<>(&QWidget::update)); // the entry below the pointer lights up again
    m_change.setStartValue(0);
    m_change.setEndValue(changing);
    m_change.setDuration(changing);
    connect(&m_change, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(&m_change, &QAbstractAnimation::stateChanged, this, [this](QAbstractAnimation::State now) {
        if (now == QAbstractAnimation::Stopped)
            m_old = m_new = {};
        update();
    });
}

void Calendar::showEvent(QShowEvent *)
{
    m_picked = QDate::currentDate();
    m_firstYear = QDate(m_picked.year() - 100, 1, 1);
    m_firstWeek = m_firstYear.addDays(-((m_firstYear.dayOfWeek() - QLocale().firstDayOfWeek() + 7) % 7));
    m_page = Days;
    m_at = placeOf(titleOf(Days, m_picked));
    m_tick.start(1000);
}

void Calendar::hideEvent(QHideEvent *)
{
    m_tick.stop();
    m_rows->stop();
    m_change.stop();
}

Calendar::Grid Calendar::grid() const
{
    if (m_page == Days)
        return {pages.adjusted(0, weekdays, 0, 0), 7, 6, 42};
    return {pages, 4, 4, 72.5};
}

QDate Calendar::dateOf(int entry) const
{
    return m_page == Days ? first().addDays(entry) : m_page == Months ? first().addMonths(entry) : first().addYears(entry); // the current year is always at the left
}

int Calendar::entryOf(const QDate &d) const
{
    const int years = d.year() - first().year();
    return m_page == Days ? int(first().daysTo(d)) : m_page == Months ? years * 12 + d.month() - 1 : years;
}

int Calendar::entryAt(const QPoint &p) const
{
    const Grid g = grid();
    if (!g.area.contains(p))
        return -1;
    return qFloor((p.y() - g.area.y() + m_at) / g.pitch) * g.columns + (p.x() - g.area.x()) * g.columns / g.area.width();
}

QDate Calendar::titleOf(Page page, const QDate &d)
{
    return page == Days ? QDate(d.year(), d.month(), 1) : QDate(page == Months ? d.year() : d.year() / 10 * 10, 1, 1);
}

// What is in the middle of the page decides.
QDate Calendar::titleAt(double at) const
{
    const Grid g = grid();
    return titleOf(m_page, dateOf(qFloor(at / g.pitch + 0.5) * g.columns + (m_page == Days ? 24 : 7)));
}

double Calendar::placeOf(const QDate &d) const
{
    const Grid g = grid();
    return qMin(entryOf(d) / g.columns * g.pitch, most());
}

double Calendar::most() const
{
    const Grid g = grid();
    return (entryOf(m_firstYear.addYears(201).addDays(-1)) / g.columns + 1 - g.rows) * g.pitch;
}

QPixmap Calendar::picture() const
{
    QPixmap pm(pages.size() * devicePixelRatioF());
    pm.setDevicePixelRatio(devicePixelRatioF());
    pm.fill(Look::flyout);
    QPainter p(&pm);
    p.translate(-pages.topLeft());
    paintPage(p);
    return pm;
}

// The old page fades out and the new one in. Both grow on the way to a shorter time and shrink on the way to a longer one.
void Calendar::open(Page page, const QDate &d)
{
    m_rows->stop();
    m_change.stop();
    const QPixmap old = picture();
    m_closer = page < m_page;
    m_page = page;
    m_at = placeOf(titleOf(page, d));
    if (!Effects::on(Effects::Popups))
        return update();
    m_change.start();
    m_old = old;
    m_new = picture();
}

void Calendar::go(const QDate &d) { m_rows->send(placeOf(titleOf(m_page, d))); }

void Calendar::paintPage(QPainter &p) const
{
    const QLocale l;
    const Grid g = grid();
    const QDate today = QDate::currentDate(), title = titleAt(m_at);
    if (m_page == Days) {
        QStringList names;
        for (int i = 0; i < 7; ++i)
            names << l.dayName((l.firstDayOfWeek() + i - 1) % 7 + 1, QLocale::ShortFormat).left(2);
        if (QSet<QString>(names.begin(), names.end()).size() < 7) // in some languages they all begin alike
            for (int i = 0; i < 7; ++i)
                names[i] = l.dayName((l.firstDayOfWeek() + i - 1) % 7 + 1, QLocale::NarrowFormat);
        p.setFont(px(12));
        p.setPen(Qt::white);
        for (int i = 0; i < 7; ++i)
            Look::text(p, QRect(pages.x() + i * 48, 166, 48, 22), Qt::AlignHCenter, names[i]);
    }

    const bool still = !m_rows->isRunning() && m_change.state() == QAbstractAnimation::Stopped;
    const int hot = still ? entryAt(m_mouse) : -1, width = g.area.width() / g.columns;
    const qreal dpr = p.device()->devicePixelRatio();
    p.save();
    p.setClipRect(g.area, Qt::IntersectClip);
    for (int row = qFloor(m_at / g.pitch); row * g.pitch < m_at + g.area.height(); ++row) {
        p.save();
        p.translate(g.area.x(), qFloor((g.area.y() + row * g.pitch - m_at) * dpr + 0.5) / dpr);
        for (int column = 0; column < g.columns; ++column) {
            const int entry = row * g.columns + column;
            const QDate d = dateOf(entry);
            const QRect r(column * width + 1, 1, width - 2, int(g.pitch) - 2);
            const bool now = m_page == Days ? d == today : d.year() == today.year() && (m_page == Years || d.month() == today.month());
            const bool picked = m_page == Days && d == m_picked;
            if (now)
                p.fillRect(r, Labw10::accent());
            if (now && picked) { // a black line between the frame and the inside
                p.fillRect(r.adjusted(2, 2, -2, -2), Qt::black);
                p.fillRect(r.adjusted(4, 4, -4, -4), Labw10::accent());
            } else if (picked || entry == hot) {
                p.setPen(QPen(picked ? Labw10::accent() : QColor(0xff, 0xff, 0xff, 0x66), 2));
                p.setBrush(Qt::NoBrush);
                p.drawRect(r.adjusted(1, 1, -1, -1));
            }
            p.setFont(px(15, now ? QFont::DemiBold : QFont::Normal));
            p.setPen(now || titleOf(m_page, d) == title ? QColor(Qt::white) : QColor(0x79, 0x79, 0x79));
            Look::text(p, m_page == Days ? r.translated(0, -2) : r, Qt::AlignHCenter,
                       m_page == Days ? QString::number(d.day()) : m_page == Months ? l.standaloneMonthName(d.month(), QLocale::ShortFormat) : QString::number(d.year()));
        }
        p.restore();
    }
    p.restore();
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

    const bool changes = m_change.state() == QAbstractAnimation::Running;
    const int ms = m_change.currentTime();
    const QDate title = titleAt(m_at);
    p.setOpacity(changes ? qMin(1.0, ms / 167.0) : 1);
    QFont f = px(15);
    f.setHintingPreference(QFont::PreferVerticalHinting); // keeps the natural width of the letters
    p.setFont(f);
    p.setPen(m_page == Years || titleBar.contains(m_mouse) ? QColor(Qt::white) : QColor(0xdf, 0xdf, 0xdf));
    Look::text(p, QRect(24, 126, 220, 24), Qt::AlignLeft,
               m_page == Days ? l.toString(title, QStringLiteral("MMMM yyyy")) : m_page == Months ? QString::number(title.year())
                              : QStringLiteral("%1 - %2").arg(title.year()).arg(title.year() + 9));
    p.setOpacity(1);
    for (const auto &[r, name] : {std::pair(up, "chevron-up"), std::pair(down, "chevron-down"), std::pair(up, "chevron-up"), std::pair(down, "chevron-down")}) // twice: Windows draws such thin lines stronger
        p.drawPixmap(r.center() - QPoint(7, 7), Labw10::symbol(QLatin1StringView(name), 16, r.contains(m_mouse) ? QColor(Qt::white) : QColor(0xd2, 0xd2, 0xd2), dpr));

    if (!changes) {
        paintPage(p);
        return;
    }
    static const QEasingCurve curve = [] {
        QEasingCurve c(QEasingCurve::BezierSpline);
        c.addCubicBezierSegment({0.1, 0.9}, {0.2, 1}, {1, 1});
        return c;
    }();
    const bool leaves = ms < leaving;
    const double t = curve.valueForProgress(leaves ? double(ms) / leaving : double(ms - leaving) / (changing - leaving));
    const double small = 0.84, large = 1.29, scale = leaves ? 1 + ((m_closer ? large : small) - 1) * t : 1 + ((m_closer ? small : large) - 1) * (1 - t);
    p.setClipRect(pages);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setOpacity(leaves ? 1 - t : t);
    p.translate(QRectF(pages).center());
    p.scale(scale, scale);
    p.drawPixmap(QPointF(-pages.width() / 2.0, -pages.height() / 2.0), leaves ? m_old : m_new);
}

void Calendar::wheelEvent(QWheelEvent *e)
{
    e->accept();
    m_change.stop();
    if (e->phase() != Qt::NoScrollPhase)
        m_rows->wheel(e, 0); // the page follows the fingers and comes to rest at a whole row
    else if (const int n = m_notches.count(e))
        m_rows->send(m_rows->goal() - n * grid().pitch);
}

void Calendar::mouseMoveEvent(QMouseEvent *e)
{
    m_mouse = e->position().toPoint();
    update();
}

void Calendar::mousePressEvent(QMouseEvent *e)
{
    m_mouse = e->position().toPoint();
    const QDate title = titleAt(m_rows->goal());
    if (e->button() != Qt::LeftButton)
        return;
    if (dateLine.contains(m_mouse)) { // back to today
        m_picked = {};
        m_page == Days ? go(QDate::currentDate()) : open(Days, QDate::currentDate());
    } else if (titleBar.contains(m_mouse)) {
        if (m_page != Years)
            open(Page(m_page + 1), title);
    } else if (up.contains(m_mouse) || down.contains(m_mouse)) {
        const int by = up.contains(m_mouse) ? -1 : 1;
        go(m_page == Days ? title.addMonths(by) : title.addYears(m_page == Months ? by : 10 * by));
    } else if (const int entry = entryAt(m_mouse); entry >= 0 && (m_change.state() == QAbstractAnimation::Stopped || m_change.currentTime() > leaving)) {
        if (m_page == Days)
            m_picked = dateOf(entry);
        else
            open(Page(m_page - 1), dateOf(entry));
    }
    update();
}
