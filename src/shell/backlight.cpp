// SPDX-License-Identifier: GPL-2.0-or-later
#include "backlight.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>

Backlight *Backlight::instance()
{
    static auto *b = new Backlight;
    return b;
}

static QByteArray contents(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
}

Backlight::Backlight()
{
    // LABW10_BACKLIGHT is for tests on computers without one
    const QDir all(qEnvironmentVariable("LABW10_BACKLIGHT", QStringLiteral("/sys/class/backlight")));
    int best = 4;
    for (const QString &name : all.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        // Some laptops offer several. The firmware's is the most reliable one, and the raw one of the graphics card the least.
        const QByteArray type = contents(all.filePath(name) + QStringLiteral("/type"));
        const int rank = type == "firmware" ? 0 : type == "platform" ? 1 : type == "raw" ? 2 : 3;
        if (rank < best) {
            best = rank;
            m_name = name;
            m_folder = all.filePath(name);
        }
    }
    m_max = m_folder.isEmpty() ? 0 : read("max_brightness");
    m_now = m_max > 0 ? read("brightness") : 0;
}

int Backlight::read(const char *file) const { return contents(m_folder + u'/' + QLatin1StringView(file)).toInt(); }

void Backlight::refresh()
{
    if (available() && std::exchange(m_now, read("brightness")) != m_now)
        Q_EMIT changed();
}

void Backlight::setPercent(int percent)
{
    if (!available())
        return;
    const int value = qMax(1, qRound(m_max * qBound(1, percent, 100) / 100.0));
    if (value == m_now)
        return;
    m_now = value;
    Q_EMIT changed();
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1/session/auto"),
                                                    QStringLiteral("org.freedesktop.login1.Session"), QStringLiteral("SetBrightness"));
    m << QStringLiteral("backlight") << m_name << uint(value);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        if (w->isError()) {
            qWarning("Brightness: %s", qPrintable(w->error().message()));
            refresh();
        }
    });
}
