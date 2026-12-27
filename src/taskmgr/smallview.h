// SPDX-License-Identifier: GPL-2.0-or-later
// The small view: only the open programs.
#pragma once
#include "page.h"
#include "programs.h"

class RowList;

class SmallView : public Page
{
    Q_OBJECT
public:
    explicit SmallView(QWidget *parent);
    QList<Action> actions() const override;
    // Entries for the right-click menu that belong to no program. Without a menu bar, this is their only place.
    void setCommonActions(const QList<QAction *> &actions) { m_common = actions; }

Q_SIGNALS:
    void detailsWanted(int pid);

protected:
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override { fill(); }

private:
    void fill();
    void endTask();
    void rowMenu(quint64 id, const QPoint &at);
    RowList *m_list;
    std::vector<Program> m_programs;
    QList<QAction *> m_common;
};
