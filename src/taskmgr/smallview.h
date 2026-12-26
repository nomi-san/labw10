// SPDX-License-Identifier: GPL-2.0-or-later
// The small view: only the open programs.
#pragma once
#include "page.h"

class RowList;

class SmallView : public Page
{
    Q_OBJECT
public:
    explicit SmallView(QWidget *parent);
    QList<Action> actions() const override;

protected:
    void resizeEvent(QResizeEvent *) override;

private:
    void fill();
    void endTask();
    RowList *m_list;
};
