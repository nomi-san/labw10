// SPDX-License-Identifier: GPL-2.0-or-later
#include "webdrop.h"
#include "fileclip.h"

#include <QMimeData>
#include <QRegularExpression>
#include <QStringDecoder>

// Chromium has the name of a picture in the name of its format, and Firefox gives it as text. Both have the address of what is dragged.
static const QString named = QStringLiteral("application/octet-stream;name="), promised = QStringLiteral("application/x-moz-file-promise-dest-filename"), list = QStringLiteral("text/uri-list");

static QString pictureOfChromium(const QMimeData *data)
{
    for (const QString &f : data->formats())
        if (f.startsWith(named))
            return f;
    return {};
}

static bool isWeb(const QByteArray &address) { return !qstrnicmp(address.constData(), "http://", 7) || !qstrnicmp(address.constData(), "https://", 8); }

static QString wide(const QByteArray &text) // Firefox also puts a zero at the end of some of them.
{
    return QString(QStringDecoder(QStringDecoder::Utf16LE)(text)).remove(QChar(0));
}

// A name that is safe for a file: without a path, not hidden, and not too long for a drive
static QString safe(QString name)
{
    name = name.section(u'/', -1).section(u'\\', -1).simplified();
    name.removeIf([](QChar c) { return !c.isPrint(); });
    while (name.startsWith(u'.') || name.startsWith(u' '))
        name.remove(0, 1);
    if (name.size() > 80) {
        const qsizetype dot = name.lastIndexOf(u'.');
        const QString end = dot > 0 && name.size() - dot < 10 ? name.mid(dot) : QString();
        name = name.left(80 - end.size()).trimmed() + end;
    }
    return name;
}

WebDrop::Kind WebDrop::of(const QMimeData *data)
{
    if (!data)
        return Nothing;
    if (data->hasFormat(promised) || !pictureOfChromium(data).isEmpty())
        return Picture;
    return isWeb(FileClip::read(data).addresses.value(0)) ? Link : Nothing;
}

WebDrop WebDrop::read(const QMimeData *data)
{
    WebDrop d;
    const Kind kind = of(data);
    if (kind == Nothing)
        return d;
    // The first line is the address. Chromium has the title in the second one, where only addresses should be.
    const QByteArrayList lines = data->data(list).split('\n');
    const QByteArray first = lines.value(0).trimmed(), second = lines.value(1).trimmed();
    if (isWeb(first))
        d.address = QString::fromUtf8(first);
    d.title = data->hasFormat(QStringLiteral("text/x-moz-url-desc")) ? wide(data->data(QStringLiteral("text/x-moz-url-desc"))) : isWeb(second) ? QString() : QString::fromUtf8(second);
    d.title = d.title.simplified();
    if (d.title.size() > 100)
        d.title = d.title.left(100).trimmed() + QStringLiteral("...");
    if (kind == Link)
        return d;

    if (const QString format = pictureOfChromium(data); !format.isEmpty()) {
        QString name = format.mid(named.size()).trimmed();
        if (name.size() > 1 && name.startsWith(u'"') && name.endsWith(u'"'))
            name = name.mid(1, name.size() - 2).replace(QRegularExpression(QStringLiteral("\\\\(.)")), QStringLiteral("\\1"));
        d.name = safe(name);
        d.picture = data->data(format);
    } else {
        d.name = safe(wide(data->data(promised)));
        d.file = FileClip::fileOf(first); // Newer versions have the original in a file.
        if (d.file.isEmpty()) {
            // The others only have copies. A picture that is already a JPEG stays one, everything else becomes a PNG without loss.
            const QString end = d.name.section(u'.', -1).toLower();
            if (end == u"jpg" || end == u"jpeg")
                d.picture = data->data(QStringLiteral("image/jpeg"));
            if (d.picture.isEmpty()) {
                d.picture = data->data(QStringLiteral("image/png"));
                if (end != u"png")
                    d.name = d.name.section(u'.', 0, d.name.contains(u'.') ? -2 : -1) + QStringLiteral(".png");
            }
        }
    }
    if (d.name.isEmpty())
        d.name = QStringLiteral("picture");
    return d;
}
