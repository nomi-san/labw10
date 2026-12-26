// SPDX-License-Identifier: GPL-2.0-or-later
// The tab "Details": every process by itself
#pragma once
#include "page.h"
#include "table.h"

struct Process;

class DetailsPage : public Page
{
    Q_OBJECT
public:
    explicit DetailsPage(QWidget *parent);
    QList<Action> actions() const override;
    void choose(const QList<int> &processes);

Q_SIGNALS:
    void servicesWanted(const QString &unit, bool ofUser);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override { fill(); }

private:
    void makeColumns();
    void fill();
    QList<int> chosen() const; // the kernel is not among them
    void end(bool tree);
    void rowMenu(const QPoint &at);
    void columnMenu(const QString &id, const QPoint &at);
    void selectColumns();
    void setShown(const QStringList &ids);

    Table *m_table;
    QStringList m_shown;
    bool m_graphics = false;
};
