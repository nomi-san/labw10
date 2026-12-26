// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QScrollArea>

// A scroll area with the thin overlay bar of Windows 10. It is 3 px wide in the start menu and 2 px in apps.
class ThinScroll : public QScrollArea
{
    Q_OBJECT
public:
    explicit ThinScroll(QWidget *content, QWidget *parent = nullptr, int barWidth = 3);

protected:
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void moveBar();
    QWidget *m_bar;
    int m_grab = -1, m_barWidth;
};
