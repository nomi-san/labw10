// SPDX-License-Identifier: GPL-2.0-or-later
#include "reader.h"
#include "turn.h"
#include "view.h"

#include <QColorSpace>
#include <QCoreApplication>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static constexpr qint64 most = 1 << 30; // bytes for one picture in memory. That is about 268 megapixels.

static std::unique_ptr<QFile> opened(const QByteArray &file)
{
    auto f = std::make_unique<QFile>();
    const int fd = open(file.constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return nullptr;
    if (!f->open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        close(fd);
        return nullptr;
    }
    return f;
}

// The name that Qt has for the format of a file, from its first bytes. Nothing for rare ones.
static QByteArray formatOf(const QByteArray &begin)
{
    if (begin.mid(4, 4) == "ftyp") {
        QByteArray format;
        for (qsizetype i = 8; i + 4 <= begin.size() && format != "avif"; i += 4) // the main brand, a number, and other brands
            if (const QByteArray brand = begin.mid(i, 4); brand.startsWith("avi"))
                format = "avif";
            else if (brand.startsWith("he") || brand == "mif1" || brand == "msf1")
                format = "heic";
        return format;
    }
    if (begin.startsWith("RIFF") && begin.mid(8, 4) == "WEBP")
        return "webp";
    if (begin.startsWith("\xff\x0a") || begin.mid(4, 4) == "JXL ")
        return "jxl";
    static constexpr std::pair<QByteArrayView, const char *> starts[] = {
        {"\xff\xd8\xff", "jpeg"}, {"\x89PNG", "png"}, {"GIF8", "gif"}, {"BM", "bmp"}, {QByteArrayView("II*\0", 4), "tiff"}, {QByteArrayView("MM\0*", 4), "tiff"},
    };
    for (const auto &[start, format] : starts)
        if (begin.startsWith(start))
            return format;
    return {};
}

// Many files have the ending of another format, so only the content counts. If Qt has to find out the format alone, it loads the code for
// all of them. It has to for TIFF, because raw photos of cameras begin in the same way.
static std::unique_ptr<QImageReader> readerFor(QFile *file)
{
    const QByteArray format = formatOf(file->peek(64));
    const bool sure = !format.isEmpty() && format != "tiff";
    auto r = std::make_unique<QImageReader>(file, sure ? format : QByteArray());
    r->setDecideFormatFromContent(!sure);
    return r;
}

QImage Reader::forScreen(QImage i)
{
    const QImage::Format wanted = i.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32;
    const QColorSpace own = i.colorSpace();
    if (own.isValid() && own != QColorSpace(QColorSpace::SRgb))
        i = i.convertedToColorSpace(QColorSpace(QColorSpace::SRgb));
    i.convertTo(wanted);
    i.setDevicePixelRatio(1);
    return i;
}

// --- moving pictures ---

Film::Film(const QByteArray &file) : m_name(file) {}

bool Film::moves()
{
    if (!m_reader) {
        m_file = opened(m_name);
        if (!m_file)
            return false;
        m_reader = readerFor(m_file.get());
        m_reader->setAutoTransform(true);
        m_again = m_reader->loopCount();
    }
    return m_reader->supportsAnimation() && m_reader->imageCount() != 1;
}

Film::Frame Film::next()
{
    if (!m_reader && !moves())
        return {};
    QImage i = m_reader->read();
    if (i.isNull() && m_again) { // from the beginning
        m_again = qMax(-1, m_again - 1);
        const int left = m_again;
        m_reader.reset();
        if (moves())
            i = m_reader->read();
        m_again = left;
    }
    if (i.isNull())
        return {};
    // Very short times mean that nobody has thought about it. Browsers show such pictures for a tenth of a second.
    const int time = m_reader->nextImageDelay();
    i = Reader::forScreen(i);
    if (const int t = turns & 3)
        i = i.transformed(QTransform().rotate(90 * t));
    return {i, time <= 10 ? 100 : time};
}

// --- one file ---

std::pair<qint64, qint64> Picture::stateOf(const QByteArray &file)
{
    struct stat s;
    if (stat(file.constData(), &s))
        return {-1, 0};
    return {s.st_size, s.st_mtim.tv_sec * 1000000000LL + s.st_mtim.tv_nsec};
}

static QString tr(const char *text) { return QCoreApplication::translate("Picture", text); }

static QString troubleOf(int error)
{
    if (error == EACCES || error == EPERM)
        return tr("Photo Viewer can't open this picture because you don't have the correct permissions to access the file location.");
    if (error == ENOENT || error == ENOTDIR)
        return tr("Photo Viewer can't open this picture because the picture is deleted, or isn't in a location that is available.");
    return tr("Photo Viewer can't open this picture.") + QStringLiteral("\n\n") + QString::fromLocal8Bit(std::strerror(error));
}

// The package that is missing for this format. Nothing if it is another problem.
static QString missingFor(const QByteArray &format, bool known)
{
    const bool old = format == "webp" || format == "tiff", heic = format == "heic";
    if (known ? !heic : !old && !heic && format != "avif" && format != "jxl")
        return {};
    QFile release(QStringLiteral("/etc/os-release"));
    QByteArray system; // such as "cachyos arch"
    if (release.open(QIODevice::ReadOnly))
        for (const QByteArray &line : release.readAll().split('\n'))
            if (line.startsWith("ID=") || line.startsWith("ID_LIKE="))
                system += line.mid(line.indexOf('=') + 1).replace('"', "") + ' ';
    if (system.contains("debian"))
        return old ? QStringLiteral("qt6-image-formats-plugins") : known ? QString() : QStringLiteral("kimageformat6-plugins");
    if (system.contains("arch"))
        return old ? QStringLiteral("qt6-imageformats") : format == "avif" ? QStringLiteral("libavif") : format == "jxl" ? QStringLiteral("libjxl") : QStringLiteral("libheif");
    const bool fedora = system.contains("fedora");
    if (!fedora && !system.contains("suse"))
        return {};
    if (old)
        return fedora ? QStringLiteral("qt6-qtimageformats") : QStringLiteral("qt6-imageformats");
    if (!heic)
        return QStringLiteral("kf6-kimageformats");
    // These systems do not have the decoder for iPhone photos, but others offer it for them.
    if (known && (QFile::exists(QStringLiteral("/usr/lib64/libheif/libheif-libde265.so")) || QFile::exists(QStringLiteral("/usr/libexec/libheif/libheif-libde265.so"))))
        return {};
    return fedora ? QStringLiteral("libheif-freeworld (RPM Fusion)") : QStringLiteral("libheif-HEIF (Packman)");
}

Picture Reader::read(const QByteArray &file, const QSize &room)
{
    Picture p;
    p.file = file;
    std::tie(p.bytes, p.changed) = Picture::stateOf(file);
    const auto f = opened(file);
    if (!f) {
        p.trouble = troubleOf(errno);
        return p;
    }
    if (!p.bytes) {
        p.trouble = tr("Photo Viewer can't open this picture because the file is empty.");
        return p;
    }
    const QByteArray format = formatOf(f->peek(64));
    const bool jpeg = format == "jpeg";
    const auto reader = readerFor(f.get());
    QImageReader &r = *reader;
    const int direction = jpeg ? Turn::direction(f->peek(1 << 18)) : 1;
    r.setAutoTransform(!jpeg);
    if (const QSize size = r.size(); size.isValid() && qint64(size.width()) * size.height() * 4 > most) {
        p.trouble = tr("Photo Viewer can't open this picture because it is too large: %1 × %2 pixels.").arg(size.width()).arg(size.height());
        return p;
    }
    const bool known = r.canRead();
    p.format = r.format();
    const bool moving = r.supportsAnimation();
    QImage i = r.read();
    if (i.isNull()) {
        if (const QString package = missingFor(format, known); !package.isEmpty())
            p.trouble = tr("Photo Viewer can't open this picture because the code for its format is not installed. This package brings it: %1").arg(package);
        else
            p.trouble = known ? tr("Photo Viewer can't open this picture because the file appears to be damaged, corrupted, or is too large.")
                          : tr("Photo Viewer can't open this picture because it doesn't support this file format.");
        return p;
    }
    p.image = forScreen(Turn::upright(i, direction));
    if (moving) {
        auto film = std::make_shared<Film>(file);
        if (film->moves())
            p.film = film;
    }
    if (!p.film)
        p.copy = View::copyFor(p.image, room);
    return p;
}

// --- one after another ---

Reader::Reader(QObject *parent) : QObject(parent) { m_pool.setMaxThreadCount(3); }

Reader::~Reader()
{
    for (const Entry &e : std::as_const(m_all))
        *e.wanted = false;
    m_pool.waitForDone();
}

void Reader::start(const QByteArray &file, int priority)
{
    const auto wanted = std::make_shared<std::atomic<bool>>(true);
    m_all.insert(file, {wanted, {}});
    m_pool.start([this, file, wanted, room = m_room, work = m_work.value(file)] {
        if (!*wanted)
            return;
        if (work.valid())
            work.wait();
        const Picture p = read(file, room);
        QMetaObject::invokeMethod(this, [this, p, wanted] {
            const auto e = m_all.find(p.file);
            if (e == m_all.end() || e->wanted != wanted) // It has changed meanwhile, or nobody needs it any more.
                return;
            e->picture = p;
            if (p.file == m_wanted)
                Q_EMIT ready(p);
        });
    }, priority);
}

void Reader::tidy()
{
    for (auto e = m_all.begin(); e != m_all.end();) {
        if (e.key() == m_wanted || e.key() == m_before || e.key() == m_next) {
            ++e;
            continue;
        }
        *e->wanted = false;
        e = m_all.erase(e);
    }
}

void Reader::want(const QByteArray &file)
{
    if (file != m_wanted)
        m_before = std::exchange(m_wanted, file);
    tidy();
    if (file.isEmpty())
        return;
    const auto e = m_all.constFind(file);
    if (e == m_all.constEnd())
        start(file, 1);
    else if (!e->picture.file.isEmpty())
        Q_EMIT ready(e->picture);
}

void Reader::prepare(const QByteArray &file)
{
    m_next = file;
    tidy();
    // Three large photos would take too much memory.
    const auto size = [this](const QByteArray &f) { return m_all.value(f).picture.image.sizeInBytes(); };
    if (size(m_wanted) + size(m_before) > 250 << 20 && m_before != m_next)
        m_all.remove(m_before);
    if (!file.isEmpty() && !m_all.contains(file) && size(m_wanted) < 200 << 20)
        start(file, 0);
}

void Reader::forget(const QByteArray &file)
{
    if (const auto e = m_all.constFind(file); e != m_all.constEnd())
        *e->wanted = false;
    m_all.remove(file);
}

void Reader::keep(const Picture &picture)
{
    if (const auto e = m_all.find(picture.file); e != m_all.end() && !e->picture.file.isEmpty())
        e->picture = picture;
}
