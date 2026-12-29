// SPDX-License-Identifier: GPL-2.0-or-later
#include "ontop.h"
#include "common/labwcrule.h"

#include <QGuiApplication>

void OnTop::set(bool on)
{
    // Dialogs that open from now on have this name. Otherwise, they would open behind a window that is on top.
    QGuiApplication::setDesktopFileName(on ? QStringLiteral("labw10-taskmgr-on-top") : QStringLiteral("labw10-taskmgr"));
    runLabwcRule(on ? QStringLiteral("labw10-message-on-top") : QStringLiteral("labw10-message-not-on-top"));
}
