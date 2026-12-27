// SPDX-License-Identifier: GPL-2.0-or-later
#include "smallview.h"
#include "ask.h"
#include "common/filemanager.h"
#include "common/toplevels.h"
#include "ending.h"
#include "rowlist.h"

#include <QCollator>
#include <QCoreApplication>
#include <QFile>
#include <QMenu>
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
    connect(Processes::instance(), &Processes::changed, this, [this] { if (isSeen()) fill(); });
    connect(m_list, &RowList::activated, this, [this] {
        for (const Program &g : m_programs)
            if (g.id() == m_list->chosen() && !g.windows.isEmpty()) {
                g.windows.first()->activate();
                Q_EMIT switched();
            }
    });
    connect(m_list, &RowList::menuWanted, this, &SmallView::rowMenu);
    fill();
}

void SmallView::fill()
{
    std::vector<RowList::Row> rows;
    m_programs = Programs::all();
    for (const Program &g : m_programs) {
        if (g.kind != Program::Application || g.processes.contains(int(QCoreApplication::applicationPid())))
            continue;
        RowList::Row r;
        r.id = g.id();
        r.name = g.name;
        r.icon = g.icon;
        rows.push_back(std::move(r));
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
    for (const Program &g : m_programs)
        if (g.id() == m_list->chosen())
            return Ending::end(window(), g.processes, g.name, false);
}

void SmallView::rowMenu(quint64 id, const QPoint &at)
{
    for (const Program &g : m_programs) {
        if (g.id() != id || g.windows.isEmpty())
            continue;
        const Process main = Processes::instance()->all().value(g.processes.value(0));
        const QString file = main.file;
        QMenu m(this);
        m.setDefaultAction(m.addAction(tr("Switch &to"), this, [this, w = g.windows.first()] { w->activate(); Q_EMIT switched(); }));
        m.addAction(tr("&End task"), this, &SmallView::endTask);
        m.addSeparator();
        m.addActions(m_common);
        m.addSeparator();
        m.addAction(tr("&Go to details"), this, [this, pid = main.pid] { Q_EMIT detailsWanted(pid); })->setEnabled(main.pid);
        m.addAction(tr("&Open file location"), this, [file] { FileManager::show({QFile::encodeName(file)}); })->setEnabled(!file.isEmpty());
        m.addAction(tr("&Search online"), this, [n = main.name] { Ask::online(n + QStringLiteral(" linux process")); })->setEnabled(main.pid);
        m.addAction(tr("Propert&ies"), this, [file] { FileManager::properties({QFile::encodeName(file)}); })->setEnabled(!file.isEmpty());
        m.exec(at);
        return;
    }
}

void SmallView::resizeEvent(QResizeEvent *) { m_list->setGeometry(rect()); }
