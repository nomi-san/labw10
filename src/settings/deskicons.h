// SPDX-License-Identifier: GPL-2.0-or-later
// "Desktop Icon Settings", which is still a window in the old style in Windows 10: which icons of its own the desktop has
#pragma once
#include <QDialog>

class QCheckBox;
class QPushButton;

class DesktopIconSettings : public QDialog
{
    Q_OBJECT
public:
    explicit DesktopIconSettings(QWidget *parent);
    void accept() override;

private:
    void apply();
    QList<QCheckBox *> m_boxes;
    QPushButton *m_apply;
};
