// SPDX-License-Identifier: GPL-2.0-or-later
#include "backdrop.h"
#include "data.h"
#include "spotlight.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QSettings>

static const QStringList fits{QStringLiteral("fill"), QStringLiteral("fit"), QStringLiteral("stretch"), QStringLiteral("tile"), QStringLiteral("center"), QStringLiteral("span")};

Backdrop::Fit Backdrop::fitNamed(const QString &name) { return Fit(qMax(0, int(fits.indexOf(name.trimmed().toLower())))); }
QString Backdrop::nameOf(Fit fit) { return fits[fit]; }

QString Backdrop::kind()
{
    static const QStringList kinds{QStringLiteral("picture"), QStringLiteral("color"), QStringLiteral("slideshow"), QStringLiteral("spotlight")};
    const QString k = Labw10::settings().value(QStringLiteral("background/kind")).toString().trimmed().toLower();
    return kinds.contains(k) ? k : kinds.first();
}

static QString installed(const QString &name)
{
    const QString file = Labw10::dataPath(name);
    return QFileInfo::exists(file) ? file : QString();
}

QString Backdrop::ownPicture() { return installed(QStringLiteral("wallpaper.jpg")); }
QString Backdrop::ownLockPicture() { return installed(QStringLiteral("lockscreen.jpg")); }

QString Backdrop::lockPicture()
{
    const QSettings &s = Labw10::settings();
    QString file;
    if (s.value(QStringLiteral("lock/kind")).toString().trimmed().toLower() == u"spotlight")
        file = Spotlight::picture(Spotlight::source(Spotlight::Lock)).file;
    if (file.isEmpty())
        file = Labw10::expanded(s.value(QStringLiteral("lock/wallpaper")).toString());
    return QFileInfo::exists(file) ? file : ownLockPicture();
}

Backdrop::Scene Backdrop::scene()
{
    const QSettings &s = Labw10::settings();
    Scene now;
    now.fit = fitNamed(s.value(QStringLiteral("background/fit")).toString());
    now.color = QColor(s.value(QStringLiteral("background/color")).toString());
    if (!now.color.isValid())
        now.color = QColor(0x00, 0x4e, 0x8c); // plain Windows blue
    if (kind() == u"color")
        return now;
    now.file = kind() == u"spotlight" ? Spotlight::picture(Spotlight::source(Spotlight::Desktop)).file : Labw10::expanded(s.value(QStringLiteral("wallpaper")).toString());
    if (now.file.isEmpty())
        now.file = ownPicture();
    return now;
}

QStringList Backdrop::patterns()
{
    QStringList p;
    for (const QByteArray &f : QImageReader::supportedImageFormats())
        p << QStringLiteral("*.") + QString::fromLatin1(f);
    return p;
}

bool Backdrop::isPicture(const QString &file) { return QImageReader(file).canRead(); }

QImage Backdrop::paint(const Scene &scene, const QSize &desk, const QRect &part, double zoom)
{
    const auto plain = [&] {
        QImage out((QSizeF(part.size()) * zoom).toSize().expandedTo({1, 1}), QImage::Format_RGB32);
        out.fill(scene.color);
        return out;
    };
    if (scene.file.isEmpty())
        return plain();
    QImageReader reader(scene.file);
    reader.setAutoTransform(true); // photos that were taken upright
    QSize size = reader.size();
    if (reader.transformation() & QImageIOHandler::TransformationRotate90)
        size.transpose();
    QImage picture;
    if (!size.isValid()) { // some kinds only tell their size after reading
        picture = reader.read();
        size = picture.size();
    }
    if (size.isEmpty())
        return plain();

    // Where the picture lies on the desk
    QSizeF want = size;
    if (scene.fit == Stretch)
        want = desk;
    else if (scene.fit == Fill || scene.fit == Span || scene.fit == Contain)
        want.scale(desk, scene.fit == Contain ? Qt::KeepAspectRatio : Qt::KeepAspectRatioByExpanding);
    const QPointF at = scene.fit == Tile ? QPointF() : QPointF((desk.width() - want.width()) / 2, (desk.height() - want.height()) / 2);

    // Reading it in the size that is needed takes much less time and memory than scaling a large photo afterwards. But one with 16 bits
    // for each colour would be read as a whole all the same, and then scaled with all these bits, which no screen shows.
    const QSize small = (want * zoom).toSize().expandedTo({1, 1});
    if (picture.isNull()) {
        const bool deep = QImage::toPixelFormat(reader.imageFormat()).redSize() > 8;
        if (!deep && small.width() < size.width() && small.height() < size.height())
            reader.setScaledSize(reader.transformation() & QImageIOHandler::TransformationRotate90 ? small.transposed() : small);
        picture = reader.read();
    }
    if (picture.isNull())
        return plain();
    picture.convertTo(picture.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32); // in the same memory
    if (picture.size() != small)
        picture = picture.scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    QImage out = plain(); // not before the large picture is gone
    QPainter p(&out);
    const QPoint corner = ((at - QPointF(part.topLeft())) * zoom).toPoint();
    if (scene.fit == Tile) {
        QBrush tiles;
        tiles.setTextureImage(picture);
        p.setBrushOrigin(corner);
        p.fillRect(out.rect(), tiles);
    } else {
        p.drawImage(corner, picture);
    }
    return out;
}
