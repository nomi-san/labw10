// SPDX-License-Identifier: GPL-2.0-or-later
// "Do you want to run this file?", with the layout of the security warning of Windows
#pragma once
#include "common/runnable.h"

#include <QDialog>

class RunQuestion : public QDialog
{
    Q_OBJECT
public:
    enum { Edit = 2 }; // the third answer, only for scripts
    explicit RunQuestion(const Runnable &what);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    int row(int y, const QString &label, const QString &text); // returns where the next one begins
    int m_line = 0;
};
