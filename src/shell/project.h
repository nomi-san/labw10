// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>

// The panel "Project" (Win+P): how to use a projector or another monitor next to the screen of the computer. It is only for real
// screens. Virtual displays do not count here, and stay as they are.
class ProjectPanel : public QWidget
{
    Q_OBJECT
public:
    ProjectPanel();
    QSize sizeHint() const override { return {360, 4000}; } // as tall as the screen allows
    void reset(); // before it opens
    void next(); // when Win+P is pressed once more

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

private:
    enum Choice { Own, Duplicate, Extend, Second };
    void refresh();
    int count() const { return m_second.isEmpty() ? 1 : 4; }
    bool isOffered(int i) const;
    int rowAt(const QPoint &p) const;
    void choose(int i);
    QString m_own, m_second; // names of screens
    int m_now = -1, m_at = -1, m_pressed = -1; // how it is, what a press on Enter chooses, and where the button went down
    QPoint m_mouse{-1, -1};
};
