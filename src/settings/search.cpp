// SPDX-License-Identifier: GPL-2.0-or-later
#include "search.h"
#include "pages.h"
#include "common/ui.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

struct Hit {
    const PageInfo *page;
    QString entry;
};

class Results : public QWidget
{
    Q_OBJECT
public:
    static constexpr int row = 43;

    explicit Results(QWidget *parent) : QWidget(parent)
    {
        setMouseTracking(true);
        hide();
    }
    void show(const QList<Hit> &hits, const QString &words)
    {
        m_hits = hits;
        m_words = words;
        m_now = -1;
        resize(width(), int(qMax<qsizetype>(1, hits.size())) * row + 2);
        QWidget::show();
        raise();
        update();
    }
    void step(int by)
    {
        if (!m_hits.isEmpty())
            m_now = (m_now + by + int(m_hits.size()) + (m_now < 0 && by < 0)) % int(m_hits.size());
        update();
    }
    const Hit *chosen() const { return m_hits.isEmpty() ? nullptr : &m_hits[qMax(0, m_now)]; }

Q_SIGNALS:
    void clicked();

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), Ui::theme().popupLine);
        p.fillRect(rect().adjusted(1, 1, -1, -1), Ui::theme().popup);
        p.setFont(Ui::font(Ui::body));
        if (m_hits.isEmpty()) {
            p.setPen(Ui::ink(60));
            Ui::line(p, QPointF(12, 12), p.fontMetrics().elidedText(tr("No results for %1").arg(m_words), Qt::ElideRight, width() - 24));
        }
        for (int i = 0; i < m_hits.size(); ++i) {
            const QRect r(1, 1 + i * row, width() - 2, row);
            if (i == m_now)
                p.fillRect(r, Ui::ink(10));
            p.drawPixmap(12, r.y() + 14, Labw10::symbol(m_hits[i].page->symbol, 16, Ui::accent(), devicePixelRatioF()));
            p.setPen(Ui::ink(100));
            const bool own = m_hits[i].entry != m_hits[i].page->title;
            Ui::line(p, QPointF(40, r.y() + 11), p.fontMetrics().elidedText(own ? m_hits[i].entry : tr("%1 settings").arg(m_hits[i].entry), Qt::ElideRight, width() - 52));
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override { m_now = at(e->position().toPoint()); update(); }
    void leaveEvent(QEvent *) override { m_now = -1; update(); }
    void mousePressEvent(QMouseEvent *e) override
    {
        if ((m_now = at(e->position().toPoint())) >= 0)
            Q_EMIT clicked();
    }

private:
    int at(const QPoint &p) const { const int i = (p.y() - 1) / row; return i >= 0 && i < m_hits.size() ? i : -1; }
    QList<Hit> m_hits;
    QString m_words;
    int m_now = -1;
};

SearchBox::SearchBox(QWidget *parent) : Field(tr("Find a setting"), QStringLiteral("search"), parent), m_results(new Results(parent->window()))
{
    connect(this, &QLineEdit::textEdited, this, &SearchBox::look);
    const auto go = [this] {
        if (const Hit *h = m_results->isVisible() ? m_results->chosen() : nullptr) {
            const Hit hit = *h;
            clear();
            m_results->hide();
            Q_EMIT found(hit.page->id, hit.entry);
        }
    };
    connect(this, &QLineEdit::returnPressed, this, go);
    connect(m_results, &Results::clicked, this, go);
}

// All words must occur, at the start of a word. Titles that begin with the text come first.
void SearchBox::look()
{
    const QString typed = text().trimmed();
    if (typed.isEmpty()) {
        m_results->hide();
        return;
    }
    const auto fits = [&typed](const QString &in) {
        for (const QString &w : typed.split(u' ', Qt::SkipEmptyParts))
            if (!in.startsWith(w, Qt::CaseInsensitive) && !in.contains(u' ' + w, Qt::CaseInsensitive))
                return false;
        return true;
    };
    QList<Hit> first, rest;
    for (const PageInfo &p : pages()) {
        if (!p.useful())
            continue;
        if (fits(p.title))
            (p.title.startsWith(typed, Qt::CaseInsensitive) ? first : rest).append({&p, p.title});
        for (const QString &e : p.entries) {
            const QString title = e.section(u'|', 0, 0);
            if (title != p.title && fits(title + u' ' + e.section(u'|', 1)))
                (title.startsWith(typed, Qt::CaseInsensitive) ? first : rest).append({&p, title});
        }
    }
    m_results->move(mapTo(window(), QPoint(0, height())));
    m_results->resize(width(), 0);
    m_results->show((first + rest).mid(0, 6), typed);
}

void SearchBox::keyPressEvent(QKeyEvent *e)
{
    if (m_results->isVisible() && (e->key() == Qt::Key_Down || e->key() == Qt::Key_Up)) {
        m_results->step(e->key() == Qt::Key_Down ? 1 : -1);
    } else if (e->key() == Qt::Key_Escape && !text().isEmpty()) {
        clear();
        m_results->hide();
    } else {
        Field::keyPressEvent(e);
    }
}

void SearchBox::focusOutEvent(QFocusEvent *e)
{
    m_results->hide();
    Field::focusOutEvent(e);
}

void SearchBox::hideEvent(QHideEvent *e)
{
    m_results->hide();
    Field::hideEvent(e);
}

#include "search.moc"
