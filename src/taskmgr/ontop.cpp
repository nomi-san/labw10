// SPDX-License-Identifier: GPL-2.0-or-later
#include "ontop.h"

#include <QGuiApplication>
#include <QRasterWindow>

// It is minimized from the start. So labwc runs the rule, but never shows it and does not give it the focus.
class Message : public QRasterWindow
{
public:
    explicit Message(const QString &name)
    {
        const QString own = QGuiApplication::desktopFileName();
        QGuiApplication::setDesktopFileName(name);
        setFlag(Qt::FramelessWindowHint);
        resize(1, 1);
        showMinimized(); // passes the name on
        QGuiApplication::setDesktopFileName(own);
    }

protected:
    void paintEvent(QPaintEvent *) override { deleteLater(); } // For labwc, it opens with this first picture. Then its work is done.
};

void OnTop::set(bool on)
{
    // Dialogs that open from now on have this name. Otherwise, they would open behind a window that is on top.
    QGuiApplication::setDesktopFileName(on ? QStringLiteral("labw10-taskmgr-on-top") : QStringLiteral("labw10-taskmgr"));
    new Message(on ? QStringLiteral("labw10-message-on-top") : QStringLiteral("labw10-message-not-on-top"));
}
