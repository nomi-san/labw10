// SPDX-License-Identifier: GPL-2.0-or-later
#include "pictures.h"
#include "common/thumbs.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>

static constexpr int side = 1024;

// Only JPEG files can be read in a smaller size right away. SVG ones have no pixels.
static bool isLarge(const QString &file)
{
    QImageReader r(file);
    if (!r.canRead() || r.format().startsWith("svg"))
        return false;
    const QSize s = r.size();
    return r.format() == "jpeg" ? QFileInfo(file).size() > 6 << 20 : !s.isValid() || s.width() * s.height() > 3'000'000;
}

static QImage copyOf(const QString &file)
{
    return Thumbs::read(Thumbs::nameOf(QFile::encodeName(file), side), QFileInfo(file).lastModified().toSecsSinceEpoch());
}

Pictures *Pictures::instance()
{
    static auto *p = new Pictures;
    return p;
}

Pictures::Pictures()
{
    const auto next = [this] {
        const QString file = m_wanted.takeFirst();
        if (copyOf(file).isNull())
            m_never << file;
        make();
        Q_EMIT arrived();
    };
    connect(&m_maker, &QProcess::finished, this, next);
    connect(&m_maker, &QProcess::errorOccurred, this, [next](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            next();
    });
}

QPixmap Pictures::of(const Backdrop::Scene &scene, const QSize &screen, const QSize &size)
{
    QImage copy;
    if (!scene.file.isEmpty() && !m_never.contains(scene.file) && isLarge(scene.file)) {
        copy = copyOf(scene.file);
        if (copy.isNull()) {
            if (!m_wanted.contains(scene.file))
                m_wanted << scene.file;
            make();
            return {};
        }
    }
    return QPixmap::fromImage(Backdrop::paint(scene, screen, QRect({}, screen), double(size.width()) / screen.width(), copy).scaled(size));
}

void Pictures::make()
{
    if (!m_wanted.isEmpty() && m_maker.state() == QProcess::NotRunning)
        m_maker.start(Thumbs::maker(), {QString::number(side), QString::fromLatin1(QFile::encodeName(m_wanted.first()).toPercentEncoding("/"))});
}
