// SPDX-License-Identifier: GPL-2.0-or-later
#include "smallview.h"
#include "common/apps.h"
#include "common/toplevels.h"
#include "rowlist.h"

#include <QCollator>
#include <QGuiApplication>
#include <QTimer>

SmallView::SmallView(QWidget *parent) : Page(parent), m_list(new RowList(this))
{
    m_list->setEmptyText(tr("There are no running apps"));
    setFocusProxy(m_list);
    connect(m_list, &RowList::chosenChanged, this, &Page::actionsChanged);
    auto *later = new QTimer(this); // windows come and go several at once
    later->setSingleShot(true);
    later->setInterval(20);
    connect(later, &QTimer::timeout, this, &SmallView::fill);
    auto *all = Toplevels::instance();
    for (auto signal : {&Toplevels::added, &Toplevels::changed, &Toplevels::removed})
        connect(all, signal, later, qOverload<>(&QTimer::start));
    fill();
}

void SmallView::fill()
{
    std::vector<RowList::Row> rows;
    QSet<quint64> seen;
    for (const Toplevel *w : Toplevels::instance()->windows()) {
        if (w->appId == QGuiApplication::desktopFileName())
            continue;
        const App *app = Apps::instance()->byAppId(w->appId);
        const QString name = app ? app->name : w->title;
        const quint64 id = qHash(app ? app->id : w->appId) | 1;
        if (!seen.contains(id))
            rows.push_back({id, name, Apps::icon(app ? app->icon : w->appId), {}, {}, {}});
        seen.insert(id);
    }
    QCollator c;
    c.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(rows.begin(), rows.end(), [&](const auto &a, const auto &b) { return c.compare(a.name, b.name) < 0; });
    m_list->setGroups({{QString(), std::move(rows)}});
}

QList<Page::Action> SmallView::actions() const
{
    return {{tr("&End task"), m_list->chosen() != 0, [this] { const_cast<SmallView *>(this)->endTask(); }}};
}

void SmallView::endTask()
{
    for (Toplevel *w : Toplevels::instance()->windows()) {
        const App *app = Apps::instance()->byAppId(w->appId);
        if ((qHash(app ? app->id : w->appId) | 1) == m_list->chosen())
            w->close();
    }
}

void SmallView::resizeEvent(QResizeEvent *) { m_list->setGeometry(rect()); }
