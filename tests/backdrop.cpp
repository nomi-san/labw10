// SPDX-License-Identifier: GPL-2.0-or-later
// Checks how a picture is put on the desktop. Prints what is wrong and returns how many checks failed.
//   test-backdrop <folder for the sample pictures>
#include "../src/common/backdrop.h"
#include <QDir>
#include <QGuiApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QThreadPool>
#include <cstdio>

static int failed;
static void check(const QString &what, bool is)
{
    if (!is)
        printf("%s\n", qPrintable(what)), ++failed;
}

// How much the most different pixel differs
static int difference(const QImage &a, const QImage &b)
{
    if (a.size() != b.size())
        return 999;
    int most = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            most = qMax(most, qMax(qAbs(qRed(p) - qRed(q)), qMax(qAbs(qGreen(p) - qGreen(q)), qAbs(qBlue(p) - qBlue(q)))));
        }
    return most;
}

static QImage sample(const QSize &size)
{
    QImage i(size, QImage::Format_RGB32);
    QPainter p(&i);
    QLinearGradient g(0, 0, size.width(), size.height());
    g.setColorAt(0, QColor(0x10, 0x40, 0xa0));
    g.setColorAt(0.6, QColor(0xe0, 0x90, 0x20));
    g.setColorAt(1, Qt::black);
    p.fillRect(i.rect(), g);
    p.fillRect(QRect(size.width() / 10, size.height() / 10, size.width() / 5, size.height() / 3), Qt::white);
    return i;
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    const QGuiApplication app(argc, argv);
    const QDir dir(argc > 1 ? QString::fromLocal8Bit(argv[1]) : QDir::tempPath());
    const auto at = [&](const char *name) { return dir.filePath(QStringLiteral("backdrop-") + QLatin1StringView(name)); };
    const QColor blue(0x00, 0x4e, 0x8c);

    // more bits, without colour, larger and smaller than the screen
    for (const QSize &size : {QSize(900, 500), QSize(150, 260)}) {
        const QImage plain = sample(size);
        const QString few = at("8.png"), many = at("16.png"), grey = at("grey8.png"), manyGrey = at("grey16.png");
        plain.save(few);
        plain.convertToFormat(QImage::Format_RGBX64).save(many);
        plain.convertToFormat(QImage::Format_Grayscale16).save(manyGrey);
        QImage(manyGrey).convertToFormat(QImage::Format_RGB32).save(grey);
        check(QStringLiteral("the samples are not what they should be"), QImageReader(many).imageFormat() == QImage::Format_RGBX64 && QImageReader(manyGrey).imageFormat() == QImage::Format_Grayscale16);
        for (int fit = Backdrop::Fill; fit <= Backdrop::Span; ++fit)
            for (const double zoom : {1.0, 0.31})
                for (const auto &[a, b] : {std::pair(few, many), std::pair(grey, manyGrey)}) {
                    const QSize desk(400, 300);
                    const QRect part = fit == Backdrop::Span ? QRect(200, 0, 200, 300) : QRect({}, desk);
                    const int d = difference(Backdrop::paint({a, Backdrop::Fit(fit), blue}, desk, part, zoom), Backdrop::paint({b, Backdrop::Fit(fit), blue}, desk, part, zoom));
                    check(QStringLiteral("%1 in %2x%3, %4, zoom %5: differs by %6").arg(b).arg(size.width()).arg(size.height()).arg(Backdrop::nameOf(Backdrop::Fit(fit))).arg(zoom).arg(d), d <= 3);
                }
    }

    // A copy with fewer pixels in place of the file shows the same in the same place. The edges may differ a little.
    const QImage large = sample({1200, 700});
    large.save(at("large.png"));
    const QImage copy = large.scaled(600, 350, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    for (int fit = Backdrop::Fill; fit <= Backdrop::Span; ++fit) {
        const Backdrop::Scene scene{at("large.png"), Backdrop::Fit(fit), blue};
        const QImage a = Backdrop::paint(scene, {1600, 1000}, {0, 0, 1600, 1000}, 0.2), b = Backdrop::paint(scene, {1600, 1000}, {0, 0, 1600, 1000}, 0.2, copy);
        const int d = difference(a.scaled(80, 50, Qt::IgnoreAspectRatio, Qt::SmoothTransformation), b.scaled(80, 50, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        check(QStringLiteral("a copy, %1: differs by %2").arg(Backdrop::nameOf(scene.fit)).arg(d), a.size() == b.size() && d < 12);
    }

    // The colour can be seen beside a picture, through it, and instead of it.
    const auto isBlue = [&](const QImage &i, int x, int y) { return i.pixelColor(x, y) == blue; };
    sample({100, 100}).save(at("small.png"));
    const QImage beside = Backdrop::paint({at("small.png"), Backdrop::Center, blue}, {400, 300}, {0, 0, 400, 300});
    check(QStringLiteral("beside a small picture"), beside.size() == QSize(400, 300) && isBlue(beside, 5, 5) && !isBlue(beside, 200, 150));
    for (const QImage::Format f : {QImage::Format_ARGB32, QImage::Format_RGBA64}) {
        QImage glass(300, 200, f);
        glass.fill(Qt::transparent);
        glass.save(at("glass.png"));
        check(QStringLiteral("through a picture"), isBlue(Backdrop::paint({at("glass.png"), Backdrop::Fill, blue}, {200, 100}, {0, 0, 200, 100}), 50, 50));
    }
    for (const QString &none : {QString(), at("not there.png")}) {
        const QImage i = Backdrop::paint({none, Backdrop::Fill, blue}, {200, 100}, {0, 0, 200, 100}, 0.5);
        check(QStringLiteral("without a picture"), i.size() == QSize(100, 50) && isBlue(i, 20, 20));
    }

    // a photo that was taken upright
    QImageWriter w(at("upright.jpg"));
    w.setQuality(100);
    w.setTransformation(QImageIOHandler::TransformationRotate90);
    QImage red(600, 300, QImage::Format_RGB32);
    red.fill(Qt::red);
    w.write(red);
    const QImage upright = Backdrop::paint({at("upright.jpg"), Backdrop::Contain, blue}, {300, 200}, {0, 0, 300, 200});
    check(QStringLiteral("a photo that was taken upright"), isBlue(upright, 60, 100) && isBlue(upright, 240, 100) && upright.pixelColor(150, 100).red() > 240);
    check(QStringLiteral("a copy of it"), difference(upright, Backdrop::paint({at("upright.jpg"), Backdrop::Contain, blue}, {300, 200}, {0, 0, 300, 200}, 1, red.scaled(300, 150).transformed(QTransform().rotate(90)))) < 5);

    // in the size of the screen, kept for the next sign-in
    qputenv("XDG_CACHE_HOME", QFile::encodeName(dir.absoluteFilePath(QStringLiteral("backdrop-cache"))));
    const QString photo = at("photo.png"), kept = dir.absoluteFilePath(QStringLiteral("backdrop-cache/labw10/background-eDP-1"));
    QFile::remove(kept);
    sample({900, 500}).save(photo);
    const QSize desk(640, 400);
    const auto get = [&](const Backdrop::Scene &scene, const QRect &part) {
        const QImage i = Backdrop::paintKept(scene, desk, part, QStringLiteral("eDP-1"));
        QThreadPool::globalInstance()->waitForDone(); // the file is written
        return i;
    };
    const QRect all({}, desk);
    const Backdrop::Scene fill{photo, Backdrop::Fill, blue};
    const QImage right = Backdrop::paint(fill, desk, all);
    check(QStringLiteral("kept: the first time"), get(fill, all) == right && QFileInfo::exists(kept));
    check(QStringLiteral("kept: only for its owner"), !(QFileInfo(kept).permissions() & (QFile::ReadGroup | QFile::ReadOther)));
    check(QStringLiteral("kept: the second time"), get(fill, all) == right);
    check(QStringLiteral("kept: others can open it"), QImage(kept, "bmp") == right);
    const auto mark = [&] { // a pixel that is not in the photo tells whether the copy was used
        QFile f(kept);
        return f.open(QIODevice::ReadWrite) && f.seek(54) && f.write("\x12\x34\x56\xff", 4) == 4;
    };
    const auto isMarked = [](const QImage &i) { return i.pixel(0, 0) == qRgb(0x56, 0x34, 0x12); };
    check(QStringLiteral("kept: the copy is used"), mark() && isMarked(get(fill, all)));
    check(QStringLiteral("kept: not for another place"), !isMarked(get({photo, Backdrop::Center, blue}, all)) && mark() && get(fill, all) == right);
    check(QStringLiteral("kept: not for another colour"), mark() && !isMarked(get({photo, Backdrop::Fill, Qt::red}, all)));
    const Backdrop::Scene dark{photo, Backdrop::Fill, blue, 0.2};
    const QColor bright = right.pixelColor(300, 200), dim = Backdrop::paint(dark, desk, all).pixelColor(300, 200);
    check(QStringLiteral("a dark layer in front"), qAbs(dim.red() - bright.red() * 0.8) < 2 && qAbs(dim.blue() - bright.blue() * 0.8) < 2 && dim.red() < bright.red());
    check(QStringLiteral("kept: not for another darkness"), get(fill, all) == right && mark() && !isMarked(get(dark, all)));
    check(QStringLiteral("kept: not for another part"), get(fill, all) == right && mark() && !isMarked(get(fill, {10, 0, 300, 400})));
    check(QStringLiteral("kept: not for another photo of that name"), get(fill, all) == right && mark() && sample({901, 500}).save(photo) && !isMarked(get(fill, all)));
    const QImage newer = Backdrop::paint(fill, desk, all);
    for (const int bytes : {5000, 0})
        check(QStringLiteral("kept: a damaged copy"), QFile::resize(kept, bytes) && get(fill, all) == newer && QFileInfo(kept).size() > 640 * 400 * 4);
    check(QStringLiteral("kept: the photo is gone"), QFile::rename(photo, at("away.png")) && isBlue(get(fill, all), 0, 0) && mark());
    check(QStringLiteral("kept: the photo is back"), QFile::rename(at("away.png"), photo) && isMarked(get(fill, all)));
    check(QStringLiteral("kept: without a name"), QFile::remove(kept) && Backdrop::paintKept(fill, desk, all, {}) == newer && !QFileInfo::exists(kept));

    for (const QString &f : dir.entryList({QStringLiteral("backdrop-*")}, QDir::Files))
        QFile::remove(dir.filePath(f));
    printf(failed ? "%d checks failed\n" : "all right\n", failed);
    return qMin(failed, 100);
}
