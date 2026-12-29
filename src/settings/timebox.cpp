// SPDX-License-Identifier: GPL-2.0-or-later
#include "timebox.h"
#include "common/effects.h"
#include "common/ui.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTimer>
#include <QVariantAnimation>
#include <functional>

using Ui::ink;

// Where the columns are, without the edge of the box
static QList<QRect> columnsOf(const QRect &r)
{
    QList<QRect> all;
    const int count = TimeBox::half() ? 3 : 2, wide = (r.width() - 2 * (count - 1)) / count;
    for (int i = 0; i < count; ++i)
        all << QRect(r.x() + i * (wide + 2), r.y(), wide, r.height());
    return all;
}

static void middle(QPainter &p, const QRect &column, qreal y, const QString &text)
{
    const qreal wide = QFontMetricsF(p.font()).horizontalAdvance(text);
    Ui::line(p, QPointF(column.x() + (column.width() - wide) / 2, y), text);
}

namespace {
// What counts is in the middle row. The columns turn under it, and those of the hours and minutes have no end.
class TimeList : public QWidget
{
public:
    TimeList(TimeBox *box, std::function<void(QTime)> done) : QWidget(box, Qt::Popup | Qt::FramelessWindowHint), m_done(std::move(done))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setMouseTracking(true);
        resize(box->width(), 398);
        const QList<QRect> places = columnsOf(QRect(1, 1, width() - 2, foot - 1));
        const QTime t = box->time();
        for (int i = 0; i < places.size(); ++i) {
            Column c{places[i], {}, true, 0, 0, 0};
            if (i == 0) {
                for (int h = 0; h < (TimeBox::half() ? 12 : 24); ++h)
                    c.texts << TimeBox::text(QTime(h, 0), 0);
                c.now = t.hour();
            } else if (i == 1) {
                for (int m = 0; m < 60; m += 15)
                    c.texts << TimeBox::text(QTime(0, m), 1);
                c.now = t.minute() / 15;
            } else {
                c.texts << TimeBox::text(QTime(1, 0), 2) << TimeBox::text(QTime(13, 0), 2);
                c.turns = false;
                c.now = t.hour() / 12;
            }
            c.from = c.shown = c.now;
            m_columns << c;
        }
        m_turn.setStartValue(0.0);
        m_turn.setEndValue(1.0);
        m_turn.setEasingCurve(QEasingCurve::OutCubic);
        connect(&m_turn, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            for (Column &c : m_columns)
                c.shown = c.from + (c.now - c.from) * v.toDouble();
            update();
        });
        connect(&m_again, &QTimer::timeout, this, [this] {
            m_again.setInterval(100);
            press();
        });
        move(box->mapToGlobal(box->box().topLeft() + QPoint(0, 16 - row / 2 - centre))); // the middle row lies over the box
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), Ui::theme().popupLine);
        p.fillRect(rect().adjusted(1, 1, -1, -1), Ui::theme().popup);
        QColor strip = Ui::accent();
        strip.setAlphaF(0.4f);
        p.fillRect(1, centre, width() - 2, row, strip);
        p.setFont(Ui::font(Ui::body));
        const QPoint at = mapFromGlobal(QCursor::pos());
        for (qsizetype i = 0; i < m_columns.size(); ++i) {
            const Column &c = m_columns[i];
            p.setClipRect(c.place);
            for (int n = qFloor(c.shown) - 4; n <= qCeil(c.shown) + 5; ++n) {
                if (!c.turns && (n < 0 || n >= c.texts.size()))
                    continue;
                const qreal y = centre + (n - c.shown) * row;
                const QRectF cell(c.place.x(), y, c.place.width(), row);
                if (m_mouse && m_part == Rows && m_column == i && cell.contains(at))
                    p.fillRect(cell, ink(m_down ? 20 : 10));
                p.setPen(ink(100));
                middle(p, c.place, y + 9, c.text(n));
            }
            if (m_mouse && m_column == i && m_part != Foot)
                for (const Part part : {Up, Down}) {
                    const QRect r(c.place.x(), part == Up ? 1 : foot - arrow, c.place.width(), arrow);
                    p.fillRect(r, QColor(0xe6, 0xe6, 0xe6));
                    if (m_part == part)
                        p.fillRect(r, ink(m_down ? 20 : 10));
                    p.drawPixmap(r.center() - QPoint(4, 4), Labw10::symbol(part == Up ? QStringLiteral("chevron-up") : QStringLiteral("chevron-down"), 10, ink(100), devicePixelRatio()));
                }
            p.setClipping(false);
            if (i)
                p.fillRect(c.place.x() - 2, 1, 2, foot - 1, ink(20));
            if (!m_mouse && m_column == i) { // the column that the keys turn
                p.setPen(QPen(ink(100), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
                p.drawRect(QRectF(c.place.x(), centre, c.place.width(), row).adjusted(1, 1, -1, -1));
            }
        }
        const int half = (width() - 2) / 2;
        for (int i = 0; i < 2; ++i) {
            const QRect r(1 + i * half, foot, half, height() - 1 - foot);
            if (m_mouse && m_part == Foot && m_column == i)
                p.fillRect(r, ink(m_down ? 20 : 10));
            p.drawPixmap(r.x() + (half - 16) / 2, foot + 12, Labw10::symbol(i ? QStringLiteral("cancel") : QStringLiteral("accept"), 16, ink(100), devicePixelRatio()));
        }
        p.fillRect(1, foot, width() - 2, 2, ink(20));
    }
    void mouseMoveEvent(QMouseEvent *e) override { point(e->position().toPoint()); }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (!rect().contains(e->position().toPoint()))
            return QWidget::mousePressEvent(e); // closes the list
        point(e->position().toPoint());
        m_down = true;
        if (m_part == Up || m_part == Down) {
            press();
            m_again.start(400);
        }
        update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        m_again.stop();
        point(e->position().toPoint());
        if (!std::exchange(m_down, false) || !rect().contains(e->position().toPoint()))
            return;
        if (m_part == Foot)
            return finish(m_column == 0);
        if (m_part == Rows && m_column >= 0)
            turn(m_column, qFloor(m_columns[m_column].shown + (e->position().y() - centre) / row) - m_columns[m_column].now);
        update();
    }
    void wheelEvent(QWheelEvent *e) override
    {
        point(e->position().toPoint());
        m_wheel += e->angleDelta().y();
        const int rows = m_wheel / 120;
        m_wheel -= rows * 120;
        if (rows && m_part != Foot && m_column >= 0)
            turn(m_column, -rows);
    }
    void leaveEvent(QEvent *) override { m_mouse = false; m_column = -1; update(); }
    void keyPressEvent(QKeyEvent *e) override
    {
        const int count = int(m_columns.size());
        const auto go = [this, count](int by) {
            m_column = m_mouse || m_column < 0 ? (by > 0 ? 0 : count - 1) : (m_column + by + count) % count;
            m_mouse = false;
            update();
        };
        const auto by = [this](int rows) {
            if (m_mouse || m_column < 0)
                m_column = 0;
            m_mouse = false;
            turn(m_column, rows);
        };
        switch (e->key()) {
        case Qt::Key_Left: case Qt::Key_Backtab: go(-1); break;
        case Qt::Key_Right: case Qt::Key_Tab: go(1); break;
        case Qt::Key_Up: by(-1); break;
        case Qt::Key_Down: by(1); break;
        case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space: finish(true); break;
        case Qt::Key_Escape: finish(false); break;
        default: break;
        }
    }
    bool focusNextPrevChild(bool) override { return false; }

private:
    static constexpr int row = 40, centre = 159, foot = 356, arrow = 22;
    enum Part { Rows, Up, Down, Foot };
    struct Column {
        QRect place;
        QStringList texts;
        bool turns; // without an end
        int now; // the row in the middle. In columns without an end it can be any number.
        double from, shown; // while it moves
        int index() const { return int(((now % texts.size()) + texts.size()) % texts.size()); }
        QString text(int n) const { return texts[((n % texts.size()) + texts.size()) % texts.size()]; }
    };

    void point(const QPoint &at) // what is under the pointer
    {
        m_mouse = true;
        m_column = -1;
        m_part = at.y() >= foot ? Foot : at.y() < arrow ? Up : at.y() >= foot - arrow ? Down : Rows;
        if (m_part == Foot)
            m_column = rect().contains(at) ? at.x() >= width() / 2 : -1;
        else
            for (int i = 0; i < m_columns.size(); ++i)
                if (at.x() >= m_columns[i].place.x() && at.x() <= m_columns[i].place.right() + 2)
                    m_column = i;
        update();
    }
    void press()
    {
        if (m_column >= 0)
            turn(m_column, m_part == Up ? -1 : 1);
    }
    void turn(int column, int rows)
    {
        Column &c = m_columns[column];
        const int to = c.turns ? c.now + rows : qBound(0, c.now + rows, int(c.texts.size()) - 1);
        if (to == c.now)
            return;
        m_turn.stop();
        for (Column &x : m_columns)
            x.from = x.shown;
        c.now = to;
        m_turn.setDuration(qMax(1, Effects::time(Effects::Controls, 200)));
        m_turn.start();
    }
    void finish(bool take)
    {
        const int hour = m_columns[0].index() + (m_columns.size() > 2 ? 12 * m_columns[2].index() : 0);
        const QTime t(hour, m_columns[1].index() * 15);
        close();
        if (take)
            m_done(t);
    }

    std::function<void(QTime)> m_done;
    QList<Column> m_columns;
    QVariantAnimation m_turn;
    QTimer m_again; // while an arrow is held
    Part m_part = Rows;
    int m_column = -1, m_wheel = 0; // under the pointer, or of the keys
    bool m_mouse = false, m_down = false;
};
} // namespace

bool TimeBox::half() { return Labw10::settings().value(QStringLiteral("clock/time"), QStringLiteral("h:mm AP")).toString().contains(u'A', Qt::CaseInsensitive); }

QString TimeBox::text(QTime t, int column)
{
    if (column == 2)
        return t.toString(QStringLiteral("AP")); // as on the taskbar
    return column == 1 ? QStringLiteral("%1").arg(t.minute(), 2, 10, QLatin1Char('0')) : QString::number(half() ? (t.hour() + 11) % 12 + 1 : t.hour());
}

TimeBox::TimeBox(const QString &title, QWidget *parent) : QWidget(parent), m_title(title)
{
    setAttribute(Qt::WA_Hover);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(title);
    setProperty("ringFrom", box().y());
}

QRect TimeBox::box() const { return {0, 27, width_, 32}; }

void TimeBox::setTime(QTime time)
{
    m_time = time;
    setAccessibleDescription(QLocale().toString(time, QLocale::ShortFormat));
    update();
}

void TimeBox::drop()
{
    if (m_list)
        return;
    m_list = new TimeList(this, [this](QTime t) {
        if (std::exchange(m_time, t) == t)
            return;
        setTime(t);
        Q_EMIT chosen(t);
    });
    m_list->show();
    m_list->setFocus();
}

void TimeBox::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setFont(Ui::font(Ui::body));
    p.setPen(ink(isEnabled() ? 100 : 40));
    Ui::line(p, {}, m_title);
    const QRect r = box();
    const bool hot = underMouse() && r.contains(mapFromGlobal(QCursor::pos()));
    const QList<QRect> columns = columnsOf(r.adjusted(2, 2, -2, -2));
    if (isEnabled()) {
        p.fillRect(r, m_down ? ink(20) : Ui::theme().field);
        p.setPen(QPen(ink(hot && !m_down ? 60 : 40), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.drawRect(QRectF(r).adjusted(1, 1, -1, -1));
    } else {
        p.fillRect(r, ink(20));
    }
    for (int i = 0; i < columns.size(); ++i) {
        if (i)
            p.fillRect(columns[i].x() - 2, columns[i].y(), 2, columns[i].height(), ink(20));
        p.setPen(ink(isEnabled() ? 100 : 40));
        middle(p, columns[i], r.y() + 6, text(m_time, i));
    }
}

void TimeBox::mousePressEvent(QMouseEvent *e)
{
    m_down = e->button() == Qt::LeftButton && box().contains(e->position().toPoint());
    update();
}

void TimeBox::mouseReleaseEvent(QMouseEvent *e)
{
    if (std::exchange(m_down, false) && box().contains(e->position().toPoint()))
        drop();
    update();
}

void TimeBox::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
        drop();
    else
        QWidget::keyPressEvent(e);
}
