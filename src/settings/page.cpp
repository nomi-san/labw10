// SPDX-License-Identifier: GPL-2.0-or-later
#include "page.h"
#include "common/scroll.h"
#include "pages.h"
#include "store.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QEvent>
#include <QSignalBlocker>
#include <QUrl>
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

// Puts the entries below each other, or only measures them. Returns where the last one ends.
int Page::stack(const QList<Entry> &all, QPoint corner, int room, bool apply)
{
    int y = corner.y();
    for (const Entry &e : all) {
        if (e.widget->isHidden() && e.widget->testAttribute(Qt::WA_WState_ExplicitShowHide))
            continue;
        const QSize hint = e.widget->sizeHint();
        const bool wraps = e.widget->hasHeightForWidth();
        const int w = wraps ? qMin(room, e.widest) : std::min({room, e.widest, hint.width()});
        const int h = qMax(wraps ? 0 : hint.height(), e.widget->heightForWidth(w));
        y += e.above;
        if (apply) {
            const int out = e.widget->property("outdent").toInt(); // how far it reaches over the edge
            e.widget->setGeometry(corner.x() - out, y, w + out, h);
        }
        y += h;
    }
    return y;
}

int Page::arrange(int width, bool apply) const
{
    static constexpr int links = 240, wide = 1136; // the column with the links, and the width of the window from which on there is one
    const bool two = window()->width() >= wide;
    const int right = width - m_edge - links;
    const int end = stack(m_entries, {m_edge, 8}, (two ? right - 24 : width - m_edge) - m_edge, apply);
    if (m_links.isEmpty())
        return end + 32;
    if (apply)
        for (const Entry &e : m_links)
            if (auto *title = qobject_cast<Text *>(e.widget))
                title->setKind(two ? Text::Body : Text::Heading);
    return 32 + (two ? qMax(end, stack(m_links, {right, 5}, links, apply)) : stack(m_links, {m_edge, end + 66}, width - 2 * m_edge, apply));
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

Link *Page::aside(Group group, const QString &text)
{
    const auto put = [this](QWidget *w, int above) {
        w->setParent(this);
        m_links.append({w, above, column});
    };
    const bool first = m_links.isEmpty() || std::exchange(m_group, group) != group;
    m_group = group;
    if (first)
        put(new Text(group == Related ? tr("Related settings") : tr("Help from the web")), m_links.isEmpty() ? 0 : 48);
    auto *l = new Link(text);
    put(l, group == Related ? (first ? 8 : 20) : first ? 16 : 8);
    return l;
}

void Page::addLinks(const PageInfo &info)
{
    const auto leadTo = [this](Link *l, const QString &address) { connect(l, &QPushButton::clicked, this, [address] { QDesktopServices::openUrl(QUrl(address)); }); };
    for (const QString &id : info.related)
        if (pageInfo(id)->useful())
            connect(aside(Related, pageInfo(id)->title), &QPushButton::clicked, this, [this, id] { Q_EMIT open(id); });
    for (const auto &[text, article] : info.help)
        leadTo(aside(Help, text), QStringLiteral("https://wiki.archlinux.org/title/") + article);
    auto *more = new Link(tr("Get help"), this, QStringLiteral("help"));
    m_links.append({more, m_links.isEmpty() ? 0 : 48, column});
    leadTo(more, QStringLiteral("https://github.com/nomi-san/labw10"));
}

void Page::reveal(const QString &title)
{
    QWidget *found = nullptr;
    for (const Entry &e : m_entries + m_links) {
        const auto *b = qobject_cast<QAbstractButton *>(e.widget);
        if (e.widget->isHidden() || (e.widget->accessibleName() != title && (!b || b->text() != title)))
            continue;
        if (!found || found->focusPolicy() == Qt::NoFocus) // a heading can have the name of its first entry
            found = e.widget;
    }
    if (!found)
        return;
    for (QWidget *p = parentWidget(); p; p = p->parentWidget())
        if (auto *s = qobject_cast<QScrollArea *>(p)) {
            s->ensureWidgetVisible(found, 0, 60);
            break;
        }
    found->setFocus(Qt::OtherFocusReason);
}
