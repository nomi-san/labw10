// SPDX-License-Identifier: GPL-2.0-or-later
// Has the picture of the day fetched, if the desktop or the lock screen shows it.
#pragma once
#include <QDateTime>
#include <QProcess>
#include <QTimer>

class Daily : public QObject
{
    Q_OBJECT
public:
    static Daily *instance();
    void refresh(); // after a change of the settings, and now and then

Q_SIGNALS:
    void arrived();

private:
    Daily();
    QProcess m_fetch;
    QTimer m_look;
    QString m_source;
    QDateTime m_last; // when it was tried for this source
    bool m_failed = false;
};
