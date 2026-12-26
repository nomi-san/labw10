// SPDX-License-Identifier: GPL-2.0-or-later
// A small window with a question and a list of things to tick: the columns of a table, or processors.
#pragma once
#include <QDialog>

class QListWidget;
class QPushButton;

class CheckDialog : public QDialog
{
    Q_OBJECT
public:
    // all: the text of a first line that stands for all others, and at least one of them must stay ticked then
    CheckDialog(QWidget *parent, const QString &title, const QString &question, const QString &all = {});
    void add(const QString &text, bool checked);
    QList<int> checked() const; // the numbers of the lines that were added

private:
    void changed(int line);
    QListWidget *m_list;
    QPushButton *m_ok;
    bool m_all;
};
