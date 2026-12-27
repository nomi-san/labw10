// SPDX-License-Identifier: GPL-2.0-or-later
// "Which files do you want to keep?" Every pair of files with the same name can be ticked on both sides.
#pragma once
#include "filejob.h"

#include <QDialog>

class PairList;
class QCheckBox;

class CompareWindow : public QDialog
{
    Q_OBJECT
public:
    CompareWindow(QList<FileJob::Conflict> &all, bool moves, QWidget *parent); // "all" gets the choices when it is accepted

protected:
    void paintEvent(QPaintEvent *) override;

private:
    PairList *m_list;
    QCheckBox *m_new, *m_old;
};
