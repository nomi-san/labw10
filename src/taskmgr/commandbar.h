// SPDX-License-Identifier: GPL-2.0-or-later
// The bottom of the window: "More details" on the left, the buttons of the page on the right.
#pragma once
#include "page.h"

class QPushButton;
class MoreButton;

class CommandBar : public QWidget
{
    Q_OBJECT
public:
    static constexpr int high = 48;
    explicit CommandBar(QWidget *parent);
    void setLarge(bool large);
    void setActions(const QList<Page::Action> &actions);

Q_SIGNALS:
    void moreClicked();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override { layOut(); }

private:
    void layOut();
    MoreButton *m_more;
    QList<Page::Action> m_actions;
    QList<QPushButton *> m_buttons;
};
