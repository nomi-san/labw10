// SPDX-License-Identifier: GPL-2.0-or-later
// Tells when nobody has touched the computer for a while. labwc counts, and it does not while a program shows a video.
#pragma once
#include <QObject>

struct ext_idle_notification_v1;

class Idle : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    ~Idle() override { setTime(0); }
    void setTime(qint64 ms); // begins to count now. 0 ends it, and then ended() does not come any more.
    bool isIdle() const { return m_idle; }

    static void lightScreens(bool on); // dark screens keep their windows
    static bool isVirtualComputer(); // the real one takes care of its screen

Q_SIGNALS:
    void began();
    void ended(); // somebody is back

private:
    ext_idle_notification_v1 *m_watch = nullptr;
    bool m_idle = false;
};
