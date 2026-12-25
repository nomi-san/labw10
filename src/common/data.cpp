// SPDX-License-Identifier: GPL-2.0-only
#include "data.h"

#include <QDir>
#include <QFile>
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
