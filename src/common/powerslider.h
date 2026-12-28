// SPDX-License-Identifier: GPL-2.0-or-later
// The slider with the power modes, in the popup of the battery and in Settings > Power & sleep
#pragma once
#include <QAbstractSlider>
#include <QWheelEvent>

class PowerSlider : public QAbstractSlider
{
    Q_OBJECT
public:
    explicit PowerSlider(bool dark, QWidget *parent = nullptr);
    static bool isUseful(); // this computer has power modes
    void refresh();
    QSize sizeHint() const override { return {336, 89}; }

protected:
    virtual void write(QPainter &p, const QPointF &corner, const QString &text) const; // one line
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void wheelEvent(QWheelEvent *e) override { e->ignore(); } // the page scrolls instead
    void leaveEvent(QEvent *) override { update(); }

private:
    void follow(double x);
    void choose();
    QString title() const;
    const bool m_dark;
};
