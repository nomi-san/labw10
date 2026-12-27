// SPDX-License-Identifier: GPL-2.0-or-later
// "Change Icon": the icons of the theme, or a picture
#pragma once
#include <QDialog>

class QLineEdit;
class QListView;

class IconChoice : public QDialog
{
    Q_OBJECT
public:
    IconChoice(const QString &icon, QWidget *parent);
    QString icon() const; // a name in the icon theme, or a file

private:
    void show(const QString &icon);
    void browse();
    QLineEdit *m_name;
    QListView *m_list;
};
