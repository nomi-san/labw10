// SPDX-License-Identifier: GPL-2.0-or-later
// The picture of the day, for the desktop and the lock screen. labw10-spotlight fetches it, and only if someone chose it.
#pragma once
#include <QDate>
#include <QString>

namespace Spotlight {

struct Picture {
    QString file, title, by, link; // no file: none was fetched so far
    QDate day;
};

QString source();                       // bing or wikimedia, from the settings file
Picture picture(const QString &source);
void remember(const QString &source, const Picture &picture);
QString folder();
bool wanted();                          // for the desktop or for the lock screen

} // namespace Spotlight
