// SPDX-License-Identifier: GPL-2.0-or-later
#include "save.h"
#include "replace.h"
#include "turn.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>

#include <fcntl.h>
#include <unistd.h>

const QList<Save::Format> &Save::formats()
{
    static const QList<Format> all = [] {
        const auto tr = [](const char *text) { return QCoreApplication::translate("Save", text); };
        QList<Format> l{{"png", tr("PNG"), {QStringLiteral("png")}}, {"jpeg", tr("JPEG"), {QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("jpe"), QStringLiteral("jfif")}},
                        {"webp", tr("WebP"), {QStringLiteral("webp")}}, {"bmp", tr("Bitmap"), {QStringLiteral("bmp"), QStringLiteral("dib")}}};
        const QList<QByteArray> known = QImageWriter::supportedImageFormats();
        l.removeIf([&known](const Format &f) { return !known.contains(f.name); });
        return l;
    }();
    return all;
}

const Save::Format *Save::formatOf(const QString &file)
{
    const QString ending = QFileInfo(file).suffix().toLower();
    for (const Format &f : formats())
        if (f.endings.contains(ending))
            return &f;
    return nullptr;
}

bool Save::canWrite(const QByteArray &format)
{
    return std::any_of(formats().begin(), formats().end(), [&format](const Format &f) { return f.name == format; });
}

QStringList Save::filters()
{
    QStringList l;
    for (const Format &f : formats())
        l << f.title + QStringLiteral(" (*.") + f.endings.join(QStringLiteral(" *.")) + u')';
    return l;
}

int Save::write(const QImage &picture, const QByteArray &file, const QByteArray &format, const QByteArray &from)
{
    QImage i = picture;
    if ((format == "jpeg" || format == "bmp") && i.hasAlphaChannel()) { // They have no transparency.
        i = QImage(picture.size(), QImage::Format_RGB32);
        i.fill(Qt::white);
        QPainter(&i).drawImage(0, 0, picture);
    }
    QByteArray before;
    if (!from.isEmpty())
        if (QFile f; f.open(open(from.constData(), O_RDONLY | O_CLOEXEC), QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
            before = f.readAll();
    const bool photo = before.startsWith("\xff\xd8\xff");
    QBuffer out;
    out.open(QIODevice::WriteOnly);
    QImageWriter w(&out, format);
    if (format == "jpeg")
        w.setQuality(95);
    else if (format == "webp")
        w.setQuality(photo ? 95 : 100); // 100 means that nothing gets lost.
    if (!w.write(i))
        return -1;
    return replaceFile(file, format == "jpeg" && photo ? Turn::withNotes(out.data(), before) : out.data());
}
