// SPDX-License-Identifier: GPL-2.0-or-later
// The small meter in the tray that shows how busy the processor is, while Task Manager is open
#pragma once
#include <QMenu>
#include <QSystemTrayIcon>

class TrayMeter : public QSystemTrayIcon
{
    Q_OBJECT
public:
    TrayMeter(QAction *onTop, QObject *parent);

Q_SIGNALS:
    void restoreWanted();
    void closeWanted();

private:
    void refresh();
    QMenu m_menu;
    int m_level = -1;
};
