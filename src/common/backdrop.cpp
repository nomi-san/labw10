// SPDX-License-Identifier: GPL-2.0-or-later
#include "backdrop.h"
#include "data.h"
#include "spotlight.h"
#include "thumbs.h"

#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>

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

static QImage paintBright(const Backdrop::Scene &scene, const QSize &desk, const QRect &part, double zoom, const QImage &copy)
{
    using namespace Backdrop;
    const auto plain = [&] {
        QImage out((QSizeF(part.size()) * zoom).toSize().expandedTo({1, 1}), QImage::Format_RGB32);
        out.fill(scene.color);
        return out;
    };
    if (!QFileInfo(scene.file).isFile())
        return plain();
    QImageReader reader(scene.file);
    reader.setAutoTransform(true); // photos that were taken upright
    QSize size = reader.size();
    if (reader.transformation() & QImageIOHandler::TransformationRotate90)
        size.transpose();
    QImage picture = copy;
    if (!size.isValid() && !copy.isNull())
        size = {copy.text(Thumbs::widthKey).toInt(), copy.text(Thumbs::heightKey).toInt()};
    else if (!size.isValid()) { // some kinds only tell their size after reading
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

    const QSize small = (want * zoom).toSize().expandedTo({1, 1});
    if (picture.isNull())
        picture = Thumbs::readIn(small, reader);
    if (picture.isNull())
        return plain();
    picture.convertTo(picture.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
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

QImage Backdrop::paint(const Scene &scene, const QSize &desk, const QRect &part, double zoom, const QImage &copy)
{
    QImage out = paintBright(scene, desk, part, zoom, copy);
    if (scene.dark > 0)
        QPainter(&out).fillRect(out.rect(), QColor(0, 0, 0, qRound(255 * scene.dark)));
    return out;
}

// The beginning of a bitmap file (.bmp) with 32 bits per pixel
static QByteArray headerFor(const QSize &size)
{
    const quint32 bytes = size.width() * size.height() * 4, before = 54;
    QByteArray h;
    QDataStream s(&h, QIODevice::WriteOnly);
    s.setByteOrder(QDataStream::LittleEndian);
    s.writeRawData("BM", 2);
    s << before + bytes << 0 << before << 40 << size.width() << -size.height() // below zero: the top line is the first one
      << quint16(1) << quint16(32) << 0 << bytes << 0 << 0 << 0 << 0;
    return h;
}

// The file has the pixels as they are, because it takes ten times longer to open a packed one. Behind them stands what they were made of.
QImage Backdrop::paintKept(const Scene &scene, const QSize &desk, const QRect &part, const QString &keep)
{
    const QFileInfo from(scene.file);
    if (keep.isEmpty() || !from.isFile())
        return paint(scene, desk, part);
    QByteArray source;
    QDataStream(&source, QIODevice::WriteOnly) << 1 << scene.file << from.lastModified().toMSecsSinceEpoch() << from.size() << int(scene.fit) << scene.color << scene.dark << desk << part;
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/labw10"), name = folder + QStringLiteral("/background-") + keep;
    QImage picture(part.size(), QImage::Format_RGB32);
    const qint64 bytes = picture.sizeInBytes();
    const QByteArray header = headerFor(picture.size());
    if (QFile f(name); bytes && f.open(QIODevice::ReadOnly | QIODevice::Unbuffered) && f.size() == header.size() + bytes + source.size() && f.read(header.size()) == header
        && f.read(reinterpret_cast<char *>(picture.bits()), bytes) == bytes && f.readAll() == source)
        return picture;

    picture = paint(scene, desk, part);
    QThreadPool::globalInstance()->start([picture, header, source, folder, name] { // nobody has to wait for the disk
        QDir().mkpath(folder);
        QSaveFile f(name);
        if (f.open(QIODevice::WriteOnly) && f.setPermissions(QFile::ReadOwner | QFile::WriteOwner) && f.write(header) == header.size()
            && f.write(reinterpret_cast<const char *>(picture.constBits()), picture.sizeInBytes()) == picture.sizeInBytes() && f.write(source) == source.size())
            f.commit();
    });
    return picture;
}
