// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QAnimationDriver>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <QWindow>

// Moves the animations of a program in step with the screen. Qt's own timer makes about 60 steps per second. On a screen that
// shows 90 pictures per second, some of them then come twice and others once, and that looks uneven.
class Frames : public QAnimationDriver
{
    Q_OBJECT
public:
    static void install(QCoreApplication *app);
    // For an animation that starts while a window is drawn: the first step comes when the screen has taken that picture.
    static void after(QWindow *window);

    void advance() override;
    qint64 elapsed() const override { return qRound64(m_time); }

protected:
    void start() override;
    void stop() override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    using QAnimationDriver::QAnimationDriver;
    void draw();
    void follow();

    QPointer<QWindow> m_first;  // see after()
    QPointer<QWindow> m_drawn;  // the last one
    QPointer<QWindow> m_window; // the compositor will say when it wants the next picture of this one
    QTimer m_timer;
    QElapsedTimer m_since;
    double m_time = 0;            // for the animations
    double m_frame = 1000 / 60.0; // how long the screen shows a picture, in ms
};
