// SPDX-License-Identifier: GPL-2.0-or-later
#include "fileclip.h"
#include "thumbs.h"

#include <QMimeData>
#include <QSysInfo>
#include <algorithm>
#include <cctype>
#include <cstring>

namespace FileClip {

// GNOME, Xfce, LXQt and KDE. Each has its own way to say whether the files shall be moved. Dolphin gives only the last two.
static const QString gnome = QStringLiteral("x-special/gnome-copied-files"), kde = QStringLiteral("application/x-kde-cutselection"), plain = QStringLiteral("text/uri-list");

QMimeData *data(const Files &files, bool dragged)
{
    auto *d = new QMimeData;
    QString text;
    for (const QByteArray &a : files.addresses) {
        const QByteArray file = fileOf(a);
        text += (text.isEmpty() ? QString() : QStringLiteral("\n")) + QString::fromUtf8(file.isEmpty() ? a : file);
    }
    d->setText(text);
    d->setData(plain, files.addresses.join("\r\n") + "\r\n");
    if (dragged) // The keys say what happens to them, and not the data.
        return d;
    d->setData(gnome, (files.cut ? "cut\n" : "copy\n") + files.addresses.join('\n'));
    d->setData(kde, files.cut ? "1" : "0");
    return d;
}

// Browsers put other lines there too, and some programs remarks.
static bool isAddress(const QByteArray &line)
{
    const qsizetype colon = line.indexOf(':');
    return colon > 0 && line.mid(colon + 1, 1) == "/" && std::all_of(line.cbegin(), line.cbegin() + colon, [](char c) { return isalnum(uchar(c)) || strchr("+.-", c); });
}

bool holds(const QMimeData *data) { return data && (data->hasFormat(gnome) || data->hasFormat(plain)); }

Files read(const QMimeData *data)
{
    Files files;
    if (!holds(data))
        return files;
    QByteArrayList lines;
    if (data->hasFormat(gnome)) {
        lines = data->data(gnome).split('\n');
        if (const QByteArray what = lines.takeFirst().trimmed(); what != "cut" && what != "copy")
            lines.clear();
        else
            files.cut = what == "cut";
    }
    if (lines.isEmpty() && data->hasFormat(plain)) {
        lines = data->data(plain).split('\n');
        files.cut = data->hasFormat(kde) && data->data(kde).startsWith('1');
    }
    for (QByteArray &line : lines) {
        line = line.trimmed();
        while (line.endsWith('\0')) // Some programs put one at the end.
            line.chop(1);
        if (isAddress(line) && !files.addresses.contains(line))
            files.addresses << line;
    }
    return files;
}

QByteArray fileOf(const QByteArray &address)
{
    if (qstrnicmp(address.constData(), "file:", 5))
        return {};
    QByteArray rest = address.mid(5);
    if (rest.startsWith("//")) { // An address can name the computer.
        const qsizetype end = rest.indexOf('/', 2);
        const QByteArray host = end < 0 ? QByteArray("?") : rest.mid(2, end - 2);
        if (!host.isEmpty() && qstricmp(host.constData(), "localhost") && host != QSysInfo::machineHostName().toUtf8())
            return {};
        rest.remove(0, end);
    }
    rest = QByteArray::fromPercentEncoding(rest);
    while (rest.size() > 1 && rest.endsWith('/'))
        rest.chop(1);
    return rest.startsWith('/') && !rest.contains('\0') ? rest : QByteArray();
}

QByteArray addressOf(const QByteArray &file) { return Thumbs::address(file); }

} // namespace FileClip
