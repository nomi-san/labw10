// SPDX-License-Identifier: GPL-2.0-or-later
// The tab "Startup": programs that start after signing in
#pragma once
#include "common/autostart.h"
#include "page.h"
#include "rowlist.h"

class StartupPage : public Page
{
    Q_OBJECT
public:
    explicit StartupPage(QWidget *parent);
    QList<Action> actions() const override;

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override { fill(); }

private:
    void makeColumns();
    void fill();
    const StartupItem *chosen() const;
    void toggle();
    void rowMenu(const QPoint &at);
    void columnMenu(const QPoint &at);
    void askFirmware();

    RowList *m_list;
    QList<StartupItem> m_items;
    QStringList m_shown;
    QString m_sort;
    double m_firmware = 0; // seconds that the firmware took, 0 if not known
    bool m_descending;
};
