// SPDX-License-Identifier: GPL-2.0-or-later
#include "daily.h"
#include "common/battery.h"
#include "common/clockwatch.h"
#include "common/spotlight.h"
#include "network.h"

#include <QGuiApplication>
#include <QScreen>

Daily *Daily::instance()
{
    static auto *d = new Daily;
    return d;
}

Daily::Daily() : QObject(qApp)
{
    m_look.setInterval(30 * 60000);
    connect(&m_look, &QTimer::timeout, this, &Daily::refresh);
    connect(Network::instance(), &Network::changed, this, [this] { // perhaps online now
        if (std::any_of(m_tries.cbegin(), m_tries.cend(), [](const Try &t) { return t.failed; }))
            refresh();
    });
    connect(ClockWatch::instance(), &ClockWatch::set, this, &Daily::refresh); // it may be another day
    m_fetch.setProcessChannelMode(QProcess::ForwardedChannels);
    connect(&m_fetch, &QProcess::finished, this, [this](int code) {
        m_tries[m_source].failed = code == 1; // 2: there is no new picture yet
        if (!code)
            Q_EMIT arrived();
        refresh(); // the desktop and the lock screen may have different sources
    });
    connect(&m_fetch, &QProcess::errorOccurred, this, [this] { m_tries[m_source].failed = true; });
}

void Daily::refresh()
{
    const QStringList wanted = Spotlight::wanted();
    if (wanted.isEmpty())
        return m_look.stop();
    if (!m_look.isActive())
        m_look.start();
    if (m_fetch.state() != QProcess::NotRunning)
        return;
    const QDateTime now = QDateTime::currentDateTime();
    const auto due = std::find_if(wanted.begin(), wanted.end(), [&](const QString &source) {
        if (Battery::instance()->saving() && !Spotlight::picture(source).file.isEmpty()) // battery saver, and there is one to look at
            return false;
        const Try last = m_tries.value(source);
        const bool again = !last.at.isValid() || last.at > now /* the clock was set back */ || last.at.secsTo(now) >= (last.failed ? 60 : 3 * 3600);
        return again && Spotlight::picture(source).day != now.date();
    });
    if (due == wanted.end())
        return;
    m_source = *due;
    m_tries[m_source] = {now};
    double width = 0;
    for (const QScreen *s : QGuiApplication::screens())
        width = qMax(width, s->size().width() * s->devicePixelRatio());
    m_fetch.start(QStringLiteral("labw10-spotlight"), {m_source, QString::number(qRound(width))});
}
