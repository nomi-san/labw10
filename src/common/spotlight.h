// SPDX-License-Identifier: GPL-2.0-or-later
// The picture of the day, for the desktop and the lock screen. labw10-spotlight fetches it, and only if someone chose it.
#pragma once
#include <QDate>
#include <QStringList>

namespace Spotlight {

struct Picture {
    QString file, title, by, link; // no file: none was fetched so far
    QDate day;
};

enum Place { Desktop, Lock };            // each gets its picture from a source of its own
QString sourceKey(Place place);          // in the settings file
QString source(Place place);             // bing or wikimedia
Picture picture(const QString &source);
void remember(const QString &source, const Picture &picture);
QString folder();
QStringList wanted();                    // the sources in use

} // namespace Spotlight
