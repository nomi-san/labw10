// SPDX-License-Identifier: GPL-2.0-or-later
// The tab "Processes"
#pragma once
#include "page.h"
#include "programs.h"
#include "rowlist.h"

class ProcessPage : public Page
{
    Q_OBJECT
public:
    explicit ProcessPage(QWidget *parent);
    QList<Action> actions() const override;
    void fillViewMenu(QMenu *menu) override;

Q_SIGNALS:
    void detailsWanted(int pid);

protected:
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override { fill(); }

private:
    struct Figures { // of a process or a whole program
        double cpu = 0;
        quint64 memory = 0;
    };
    struct Chosen {
        const Program *program = nullptr;
        int pid = 0;              // one process of it
        Toplevel *window = nullptr; // or one window
    };

    void fill();
    void makeColumns();
    void sortBy(int column);
    void endTask();
    void rowMenu(quint64 id, const QPoint &at);
    void columnMenu(const QPoint &at);
    QMenu *valuesMenu(QMenu *parent);
    Chosen chosen() const;
    Figures figuresOf(const Process &p) const { return {p.cpu, p.memory}; }
    QStringList texts(const Figures &f, const Program *g, const Process *p, QList<int> *heat) const;
    int compare(const RowList::Row &a, const RowList::Row &b) const;

    RowList *m_list;
    std::vector<Program> m_programs;
    QHash<quint64, Figures> m_figures;
    QStringList m_shown; // ids of the columns
    QString m_sort;
    bool m_descending, m_groups, m_memoryInPercent;
};
