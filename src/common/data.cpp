// SPDX-License-Identifier: GPL-2.0-only
#include "data.h"

#include <QDir>
#include <QFile>
#include <QIcon>
#include <QPainter>
#include <QPixmapCache>
#include <QSettings>
#include <QStandardPaths>

namespace Labw10 {

QString dataPath(const QString &name)
{
    static const QString root = qEnvironmentVariable("LABW10_DATA", QStringLiteral(LABW10_DATA_DIR));
    return name.isEmpty() ? root : root + u'/' + name;
}

QSettings &settings()
{
    static QSettings s(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                           + QStringLiteral("/labw10/labw10.conf"),
                       QSettings::IniFormat);
    return s;
}

QColor accent()
{
    const QColor c(settings().value(QStringLiteral("accent")).toString());
    return c.isValid() ? c : QColor(0x00, 0x78, 0xd7);
}

QFont uiFont(qreal points, int weight)
{
    // Selawik's light and semilight weights are separate families
    const QString family = weight < 350 ? QStringLiteral("Selawik Light")
        : weight < QFont::Normal        ? QStringLiteral("Selawik Semilight")
                                        : QStringLiteral("Selawik");
    QFont f;
    f.setFamilies({family, QStringLiteral("Open Sans"), QStringLiteral("Noto Sans")});
    f.setPointSizeF(points);
    if (weight >= QFont::Normal)
        f.setWeight(QFont::Weight(weight));
    return f;
}

// Without the Windows symbols, similar ones from the icon theme are used.
static QImage standIn(const QString &name, int size)
{
    static const QHash<QString, QString> names = {
        {QStringLiteral("menu"), QStringLiteral("application-menu")}, {QStringLiteral("search"), QStringLiteral("search")},
        {QStringLiteral("settings"), QStringLiteral("configure")}, {QStringLiteral("power"), QStringLiteral("system-shutdown")},
        {QStringLiteral("user"), QStringLiteral("user")}, {QStringLiteral("download"), QStringLiteral("download")},
        {QStringLiteral("explorer"), QStringLiteral("folder-symbolic")}, {QStringLiteral("chevron-up"), QStringLiteral("arrow-up")},
        {QStringLiteral("chevron-down"), QStringLiteral("arrow-down")}, {QStringLiteral("chevron-left"), QStringLiteral("arrow-left")},
        {QStringLiteral("chevron-right"), QStringLiteral("arrow-right")}, {QStringLiteral("close"), QStringLiteral("window-close-symbolic")},
        {QStringLiteral("cancel"), QStringLiteral("window-close-symbolic")}, {QStringLiteral("check"), QStringLiteral("checkmark")},
        {QStringLiteral("pin"), QStringLiteral("window-pin")}, {QStringLiteral("unpin"), QStringLiteral("window-unpin")},
        {QStringLiteral("lock"), QStringLiteral("system-lock-screen")}, {QStringLiteral("signout"), QStringLiteral("system-log-out")},
        {QStringLiteral("sleep"), QStringLiteral("system-suspend")}, {QStringLiteral("restart"), QStringLiteral("system-reboot")},
        {QStringLiteral("run"), QStringLiteral("window-new")}, {QStringLiteral("speaker"), QStringLiteral("audio-speakers-symbolic")},
        {QStringLiteral("volume-mute"), QStringLiteral("audio-volume-muted")}, {QStringLiteral("volume-0"), QStringLiteral("audio-volume-low")},
        {QStringLiteral("volume-1"), QStringLiteral("audio-volume-low")}, {QStringLiteral("volume-2"), QStringLiteral("audio-volume-medium")},
        {QStringLiteral("volume-3"), QStringLiteral("audio-volume-high")}, {QStringLiteral("wifi-4"), QStringLiteral("network-wireless-signal-excellent")},
    };
    QString icon = names.value(name);
    if (name.startsWith(u"battery-")) // battery-7 and battery-charging-7 to battery-070 and battery-070-charging
        icon = QStringLiteral("battery-%1%2").arg(name.section(u'-', -1).toInt() * 10, 3, 10, QLatin1Char('0')).arg(name.contains(u"charging") ? QStringLiteral("-charging") : QString());
    return QIcon::fromTheme(icon).pixmap(QSize(size, size), 1.0).toImage();
}

QPixmap symbol(const QString &name, int size, const QColor &color, qreal dpr)
{
    const QString key = QStringLiteral("labw10sym/%1/%2/%3/%4").arg(name).arg(size).arg(color.rgba(), 0, 16).arg(dpr);
    QPixmap pm;
    if (QPixmapCache::find(key, &pm))
        return pm;

    // the nearest stored size that is large enough
    const int want = qRound(size * dpr);
    QImage mask;
    for (int s : {10, 12, 16, 20, 24, 32, 40, 48}) {
        if (s >= want || s == 48) {
            mask.load(dataPath(QStringLiteral("glyphs/%1-%2.png").arg(name).arg(s)));
            break;
        }
    }
    if (mask.isNull())
        mask = standIn(name, want);
    if (mask.isNull())
        return {};
    if (mask.width() != want)
        mask = mask.scaled(want, want, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    mask = mask.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter p(&mask);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(mask.rect(), color);
    p.end();
    pm = QPixmap::fromImage(mask);
    pm.setDevicePixelRatio(dpr);
    QPixmapCache::insert(key, pm);
    return pm;
}

} // namespace Labw10
