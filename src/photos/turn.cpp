// SPDX-License-Identifier: GPL-2.0-or-later
#include "turn.h"
#include "replace.h"

#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QImageWriter>
#include <QTransform>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <tuple>
#include <unistd.h>

namespace {

struct Change {
    qint64 at;
    QByteArray bytes;
};

// Photos note how they have to be turned as a number from 1 to 8, see the Exif standard. 2, 4, 5 and 7 are also mirrored.
int turned(quint32 note, int steps)
{
    static constexpr int right[] = {6, 7, 8, 5, 2, 3, 4, 1};
    int n = note >= 1 && note <= 8 ? int(note) : 1;
    for (int i = 0; i < steps; ++i)
        n = right[n - 1];
    return n;
}

quint32 number(const uchar *d, int size, bool big)
{
    quint32 n = 0;
    for (int i = 0; i < size; ++i)
        n = n << 8 | d[big ? i : size - 1 - i];
    return n;
}

QByteArray bytes(quint32 n, int size, bool big)
{
    QByteArray b(size, 0);
    for (int i = 0; i < size; ++i)
        b[big ? size - 1 - i : i] = char(n >> 8 * i);
    return b;
}

// The note itself without its number: that it is one short number, and which one
QByteArray about(int direction, bool big) { return bytes(3, 2, big) + bytes(1, 4, big) + bytes(quint32(direction), 2, big) + QByteArray(2, 0); }

// What has to change in the notes of a TIFF file, which photos in JPEG files have as well. A change that begins at the end makes it
// longer. Nothing if they are not understood. "now" is the new direction.
QList<Change> notes(const uchar *d, qint64 size, int steps, int *now)
{
    if (size < 8 || (std::memcmp(d, "II*\0", 4) && std::memcmp(d, "MM\0*", 4)))
        return {};
    const bool big = *d == 'M';
    const qint64 first = number(d + 4, 4, big);
    if (first < 8 || first + 2 > size)
        return {};
    const quint32 count = number(d + first, 2, big);
    const qint64 begin = first + 2, end = begin + count * 12LL; // The place of the next list follows.
    if (end > size)
        return {};
    qint64 place = begin; // of a new note. They are in the order of their numbers.
    for (qint64 at = begin; at < end; at += 12) {
        const quint32 tag = number(d + at, 2, big);
        if (tag < 0x112)
            place = at + 12;
        if (tag != 0x112)
            continue;
        const quint32 type = number(d + at + 2, 2, big);
        if ((type != 3 && type != 4) || number(d + at + 4, 4, big) != 1)
            return {};
        *now = turned(number(d + at + 8, type == 4 ? 4 : 2, big), steps);
        return {{at + 2, about(*now, big)}}; // Some have it as a longer number, which not all programs understand.
    }
    if (end + 4 > size)
        return {};
    // It has none. So the list comes again at the end, with this note.
    *now = turned(1, steps);
    const auto old = [d](qint64 from, qint64 to) { return QByteArray(reinterpret_cast<const char *>(d + from), to - from); };
    const QByteArray note = bytes(0x112, 2, big) + about(*now, big);
    const qint64 gap = size & 1, at = size + gap;
    if (at + end - first + 16 > 0xffffffffLL)
        return {};
    return {{size, QByteArray(gap, 0) + bytes(count + 1, 2, big) + old(begin, place) + note + old(place, end + 4)}, {4, bytes(quint32(at), 4, big)}};
}

// Writes into the file itself. The notes have the same length as before.
int patch(const QByteArray &file, const QList<Change> &changes)
{
    const int fd = open(file.constData(), O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return errno;
    int error = 0;
    for (const Change &c : changes)
        if (!error && pwrite(fd, c.bytes.constData(), size_t(c.bytes.size()), c.at) != c.bytes.size())
            error = errno ? errno : ENOSPC;
    if (close(fd) && !error)
        error = errno;
    return error;
}

int turnTiff(const QByteArray &file, const QByteArray &all, int steps)
{
    int now = 1;
    const QList<Change> changes = notes(reinterpret_cast<const uchar *>(all.constData()), all.size(), steps, &now);
    return changes.isEmpty() ? Turn::Cannot : patch(file, changes);
}

constexpr QByteArrayView exif("Exif\0\0", 6), xmp("http://ns.adobe.com/xap/1.0/\0", 29);

// Where the blocks at the beginning of a JPEG file are that have to do with the direction
struct Blocks {
    qint64 place = 2;               // of a new one: at the beginning, after that of the JFIF standard
    qint64 block = 0, wide = 0;     // the one with the notes, and how much is in it
    qint64 words = 0, wordsEnd = 0; // another one that says the same in words
    bool whole = true;              // nothing was strange up to the picture itself
};
Blocks blocksOf(const QByteArray &jpeg)
{
    Blocks b;
    const auto *d = reinterpret_cast<const uchar *>(jpeg.constData());
    for (qint64 at = 2; at + 4 <= jpeg.size() && d[at] == 0xff;) {
        const int kind = d[at + 1];
        if (kind == 0xff) { // Any number of these may come in front.
            ++at;
            continue;
        }
        if (kind == 0xda || kind == 0xd9)
            return b;
        const qint64 next = at + 2 + number(d + at + 2, 2, true);
        if (next < at + 4 || next > jpeg.size())
            break;
        const QByteArrayView in(jpeg.constData() + at + 4, next - at - 4);
        if (kind == 0xe0 && b.place == at)
            b.place = next;
        else if (kind == 0xe1 && !b.block && in.startsWith(exif))
            std::tie(b.block, b.wide) = std::pair(at, next - at - 10);
        else if (kind == 0xe1 && !b.words && in.startsWith(xmp))
            std::tie(b.words, b.wordsEnd) = std::pair(at + 4, next);
        at = next;
    }
    b.whole = false;
    return b;
}

int turnJpeg(const QByteArray &file, const QByteArray &all, int steps)
{
    const auto [place, block, wide, words, wordsEnd, whole] = blocksOf(all);
    if (!whole)
        return Turn::Cannot;
    const auto *d = reinterpret_cast<const uchar *>(all.constData());
    int now = turned(1, steps);
    QList<Change> changes;
    if (block) {
        changes = notes(d + block + 10, wide, steps, &now);
        if (changes.isEmpty())
            return Turn::Cannot;
    }
    QByteArray content;
    if (block && changes.first().at < wide) {
        changes.first().at += block + 10;
    } else {
        QByteArray inside = block ? all.mid(block + 10, wide) : QByteArray("MM\0*\0\0\0\x08\0\x01\x01\x12\0\x03\0\0\0\x01\0\0\0\0\0\0\0\0", 26);
        if (block) {
            for (const Change &c : std::as_const(changes))
                inside.replace(c.at, c.bytes.size(), c.bytes);
        } else {
            inside[19] = char(now);
        }
        if (inside.size() + 8 > 0xffff)
            return Turn::Cannot;
        content = all.left(block ? block : place) + "\xff\xe1" + bytes(quint32(inside.size() + 8), 2, true) + exif.toByteArray() + inside + all.mid(block ? block + 10 + wide : place);
        changes.clear();
    }
    if (words) {
        const qint64 shift = content.isEmpty() || words < (block ? block : place) ? 0 : content.size() - all.size();
        qint64 at = all.indexOf("tiff:Orientation", words);
        if (at > 0 && at < wordsEnd - 18) {
            for (at += 16; at < wordsEnd - 1 && std::strchr("=\"'> \n\r\t", all[at]) && all[at];)
                ++at;
            if (all[at] >= '1' && all[at] <= '8' && (all[at + 1] < '0' || all[at + 1] > '9'))
                changes.append({at + shift, QByteArray(1, char('0' + now))});
        }
    }
    if (content.isEmpty())
        return patch(file, changes);
    for (const Change &c : std::as_const(changes))
        content.replace(c.at, c.bytes.size(), c.bytes);
    return replaceFile(file, content);
}

// Some PNG files move. They would keep only their first picture.
bool moves(const QByteArray &png)
{
    const auto *d = reinterpret_cast<const uchar *>(png.constData());
    for (qint64 at = 8; at + 12 <= png.size(); at += 12LL + number(d + at, 4, true)) {
        if (!std::memcmp(d + at + 4, "acTL", 4))
            return true;
        if (!std::memcmp(d + at + 4, "IDAT", 4))
            break;
    }
    return false;
}

int turnPixels(const QByteArray &file, QByteArray &all, const char *format, int steps)
{
    if (access(file.constData(), W_OK))
        return errno;
    QBuffer in(&all);
    QImageReader reader(&in, format);
    reader.setAutoTransform(true);
    QImage picture = reader.read();
    if (picture.isNull() || (!std::strcmp(format, "bmp") && picture.hasAlphaChannel())) // Qt writes this format without transparency.
        return Turn::Cannot;
    const int x = picture.dotsPerMeterX(), y = picture.dotsPerMeterY();
    picture = picture.transformed(QTransform().rotate(90 * steps));
    picture.setDotsPerMeterX(steps & 1 ? y : x);
    picture.setDotsPerMeterY(steps & 1 ? x : y);
    QBuffer out;
    if (picture.isNull() || !out.open(QIODevice::WriteOnly) || !QImageWriter(&out, format).write(picture))
        return Turn::Cannot;
    return replaceFile(file, out.data());
}

} // namespace

int Turn::direction(const QByteArray &jpeg)
{
    const Blocks b = blocksOf(jpeg);
    int now = 1;
    if (b.block)
        notes(reinterpret_cast<const uchar *>(jpeg.constData()) + b.block + 10, b.wide, 0, &now);
    return now;
}

QImage Turn::upright(const QImage &picture, int direction)
{
    static constexpr int steps[] = {0, 0, 2, 2, 3, 1, 1, 3};
    if (direction < 2 || direction > 8)
        return picture;
    const bool mirrored = direction == 2 || direction == 4 || direction == 5 || direction == 7;
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    const QImage i = mirrored ? picture.flipped(Qt::Horizontal) : picture;
#else
    const QImage i = mirrored ? picture.mirrored(true, false) : picture;
#endif
    return steps[direction - 1] ? i.transformed(QTransform().rotate(90 * steps[direction - 1])) : i;
}

QByteArray Turn::withNotes(const QByteArray &jpeg, const QByteArray &photo)
{
    const Blocks from = blocksOf(photo), to = blocksOf(jpeg);
    if (!to.whole || to.block || (!from.block && !from.words))
        return jpeg;
    QByteArray all;
    if (from.block) {
        QByteArray inside = photo.mid(from.block + 10, from.wide);
        int now = 1;
        const auto *d = reinterpret_cast<const uchar *>(inside.constData());
        for (const Change &c : notes(d, inside.size(), 0, &now)) {
            if (c.at >= inside.size() || c.at == 4)
                continue; // It has no direction, so it is upright.
            inside.replace(c.at, c.bytes.size(), about(1, inside.startsWith('M')));
        }
        d = reinterpret_cast<const uchar *>(inside.constData());
        if (inside.size() > 8) {
            const bool big = inside.startsWith('M');
            const qint64 first = number(d + 4, 4, big);
            if (const qint64 end = first + 2 <= inside.size() ? first + 2 + number(d + first, 2, big) * 12LL : inside.size(); end + 4 <= inside.size())
                inside.replace(end, 4, QByteArray(4, 0)); // the place of the second list, which has the small picture
        }
        all += "\xff\xe1" + bytes(quint32(inside.size() + 8), 2, true) + exif.toByteArray() + inside;
    }
    if (from.words) {
        QByteArray inside = photo.mid(from.words, from.wordsEnd - from.words);
        if (qsizetype at = inside.indexOf("tiff:Orientation"); at > 0) {
            for (at += 16; at < inside.size() - 1 && inside[at] && std::strchr("=\"'> \n\r\t", inside[at]);)
                ++at;
            if (inside[at] >= '1' && inside[at] <= '8')
                inside[at] = '1';
        }
        all += "\xff\xe1" + bytes(quint32(inside.size() + 2), 2, true) + inside;
    }
    return jpeg.left(to.place) + all + jpeg.mid(to.place);
}

int Turn::turn(const QByteArray &file, int steps)
{
    steps &= 3;
    if (!steps)
        return 0;
    QFile f;
    const int fd = open(file.constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return errno;
    if (!f.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
        return EIO;
    QByteArray all = f.readAll();
    f.close();
    if (all.startsWith("\xff\xd8\xff"))
        return turnJpeg(file, all, steps);
    if (all.startsWith(QByteArrayView("II*\0", 4)) || all.startsWith(QByteArrayView("MM\0*", 4)))
        return turnTiff(file, all, steps);
    if (all.startsWith("\x89PNG\r\n\x1a\n"))
        return moves(all) ? Cannot : turnPixels(file, all, "png", steps);
    if (all.startsWith("BM"))
        return turnPixels(file, all, "bmp", steps);
    return Cannot;
}
