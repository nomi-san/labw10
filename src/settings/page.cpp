// SPDX-License-Identifier: GPL-2.0-or-later
#include "page.h"
#include "common/scroll.h"
#include "store.h"

#include <QCoreApplication>
#include <QEvent>
#include <QSignalBlocker>
#include <algorithm>

Page::Page(QWidget *parent) : QWidget(parent)
{
    QSizePolicy s(QSizePolicy::Preferred, QSizePolicy::Preferred);
    s.setHeightForWidth(true); // the scroll area asks for the height that fits its width
    setSizePolicy(s);
}

void Page::insert(QWidget *w, int above, int widest)
{
    w->setParent(this);
    m_entries.append({w, above, widest});
}

void Page::setAbove(QWidget *w, int above)
{
    for (Entry &e : m_entries)
        if (e.widget == w && std::exchange(e.above, above) != above)
            QCoreApplication::postEvent(this, new QEvent(QEvent::LayoutRequest));
}

void Page::remove(QWidget *w)
{
    m_entries.removeIf([w](const Entry &e) { return e.widget == w; });
    w->hide();
    w->deleteLater();
    QCoreApplication::postEvent(this, new QEvent(QEvent::LayoutRequest));
}

void Page::setEdge(int left)
{
    if (std::exchange(m_edge, left) == left)
        return;
    arrange(width(), true);
    updateGeometry();
}

int Page::arrange(int width, bool apply) const
{
    const int room = width - 2 * m_edge;
    int y = 8;
    for (const Entry &e : m_entries) {
        if (e.widget->isHidden() && e.widget->testAttribute(Qt::WA_WState_ExplicitShowHide))
            continue;
        const QSize hint = e.widget->sizeHint();
        const bool wraps = e.widget->hasHeightForWidth();
        const int w = wraps ? qMin(room, e.widest) : std::min({room, e.widest, hint.width()});
        const int h = wraps ? e.widget->heightForWidth(w) : hint.height();
        y += e.above;
        if (apply)
            e.widget->setGeometry(m_edge, y, w, h);
        y += h;
    }
    return y + 32;
}

bool Page::event(QEvent *e)
{
    if (e->type() == QEvent::LayoutRequest) { // an entry changed its size, or was shown or hidden
        arrange(width(), true);
        updateGeometry();
    }
    return QWidget::event(e);
}

void Page::follow(QCheckBox *box, const QString &key, bool fallback)
{
    box->setChecked(Store::isOn(key, fallback));
    connect(box, &QCheckBox::toggled, box, [key](bool on) { Store::set(key, on); });
    connect(Store::instance(), &Store::changed, box, [box, key, fallback] {
        const QSignalBlocker quiet(box);
        box->setChecked(Store::isOn(key, fallback));
        box->update();
    });
}

Toggle *Page::toggle(const QString &title, const QString &key, bool fallback, int above)
{
    auto *t = add(new Toggle(title), above);
    follow(t, key, fallback);
    return t;
}

Check *Page::check(const QString &text, const QString &key, bool fallback, int above)
{
    auto *c = add(new Check(text), above);
    follow(c, key, fallback);
    return c;
}

Link *Page::link(const QString &text, const QString &page, int above)
{
    auto *l = add(new Link(text), above);
    connect(l, &QPushButton::clicked, this, [this, page] { Q_EMIT open(page); });
    return l;
}

void Page::reveal(const QString &title)
{
    for (const Entry &e : m_entries) {
        auto *b = qobject_cast<QAbstractButton *>(e.widget);
        if (e.widget->isHidden() || (b ? b->text() : e.widget->accessibleName()) != title)
            continue;
        for (QWidget *p = parentWidget(); p; p = p->parentWidget())
            if (auto *s = qobject_cast<QScrollArea *>(p)) {
                s->ensureWidgetVisible(e.widget, 0, 60);
                break;
            }
        e.widget->setFocus(Qt::OtherFocusReason);
        return;
    }
}
