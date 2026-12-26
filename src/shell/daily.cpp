// SPDX-License-Identifier: GPL-2.0-or-later
#include "daily.h"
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
    connect(Network::instance(), &Network::changed, this, [this] { if (m_failed) refresh(); }); // perhaps online now
    m_fetch.setProcessChannelMode(QProcess::ForwardedChannels);
    connect(&m_fetch, &QProcess::finished, this, [this](int code) {
        m_failed = code == 1; // 2: there is no new picture yet
        if (!code)
            Q_EMIT arrived();
        refresh(); // the source may have changed in the meantime
    });
    connect(&m_fetch, &QProcess::errorOccurred, this, [this] { m_failed = true; });
}

void Daily::refresh()
{
    if (!Spotlight::wanted())
        return m_look.stop();
    if (!m_look.isActive())
        m_look.start();
    const QString source = Spotlight::source();
    const QDateTime now = QDateTime::currentDateTime();
    if (m_fetch.state() != QProcess::NotRunning || Spotlight::picture(source).day == now.date())
        return;
    if (source == m_source && m_last.isValid() && m_last.secsTo(now) < (m_failed ? 60 : 3 * 3600))
        return;
    m_source = source;
    m_last = now;
    double width = 0;
    for (const QScreen *s : QGuiApplication::screens())
        width = qMax(width, s->size().width() * s->devicePixelRatio());
    m_fetch.start(QStringLiteral("labw10-spotlight"), {source, QString::number(qRound(width))});
}
