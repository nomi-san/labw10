// SPDX-License-Identifier: GPL-2.0-or-later
#include "labwcrule.h"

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

void runLabwcRule(const QString &identifier) { new Message(identifier); }
