// SPDX-License-Identifier: GPL-2.0-or-later
// Turning pictures in their files: the result is right, and nothing else changes
#include "photos/replace.h"
#include "photos/turn.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>
#include <QImageWriter>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTransform>
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

static int wrong = 0;
static void check(const QByteArray &what, bool ok)
{
    if (!ok) {
        ++wrong;
        std::printf("WRONG: %s\n", what.constData());
    }
}

static QImage noise(int w, int h, QImage::Format format)
{
    QImage i(w, h, QImage::Format_ARGB32);
    QRandomGenerator r(7);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            i.setPixel(x, y, format == QImage::Format_ARGB32 ? r.generate() : r.generate() | 0xff000000);
    return i.convertToFormat(format);
}

static QByteArray packed(const QImage &i, const char *format)
{
    QBuffer b;
    b.open(QIODevice::WriteOnly);
    QImageWriter w(&b, format);
    w.setQuality(95);
    w.write(i);
    return b.data();
}

static QByteArray content(const QByteArray &file)
{
    QFile f(QString::fromUtf8(file));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// As Qt sees it, and as the viewer does
static QImage load(const QByteArray &file)
{
    QImageReader r(QString::fromUtf8(file));
    r.setDecideFormatFromContent(true);
    r.setAutoTransform(true);
    return r.read();
}

static QImage view(const QByteArray &file)
{
    const QByteArray all = content(file);
    return Turn::upright(QImage::fromData(all, "jpeg"), Turn::direction(all));
}
static void write(const QByteArray &file, const QByteArray &data)
{
    QFile f(QString::fromUtf8(file));
    if (f.open(QIODevice::WriteOnly))
        f.write(data);
}

static QByteArray number(quint32 n, int size, bool big)
{
    QByteArray b;
    for (int i = 0; i < size; ++i)
        b += char(n >> 8 * (big ? size - 1 - i : i));
    return b;
}

// The notes of a photo with a camera name and maybe a direction, in both orders of bytes
static QByteArray notes(int direction, bool big, bool wide)
{
    const auto n = [big](quint32 v, int size) { return number(v, size, big); };
    QByteArray list;
    const int count = direction ? 3 : 2, end = 8 + 2 + count * 12 + 4;
    list += n(0x10f, 2) + n(2, 2) + n(6, 4) + n(quint32(end), 4); // the maker, in a text behind the list
    if (direction)
        list += n(0x112, 2) + (wide ? n(4, 2) + n(1, 4) + n(quint32(direction), 4) : n(3, 2) + n(1, 4) + n(quint32(direction), 2) + n(0, 2));
    list += n(0x128, 2) + n(3, 2) + n(1, 4) + n(2, 2) + n(0, 2);
    return (big ? QByteArray("MM\0*", 4) : QByteArray("II*\0", 4)) + n(8, 4) + n(quint32(count), 2) + list + n(0, 4) + QByteArray("Maker\0", 6);
}

static QByteArray block(const QByteArray &inside) { return "\xff\xe1" + number(quint32(inside.size() + 2), 2, true) + inside; }
static QByteArray words(int direction, bool element)
{
    const QByteArray d = QByteArray::number(direction);
    return QByteArray("http://ns.adobe.com/xap/1.0/\0", 29) + "<x:xmpmeta><rdf:Description " + (element ? "><tiff:Orientation>" + d + "</tiff:Orientation>" : "tiff:Orientation=\"" + d + "\"/>") + "</x:xmpmeta>";
}

static QTransform upright(int steps) { return QTransform().rotate(90 * steps); }
// From the first table on, all of it is the picture itself.
static QByteArray inner(const QByteArray &jpeg) { return jpeg.mid(jpeg.indexOf("\xff\xdb")); }

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    const QByteArray folder = dir.path().toUtf8() + '/', file = folder + "a photo.jpg";

    const QByteArray plain = packed(noise(61, 37, QImage::Format_RGB32), "jpeg");
    check("the plain file has a JFIF block", plain.mid(2, 2) == "\xff\xe0");
    const QByteArray png0 = packed(noise(5, 5, QImage::Format_RGB32), "png");
    const qsizetype after = 4 + (uchar(plain[4]) << 8 | uchar(plain[5]));
    int cases = 0;
    for (int direction = 0; direction <= 9; ++direction)
        for (const bool big : {false, true})
            for (const bool wide : {false, true})
                for (const int with : {0, 1, 2, 3}) // also the words, before or after, as an attribute or an element
                    for (const int steps : {1, 2, 3, -1}) {
                        const QByteArray name = "direction " + QByteArray::number(direction) + (big ? " MM" : " II") + (wide ? " wide" : "") + " words " + QByteArray::number(with) + " steps " + QByteArray::number(steps);
                        const QByteArray w = with ? block(words(direction ? direction : 1, with == 3)) : QByteArray(), n = block(QByteArray("Exif\0\0", 6) + notes(direction, big, wide));
                        const QByteArray before = plain.left(after) + (with == 1 ? w + n : n + w) + plain.mid(after);
                        write(file, before);
                        const QImage was = view(file);
                        if (!wide && with != 1) // Qt does not know the others.
                            check(name + ": as Qt sees it", load(file) == was);
                        const int result = Turn::turn(file, steps);
                        const QByteArray now = content(file);
                        check(name + ": result " + QByteArray::number(result), !result);
                        check(name + ": picture", view(file) == was.transformed(upright(steps)));
                        if (with != 1)
                            check(name + ": as Qt sees it then", load(file) == view(file));
                        check(name + ": data", inner(now) == inner(before));
                        check(name + ": length", direction ? now.size() == before.size() : now.size() == before.size() + 12 + 2 + 3 * 12 + 4 - 12 || now.size() > before.size());
                        check(name + ": maker", now.contains(QByteArray("Maker\0", 6)));
                        for (int i = 0; i < 3; ++i)
                            Turn::turn(file, steps);
                        check(name + ": four times", view(file) == was);
                        if (direction >= 1 && direction <= 8 && !wide)
                            check(name + ": four times, same file", content(file) == before);
                        ++cases;
                    }
    for (const int steps : {1, 2, 3}) { // a file without any notes, and one with only the words
        write(file, plain);
        check("no notes", !Turn::turn(file, steps) && load(file) == load(folder + "a photo.jpg") && inner(content(file)) == inner(plain));
        const QImage turned = load(file);
        write(file, plain);
        check("no notes: picture", turned == load(file).transformed(upright(steps)));
        write(file, plain.left(2) + block(words(1, false)) + plain.mid(2));
        check("only words", !Turn::turn(file, steps) && load(file) == turned && content(file).contains(steps == 1 ? "tiff:Orientation=\"6\"" : steps == 2 ? "tiff:Orientation=\"3\"" : "tiff:Orientation=\"8\""));
    }

    // A changed version of a photo gets its notes, but it is upright.
    const QByteArray other = packed(noise(33, 21, QImage::Format_RGB32), "jpeg");
    for (int direction = 0; direction <= 8; ++direction)
        for (const bool big : {false, true})
            for (const int with : {0, 1, 2}) {
                const QByteArray name = "notes for another picture, direction " + QByteArray::number(direction) + (big ? " MM" : " II") + " words " + QByteArray::number(with), w = with ? block(words(qMax(1, direction), with == 2)) : QByteArray();
                const QByteArray now = Turn::withNotes(other, plain.left(after) + block(QByteArray("Exif\0\0", 6) + notes(direction, big, false)) + w + plain.mid(after));
                check(name, Turn::direction(now) == 1 && now.contains(QByteArray("Maker\0", 6)) && inner(now) == inner(other) && QImage::fromData(now) == QImage::fromData(other));
                check(name + ": words", !with || now.contains(with == 1 ? "tiff:Orientation=\"1\"" : "<tiff:Orientation>1<"));
            }
    check("no notes to give", Turn::withNotes(other, plain) == other && Turn::withNotes(other, png0) == other);

    // TIFF: a small one written by hand, with and without the note
    for (const bool big : {false, true})
        for (const bool note : {false, true}) {
            const auto n = [big](quint32 v, int size) { return number(v, size, big); };
            const auto entry = [&](int tag, int type, quint32 count, quint32 value) { return n(quint32(tag), 2) + n(quint32(type), 2) + n(count, 4) + (type == 3 ? n(value, 2) + n(0, 2) : n(value, 4)); };
            const int count = note ? 10 : 9, end = 8 + 2 + count * 12 + 4;
            QByteArray t = (big ? QByteArray("MM\0*", 4) : QByteArray("II*\0", 4)) + n(8, 4) + n(quint32(count), 2) + entry(0x100, 3, 1, 5) + entry(0x101, 3, 1, 3) + entry(0x102, 3, 1, 8) + entry(0x103, 3, 1, 1)
                + entry(0x106, 3, 1, 1) + entry(0x111, 4, 1, quint32(end)) + (note ? entry(0x112, 3, 1, 6) : QByteArray()) + entry(0x115, 3, 1, 1) + entry(0x116, 3, 1, 3) + entry(0x117, 4, 1, 15) + n(0, 4) + "abcdefghijklmno";
            write(folder + "t.tif", t);
            const int result = Turn::turn(folder + "t.tif", 1);
            const QByteArray now = content(folder + "t.tif");
            check("TIFF: result", !result);
            check("TIFF: data", now.contains("abcdefghijklmno"));
            check("TIFF: length", note ? now.size() == t.size() : now.size() == t.size() + (t.size() & 1) + 2 + 10 * 12 + 4);
            for (int i = 0; i < 3; ++i)
                Turn::turn(folder + "t.tif", 1);
            const QByteArray last = content(folder + "t.tif");
            check("TIFF: four times", note ? last == t : last.size() == now.size());
            if (QImageReader::supportedImageFormats().contains("tiff")) {
                write(folder + "t.tif", t);
                const QImage was = load(folder + "t.tif");
                Turn::turn(folder + "t.tif", 1);
                check("TIFF: picture", !was.isNull() && load(folder + "t.tif") == was.transformed(upright(1)));
            } else {
                std::printf("(no TIFF pictures here)\n");
            }
        }

    // Formats that are saved again. The names of the types are those that Qt gives them when it reads the file.
    struct Kind { const char *name; QImage::Format format; };
    for (const auto &[name, format] : {Kind{"RGB32", QImage::Format_RGB32}, Kind{"ARGB32", QImage::Format_ARGB32}, Kind{"Indexed8", QImage::Format_Indexed8}, Kind{"Mono", QImage::Format_Mono},
                                       Kind{"Grayscale8", QImage::Format_Grayscale8}, Kind{"Grayscale16", QImage::Format_Grayscale16}, Kind{"RGBA64", QImage::Format_RGBA64}, Kind{"RGBX64", QImage::Format_RGBX64}})
        for (const char *type : {"png", "bmp"}) {
            const QByteArray png = folder + "p." + type;
            QImage i = noise(43, 29, format);
            i.setDotsPerMeterX(3000);
            i.setDotsPerMeterY(4000);
            i.setText(QStringLiteral("Title"), QStringLiteral("A test"));
            write(png, packed(i, type));
            const QImage was = load(png);
            const QByteArray before = content(png), what = QByteArray(type) + ' ' + name;
            const int result = Turn::turn(png, 1);
            QImage now = load(png), wanted = was.transformed(upright(1));
            check(what + ": result " + QByteArray::number(result), !result);
            if (now.depth() == wanted.depth())
                check(what + ": picture", now.convertToFormat(QImage::Format_RGBA64) == wanted.convertToFormat(QImage::Format_RGBA64) && now.format() == was.format());
            else
                check(what + ": picture, other depth", now.convertToFormat(QImage::Format_ARGB32) == wanted.convertToFormat(QImage::Format_ARGB32));
            check(what + ": colours of the file", now.format() == was.format() || format == QImage::Format_Mono);
            check(what + ": resolution", now.dotsPerMeterX() == was.dotsPerMeterY() && now.dotsPerMeterY() == was.dotsPerMeterX());
            check(what + ": text", now.text(QStringLiteral("Title")) == was.text(QStringLiteral("Title")));
            for (int n = 0; n < 3; ++n)
                Turn::turn(png, 1);
            check(what + ": four times", load(png).convertToFormat(QImage::Format_RGBA64) == was.convertToFormat(QImage::Format_RGBA64));
        }

    // What is not turned stays as it is.
    const QByteArray png = packed(noise(20, 10, QImage::Format_RGB32), "png");
    const auto stays = [&](const QByteArray &what, const QByteArray &data, int expected) {
        write(folder + "x", data);
        const int result = Turn::turn(folder + "x", 1);
        check(what + ": " + QByteArray::number(result), result == expected && content(folder + "x") == data);
    };
    stays("a PNG file that moves", png.left(33) + number(8, 4, true) + "acTL" + QByteArray(12, 0) + png.mid(33), Turn::Cannot);
    stays("half a PNG file", png.left(png.size() / 2), Turn::Cannot);
    stays("text", "Hello", Turn::Cannot);
    stays("empty", "", Turn::Cannot);
    stays("GIF", "GIF89a", Turn::Cannot);
    stays("only the beginning of a photo", plain.left(30), Turn::Cannot);
    check("no such file", Turn::turn(folder + "none", 1) == ENOENT);
    if (geteuid()) {
        for (const QByteArray &data : {plain, png}) {
            write(folder + "r", data);
            chmod((folder + "r").constData(), 0444);
            check("read-only", Turn::turn(folder + "r", 1) == EACCES && content(folder + "r") == data);
            chmod((folder + "r").constData(), 0644);
        }
        mkdir((folder + "closed").constData(), 0755);
        write(folder + "closed/a.png", png);
        chmod((folder + "closed").constData(), 0555);
        check("closed folder", Turn::turn(folder + "closed/a.png", 1) == EACCES && content(folder + "closed/a.png") == png);
        chmod((folder + "closed").constData(), 0755);
    }

    // Links, permissions and what other programs have noted
    write(folder + "behind.png", png);
    chmod((folder + "behind.png").constData(), 0640);
    const bool notesWork = !setxattr((folder + "behind.png").constData(), "user.rating", "5", 1, 0);
    (void)!symlink("behind.png", (folder + "link.png").constData());
    check("a link", !Turn::turn(folder + "link.png", 1) && load(folder + "behind.png").size() == QSize(10, 20));
    struct stat s{};
    check("a link stays one", !lstat((folder + "link.png").constData(), &s) && S_ISLNK(s.st_mode));
    check("permissions", !stat((folder + "behind.png").constData(), &s) && (s.st_mode & 0777) == 0640);
    char rating = 0;
    if (notesWork)
        check("a rating stays", getxattr((folder + "behind.png").constData(), "user.rating", &rating, 1) == 1 && rating == '5');
    else
        std::printf("(no notes on this drive)\n");
    check("nothing is left over", QDir(dir.path()).entryList({QStringLiteral(".labw10*")}, QDir::Files | QDir::Hidden).isEmpty());

    // Damaged files, for the memory checker
    QRandomGenerator r(11);
    const QByteArray good = plain.left(after) + block(QByteArray("Exif\0\0", 6) + notes(3, false, false)) + block(words(3, false)) + plain.mid(after), tiff = notes(6, true, false);
    for (int i = 0; i < 6000; ++i) {
        QByteArray bad = i & 1 ? good : tiff;
        const int span = int(qMin<qsizetype>(bad.size(), 330));
        for (int n = r.bounded(1, 4); n; --n)
            bad[r.bounded(span)] = char(r.bounded(256));
        if (r.bounded(4) == 0)
            bad.truncate(r.bounded(span));
        write(folder + "bad", bad);
        Turn::turn(folder + "bad", 1 + i % 3);
        Turn::direction(bad);
        Turn::withNotes(plain, bad);
    }
    std::printf("%d cases with notes, %d wrong\n", cases, wrong);
    return qMin(wrong, 100);
}
