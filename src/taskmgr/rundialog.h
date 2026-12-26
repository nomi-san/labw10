// SPDX-License-Identifier: GPL-2.0-or-later
// The window that starts a program by its name: "Create new task" of Task Manager, and "Run", which Super+R opens.
#pragma once
#include <QDialog>

class QCheckBox;
class QComboBox;

class RunDialog : public QDialog
{
    Q_OBJECT
public:
    // Without a parent it is the window "Run".
    explicit RunDialog(QWidget *parent = nullptr);
    void accept() override;

protected:
    void paintEvent(QPaintEvent *) override;

private:
    void browse();
    QComboBox *m_open;
    QCheckBox *m_asRoot;
};
