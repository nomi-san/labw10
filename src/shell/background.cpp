// SPDX-License-Identifier: GPL-2.0-or-later
#include "background.h"
#include "common/battery.h"
#include "common/data.h"
#include "daily.h"

#include <QCoreApplication>
#include <QDirIterator>
#include <QRandomGenerator>
#include <QSettings>
#include <QThreadPool>

Background *Background::instance()
{
    static auto *b = new Background;
    return b;
}

Background::Background() : QObject(qApp)
{
    connect(&m_turn, &QTimer::timeout, this, [this] {
        const Battery *b = Battery::instance();
        if (!b->onBattery() || (!b->saving() && Labw10::settings().value(QStringLiteral("background/onBattery")).toBool()))
            next();
    });
    connect(Daily::instance(), &Daily::arrived, this, &Background::refresh);
    refresh();
}

void Background::show(const Backdrop::Scene &scene)
{
    const bool fresh = std::exchange(m_scene, scene) != scene, wanted = Labw10::settings().value(QStringLiteral("accentAuto")).toBool();
    if (fresh)
        Q_EMIT changed();
    if ((std::exchange(m_auto, wanted) == wanted && !fresh) || !wanted)
        return;
    QThreadPool::globalInstance()->start([scene] {
        const QSize size(192, 108);
        const QColor c = scene.file.isEmpty() ? scene.color : Labw10::accentFor(Backdrop::paint({scene.file, Backdrop::Fill, scene.color}, size, QRect({}, size)));
        QMetaObject::invokeMethod(qApp, [c] {
            Labw10::settings().setValue(QStringLiteral("accent"), c.name()); // the shell notices the change like any other
            Labw10::settings().sync();
        });
    });
}

void Background::refresh()
{
    const QSettings &s = Labw10::settings();
    Backdrop::Scene now = Backdrop::scene();
    if (Backdrop::kind() != u"slideshow") {
        m_turn.stop();
        m_folder.clear();
        return show(now);
    }
    const QString folder = Labw10::expanded(s.value(QStringLiteral("background/folder")).toString());
    const double minutes = qBound(0.05, s.value(QStringLiteral("background/minutes"), 30).toDouble(), 24 * 60.0);
    m_shuffle = s.value(QStringLiteral("background/shuffle")).toBool();
    if (std::exchange(m_minutes, minutes) != minutes || !m_turn.isActive())
        m_turn.start(int(minutes * 60000));
    if (std::exchange(m_folder, folder) != folder) {
        next();
    } else { // the picture stays, only its place or the colour is new
        now.file = m_scene.file;
        show(now);
    }
}

void Background::next()
{
    // The folder is read each time, so new pictures take part and no list has to be kept.
    QStringList all;
    for (QDirIterator i(m_folder, Backdrop::patterns(), QDir::Files | QDir::Readable, QDirIterator::Subdirectories); !m_folder.isEmpty() && i.hasNext() && all.size() < 20000;)
        all << i.next();
    Backdrop::Scene now = Backdrop::scene();
    now.file.clear();
    if (m_shuffle && all.size() > 1)
        all.removeOne(m_scene.file);
    else
        all.sort(Qt::CaseInsensitive);
    qsizetype at = m_shuffle ? QRandomGenerator::global()->bounded(qMax(qsizetype(1), all.size())) : all.indexOf(m_scene.file) + 1;
    for (qsizetype n = 0; n < qMin(all.size(), qsizetype(20)); ++n, ++at) // passes over broken files
        if (Backdrop::isPicture(all[at % all.size()])) {
            now.file = all[at % all.size()];
            break;
        }
    show(now);
}
