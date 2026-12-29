// SPDX-License-Identifier: GPL-2.0-or-later
// A time of the day below its title. A click opens columns to choose it from, in steps of a quarter of an hour.
#pragma once
#include <QPointer>
#include <QTime>
#include <QWidget>

class TimeBox : public QWidget
{
    Q_OBJECT
public:
    explicit TimeBox(const QString &title, QWidget *parent = nullptr);
    void setTime(QTime time);
    QTime time() const { return m_time; }
    QRect box() const; // without the title
    QSize sizeHint() const override { return {width_, box().bottom() + 1}; }

    static bool half(); // whether the clock counts to twelve, as set for the taskbar
    static QString text(QTime time, int column); // hour, minute, AM or PM

Q_SIGNALS:
    void chosen(QTime time); // by the user

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

private:
    static constexpr int width_ = 242;
    void drop();
    QString m_title;
    QTime m_time;
    bool m_down = false;
    QPointer<QWidget> m_list;
};
