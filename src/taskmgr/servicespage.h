// SPDX-License-Identifier: GPL-2.0-or-later
// The tab "Services"
#pragma once
#include "page.h"
#include "table.h"
#include "units.h"

class ServicesPage : public Page
{
    Q_OBJECT
public:
    explicit ServicesPage(QWidget *parent);
    void choose(const QString &name, bool ofUser);

Q_SIGNALS:
    void detailsWanted(int process);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;

private:
    void fill();
    void run(Units::Action action, const Unit &u);
    void rowMenu(const QPoint &at);

    Table *m_table;
    QHash<quint64, Unit> m_units;
    QHash<quint64, int> m_processes; // the main one of each
    quint64 m_wanted = 0;            // to be chosen once it is in the list
};
