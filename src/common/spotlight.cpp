// SPDX-License-Identifier: GPL-2.0-or-later
#include "spotlight.h"
#include "data.h"

#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

QString Spotlight::sourceKey(Place place) { return place == Lock ? QStringLiteral("lock/source") : QStringLiteral("background/source"); }

QString Spotlight::source(Place place)
{
    const QSettings &s = Labw10::settings();
    const QVariant both = s.value(QStringLiteral("spotlight/source")); // there was only one setting once
    return s.value(sourceKey(place), both).toString().trimmed().toLower() == u"wikimedia" ? QStringLiteral("wikimedia") : QStringLiteral("bing");
}

QString Spotlight::folder() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/labw10/spotlight"); }

QStringList Spotlight::wanted()
{
    const QSettings &s = Labw10::settings();
    const auto chosen = [&s](const char *key) { return s.value(QLatin1StringView(key)).toString().trimmed().toLower() == u"spotlight"; };
    QStringList all;
    if (chosen("background/kind"))
        all << source(Desktop);
    if (chosen("lock/kind") && !all.contains(source(Lock)))
        all << source(Lock);
    return all;
}

static QSettings notes() { return QSettings(Spotlight::folder() + QStringLiteral("/info.ini"), QSettings::IniFormat); }

Spotlight::Picture Spotlight::picture(const QString &source)
{
    const QSettings s = notes();
    const auto get = [&](const char *key) { return s.value(source + u'/' + QLatin1StringView(key)).toString(); };
    const Picture p{get("file"), get("title"), get("by"), get("link"), QDate::fromString(get("day"), Qt::ISODate)};
    return QFileInfo::exists(p.file) ? p : Picture();
}

void Spotlight::remember(const QString &source, const Picture &p)
{
    QSettings s = notes();
    s.beginGroup(source);
    s.setValue(QStringLiteral("file"), p.file);
    s.setValue(QStringLiteral("title"), p.title);
    s.setValue(QStringLiteral("by"), p.by);
    s.setValue(QStringLiteral("link"), p.link);
    s.setValue(QStringLiteral("day"), p.day.toString(Qt::ISODate));
}
