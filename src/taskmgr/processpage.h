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
        double disk = 0, network = 0, graphics = 0;
        QString engine;
        bool all = true; // false: the disk and graphics use of this one is not known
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
    Figures figuresOf(const Process &p) const;
    QStringList texts(const Figures &f, const Program *g, const Process *p, QList<int> *heat) const;
    int compare(const RowList::Row &a, const RowList::Row &b) const;

    RowList *m_list;
    std::vector<Program> m_programs;
    QHash<quint64, Figures> m_figures;
    QStringList m_shown, m_visible; // ids of the columns. Not visible: those without any numbers on this computer
    Figures m_total;
    QString m_sort;
    bool m_descending, m_groups;
    QSet<QString> m_inPercent; // columns that show a share instead of a value
    bool m_graphics = false;   // the driver tells what programs use
};
