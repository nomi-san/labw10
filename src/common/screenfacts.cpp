// SPDX-License-Identifier: GPL-2.0-or-later
#include "screenfacts.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

static QString tr(const char *text) { return QCoreApplication::translate("display", text); }

static const QString root = QStringLiteral("/sys/class/drm/");

static QByteArray contents(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// The kernel names a screen after its plug, such as eDP-1 and HDMI-A-1.
static QString plugOf(const QString &screen)
{
    const QString kind = screen.section(u'-', 0, 0);
    if (kind == u"eDP" || kind == u"LVDS" || kind == u"DSI" || kind == u"DPI")
        return tr("Built-in (%1)").arg(kind);
    return kind == u"DP" ? QStringLiteral("DisplayPort") : kind;
}

ScreenFacts::ScreenFacts(const ScreenInfo &s)
{
    const QString own = QDir(root).entryList({QStringLiteral("card*-") + s.name}).value(0);
    if (!own.isEmpty()) {
        plug = plugOf(s.name);
        card = root + own.section(u'-', 0, 0) + QStringLiteral("/device");
        read(contents(root + own + QStringLiteral("/edid")));
        ask(own.section(u'-', 0, 0), contents(root + own + QStringLiteral("/connector_id")).trimmed().toUInt());
        // Through HDMI some drivers send another format without telling anybody.
        if (!plug.startsWith(u"HDMI") && plug != u"VGA")
            format = QStringLiteral("RGB");
    } else if (s.isVirtual()) {
        name = tr("Virtual display");
        depth = 8;
        format = QStringLiteral("RGB");
    }
    if (name.isEmpty() && !s.model.startsWith(u"0x") && s.model != u"Unknown") // labwc gives a number if there is no name
        name = s.model;
    if (name.isEmpty())
        name = s.isBuiltIn() ? tr("Built-in display") : tr("Generic monitor");
}

void ScreenFacts::read(const QByteArray &edid)
{
    if (edid.size() < 128 || !edid.startsWith(QByteArrayLiteral("\x00\xff\xff\xff\xff\xff\xff\x00")))
        return;
    const auto at = [&edid](int i) { return uchar(edid[i]); };
    if (at(17))
        year = 1990 + at(17);
    if (at(18) == 1 && at(19) >= 4 && at(20) & 0x80) {
        static constexpr int bits[] = {0, 6, 8, 10, 12, 14, 16, 0};
        depth = bits[at(20) >> 4 & 7];
    }
    QString panel;
    for (int i : {54, 72, 90, 108}) {
        if (at(i) || at(i + 1) || (at(i + 3) != 0xfc && at(i + 3) != 0xfe)) // not a text
            continue;
        const QByteArray text = edid.mid(i + 5, 13).split('\n').first().trimmed();
        if (text.size() < 3 || std::any_of(text.cbegin(), text.cend(), [](char c) { return c < ' ' || c > '~'; }))
            continue;
        (at(i + 3) == 0xfc ? name : panel) = QString::fromLatin1(text);
    }
    if (name.isEmpty())
        name = panel;
}

namespace {
// The driver of a graphics card. It answers every program of the user who sits at the computer.
class Driver
{
public:
    explicit Driver(const QString &card) : m_file(::open(QFile::encodeName(QStringLiteral("/dev/dri/") + card).constData(), O_RDWR | O_CLOEXEC))
    {
        ::ioctl(m_file, DRM_IOCTL_DROP_MASTER, 0); // a card that nobody uses belongs to the first who opens it
    }
    ~Driver()
    {
        if (m_file >= 0)
            ::close(m_file);
    }
    Q_DISABLE_COPY(Driver)

    template<class T> bool ask(unsigned long what, T &about) const
    {
        int answer;
        do
            answer = ::ioctl(m_file, what, &about);
        while (answer == -1 && (errno == EINTR || errno == EAGAIN));
        return answer == 0;
    }

    QHash<QByteArray, quint64> properties(quint32 of, quint32 kind) const
    {
        QHash<QByteArray, quint64> found;
        drm_mode_obj_get_properties all{};
        all.obj_id = of;
        all.obj_type = kind;
        if (!ask(DRM_IOCTL_MODE_OBJ_GETPROPERTIES, all)) // only counts them
            return found;
        QList<quint32> ids(all.count_props);
        QList<quint64> values(all.count_props);
        all.props_ptr = quintptr(ids.data());
        all.prop_values_ptr = quintptr(values.data());
        if (!ask(DRM_IOCTL_MODE_OBJ_GETPROPERTIES, all))
            return found;
        for (qsizetype i = 0; i < ids.size(); ++i) {
            drm_mode_get_property p{};
            p.prop_id = ids[i];
            if (ask(DRM_IOCTL_MODE_GETPROPERTY, p))
                found.insert(QByteArray(p.name, qstrnlen(p.name, sizeof p.name)), values[i]);
        }
        return found;
    }

private:
    const int m_file;
};
} // namespace

static int bitsOf(quint32 format)
{
    switch (format) {
    case DRM_FORMAT_XRGB8888: case DRM_FORMAT_ARGB8888: case DRM_FORMAT_XBGR8888: case DRM_FORMAT_ABGR8888:
        return 8;
    case DRM_FORMAT_XRGB2101010: case DRM_FORMAT_ARGB2101010: case DRM_FORMAT_XBGR2101010: case DRM_FORMAT_ABGR2101010:
        return 10;
    case DRM_FORMAT_XRGB16161616F: case DRM_FORMAT_ARGB16161616F: case DRM_FORMAT_XBGR16161616F: case DRM_FORMAT_ABGR16161616F:
        return 16;
    }
    return 0;
}

void ScreenFacts::ask(const QString &card, quint32 connector)
{
    const int panel = std::exchange(depth, 0); // what the monitor can show at best
    const Driver driver(card);
    const auto known = driver.properties(connector, DRM_MODE_OBJECT_CONNECTOR);
    hdr = known.value("HDR_OUTPUT_METADATA");
    if (const auto v = known.constFind("vrr_capable"); v != known.cend())
        varies = *v != 0;

    drm_mode_modeinfo unused;
    drm_mode_get_connector c{};
    c.connector_id = connector;
    c.count_modes = 1; // with 0 the driver would ask the monitor again, which takes long
    c.modes_ptr = quintptr(&unused);
    drm_mode_get_encoder e{};
    if (driver.ask(DRM_IOCTL_MODE_GETCONNECTOR, c))
        e.encoder_id = c.encoder_id;
    drm_mode_crtc shown{};
    if (e.encoder_id && driver.ask(DRM_IOCTL_MODE_GETENCODER, e))
        shown.crtc_id = e.crtc_id;
    if (!shown.crtc_id || !driver.ask(DRM_IOCTL_MODE_GETCRTC, shown) || !shown.mode_valid)
        return; // it is off
    signal = {shown.mode.hdisplay, shown.mode.vdisplay};
    drm_mode_fb_cmd2 picture{};
    picture.fb_id = shown.fb_id;
    if (!picture.fb_id || !driver.ask(DRM_IOCTL_MODE_GETFB2, picture))
        return;
    depth = bitsOf(picture.pixel_format);
    for (int limit : {panel, int(known.value("max bpc"))}) // of the monitor and of the cable
        if (depth && limit)
            depth = qMin(depth, limit);
}

static bool cardCanTint(const QString &card)
{
    const Driver driver(card);
    drm_mode_card_res all{};
    if (!driver.ask(DRM_IOCTL_MODE_GETRESOURCES, all) || !all.count_crtcs) // only counts them
        return false;
    QList<quint32> parts(all.count_crtcs); // that send pictures to screens
    all = {};
    all.count_crtcs = quint32(parts.size());
    all.crtc_id_ptr = quintptr(parts.data());
    if (!driver.ask(DRM_IOCTL_MODE_GETRESOURCES, all))
        return false;
    if (driver.properties(parts.first(), DRM_MODE_OBJECT_CRTC).contains("GAMMA_LUT"))
        return true;
    const QString name = QFileInfo(root + card + QStringLiteral("/device/driver")).symLinkTarget();
    return name.endsWith(u"/radeon") || name.endsWith(u"/amdgpu"); // old cards can do it without saying so
}

bool Labw10::canTint(const QString &screen)
{
    static QHash<QString, bool> known; // of each card
    for (const QString &c : QDir(root).entryList({screen.isEmpty() ? QStringLiteral("card*-*") : QStringLiteral("card*-") + screen})) {
        if (contents(root + c + QStringLiteral("/status")).trimmed() != "connected")
            continue;
        const QString card = c.section(u'-', 0, 0);
        if (!known.contains(card))
            known.insert(card, cardCanTint(card));
        if (known.value(card))
            return true;
    }
    return false;
}
