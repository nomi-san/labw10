// SPDX-License-Identifier: GPL-2.0-or-later
#include "data.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QLocale>
#include <QPainter>
#include <QPixmapCache>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

namespace Labw10 {

QString expanded(const QString &path) { return path.startsWith(u"~/") ? QDir::homePath() + path.mid(1) : path; }

QString typed(QString text)
{
    text = text == u"~" ? QDir::homePath() : expanded(text);
    static const QRegularExpression variable(QStringLiteral("\\$(?:\\{(\\w+)\\}|(\\w+))"));
    for (auto m = variable.match(text); m.hasMatch(); m = variable.match(text, m.capturedStart() + 1))
        if (const QString name = m.captured(1) + m.captured(2); qEnvironmentVariableIsSet(name.toLatin1()))
            text.replace(m.capturedStart(), m.capturedLength(), qEnvironmentVariable(name.toLatin1()));
    return text;
}

QString dataPath(const QString &name)
{
    static const QString root = qEnvironmentVariable("LABW10_DATA", QStringLiteral(LABW10_DATA_DIR));
    return name.isEmpty() ? root : root + u'/' + name;
}

QSettings &settings()
{
    static QSettings s(qEnvironmentVariable("LABW10_SETTINGS",
                                            QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/labw10/labw10.conf")),
                       QSettings::IniFormat);
    return s;
}

QString fontName()
{
    const QString name = settings().value(QStringLiteral("font")).toString().trimmed();
    return name.isEmpty() ? QStringLiteral("Selawik") : name;
}

static bool greyText = false;
void setGreyText(bool on) { greyText = on; }

QPalette palette()
{
    QPalette p;
    const QColor face(0xf0, 0xf0, 0xf0), grey(0x6d, 0x6d, 0x6d);
    const QColor accent = Labw10::accent();
    p.setColor(QPalette::WindowText, Qt::black);
    p.setColor(QPalette::Text, Qt::black);
    p.setColor(QPalette::ButtonText, Qt::black);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Window, face);
    p.setColor(QPalette::Button, face);
    p.setColor(QPalette::Base, Qt::white);
    p.setColor(QPalette::AlternateBase, QColor(0xf5, 0xf5, 0xf5));
    p.setColor(QPalette::Light, Qt::white);
    p.setColor(QPalette::Midlight, QColor(0xe3, 0xe3, 0xe3));
    p.setColor(QPalette::Mid, QColor(0xa0, 0xa0, 0xa0));
    p.setColor(QPalette::Dark, QColor(0xa0, 0xa0, 0xa0));
    p.setColor(QPalette::Shadow, QColor(0x69, 0x69, 0x69));
    p.setColor(QPalette::Highlight, accent);
    p.setColor(QPalette::HighlightedText, Qt::white);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    p.setColor(QPalette::Accent, accent);
#endif
    p.setColor(QPalette::Link, QColor(0x00, 0x66, 0xcc));
    p.setColor(QPalette::LinkVisited, QColor(0x80, 0x00, 0x80));
    p.setColor(QPalette::ToolTipBase, Qt::white);
    p.setColor(QPalette::ToolTipText, QColor(0x57, 0x57, 0x57));
    p.setColor(QPalette::PlaceholderText, grey);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::HighlightedText})
        p.setColor(QPalette::Disabled, role, grey);
    p.setColor(QPalette::Disabled, QPalette::Base, face);
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor(0xcc, 0xcc, 0xcc));
    // a selection in a window without focus stays visible but turns grey
    p.setColor(QPalette::Inactive, QPalette::Highlight, face);
    p.setColor(QPalette::Inactive, QPalette::HighlightedText, Qt::black);
    return p;
}

QFont uiFont(qreal points, int weight)
{
    // The light and semilight weights of Selawik and Segoe UI are separate families
    const QString suffix = weight < (QFont::Light + QFont::Normal) / 2 ? QStringLiteral(" Light") : weight < QFont::Normal ? QStringLiteral(" Semilight") : QString();
    QStringList families;
    for (const QString &name : {fontName(), QStringLiteral("Selawik")}) {
        families << name + suffix;
        if (!suffix.isEmpty())
            families << name;
    }
    families.removeDuplicates();
    // not a plain QFont: that asks for the font of the program, which our platform theme takes from here
    QFont f(families.constFirst());
    f.setFamilies(families << QStringLiteral("Open Sans") << QStringLiteral("Noto Sans"));
    f.setPointSizeF(points);
    if (greyText)
        f.setStyleStrategy(QFont::NoSubpixelAntialias);
    if (weight >= QFont::Normal)
        f.setWeight(QFont::Weight(weight));
    return f;
}

QString lockTime(const QDateTime &now)
{
    static const QRegularExpression half(QStringLiteral("\\s*\\b[aA][pP]?\\b\\s*"));
    const QString format = settings().value(QStringLiteral("clock/time"), QStringLiteral("h:mm AP")).toString();
    return format.contains(half) ? now.toString(QString(format).replace(half, QStringLiteral("|AP"))).section(u'|', 0, 0) : now.toString(format);
}

QString dateAndTime(const QDateTime &when)
{
    return when.toString(settings().value(QStringLiteral("clock/date"), QStringLiteral("M/d/yy")).toString()) + u' ' + when.toString(settings().value(QStringLiteral("clock/time"), QStringLiteral("h:mm AP")).toString());
}

QString inBytes(qint64 bytes)
{
    if (bytes < 1000)
        return bytes == 1 ? QObject::tr("1 byte") : QObject::tr("%1 bytes").arg(bytes);
    double n = bytes;
    int unit = -1;
    while (n >= 1000 && unit < 4) {
        n /= 1024;
        ++unit;
    }
    const int digits = n >= 100 ? 0 : n >= 10 ? 1 : 2, whole = digits == 0 ? 1 : digits == 1 ? 10 : 100; // Windows shows three and leaves out the rest
    return QLocale().toString(double(qint64(n * whole)) / whole, 'f', digits) + u' ' + QStringLiteral("KMGTP").at(unit) + u'B';
}

// Without the Windows symbols, similar ones from the icon theme are used.
static QImage standIn(const QString &name, int size)
{
    static const QHash<QString, QString> names = {
        {QStringLiteral("menu"), QStringLiteral("application-menu")}, {QStringLiteral("search"), QStringLiteral("search")},
        {QStringLiteral("settings"), QStringLiteral("configure")}, {QStringLiteral("power"), QStringLiteral("system-shutdown")},
        {QStringLiteral("user"), QStringLiteral("user")}, {QStringLiteral("download"), QStringLiteral("download")},
        {QStringLiteral("explorer"), QStringLiteral("folder-symbolic")}, {QStringLiteral("chevron-up"), QStringLiteral("arrow-up")},
        {QStringLiteral("chevron-down"), QStringLiteral("arrow-down")}, {QStringLiteral("chevron-left"), QStringLiteral("arrow-left")},
        {QStringLiteral("chevron-right"), QStringLiteral("arrow-right")}, {QStringLiteral("chevron-right-bold"), QStringLiteral("arrow-right")}, {QStringLiteral("close"), QStringLiteral("window-close-symbolic")},
        {QStringLiteral("cancel"), QStringLiteral("window-close-symbolic")}, {QStringLiteral("check"), QStringLiteral("checkmark")},
        {QStringLiteral("gear"), QStringLiteral("configure")}, {QStringLiteral("accept"), QStringLiteral("checkmark")},
        {QStringLiteral("pin"), QStringLiteral("window-pin")}, {QStringLiteral("unpin"), QStringLiteral("window-unpin")},
        {QStringLiteral("lock"), QStringLiteral("system-lock-screen")}, {QStringLiteral("signout"), QStringLiteral("system-log-out")},
        {QStringLiteral("sleep"), QStringLiteral("system-suspend")}, {QStringLiteral("restart"), QStringLiteral("system-reboot")},
        {QStringLiteral("run"), QStringLiteral("window-new")}, {QStringLiteral("speaker"), QStringLiteral("audio-speakers-symbolic")},
        {QStringLiteral("volume-mute"), QStringLiteral("audio-volume-muted")}, {QStringLiteral("volume-0"), QStringLiteral("audio-volume-low")},
        {QStringLiteral("volume-1"), QStringLiteral("audio-volume-low")}, {QStringLiteral("volume-2"), QStringLiteral("audio-volume-medium")},
        {QStringLiteral("volume-3"), QStringLiteral("audio-volume-high")}, {QStringLiteral("wifi-4"), QStringLiteral("network-wireless-signal-excellent")},
        {QStringLiteral("wifi-3"), QStringLiteral("network-wireless-signal-good")}, {QStringLiteral("wifi-2"), QStringLiteral("network-wireless-signal-ok")},
        {QStringLiteral("wifi-1"), QStringLiteral("network-wireless-signal-weak")}, {QStringLiteral("wifi-0"), QStringLiteral("network-wireless-signal-none")},
        {QStringLiteral("ethernet"), QStringLiteral("network-wired")}, {QStringLiteral("no-network"), QStringLiteral("network-disconnect")},
        {QStringLiteral("arrow-right"), QStringLiteral("go-next")}, {QStringLiteral("reveal"), QStringLiteral("view-visible")},
        {QStringLiteral("bluetooth"), QStringLiteral("network-bluetooth")}, {QStringLiteral("brightness"), QStringLiteral("brightness-high")},
        {QStringLiteral("brightness-low"), QStringLiteral("brightness-low")}, {QStringLiteral("mouse"), QStringLiteral("input-mouse")},
        {QStringLiteral("keyboard"), QStringLiteral("input-keyboard")}, {QStringLiteral("phone"), QStringLiteral("smartphone")},
        {QStringLiteral("gamepad"), QStringLiteral("input-gaming")}, {QStringLiteral("computer"), QStringLiteral("computer-laptop")},
        {QStringLiteral("add"), QStringLiteral("list-add")}, {QStringLiteral("arrow-left"), QStringLiteral("go-previous")},
        {QStringLiteral("minimize"), QStringLiteral("window-minimize")}, {QStringLiteral("maximize"), QStringLiteral("window-maximize")},
        {QStringLiteral("restore"), QStringLiteral("window-restore")}, {QStringLiteral("home"), QStringLiteral("go-home")},
        {QStringLiteral("system"), QStringLiteral("computer-laptop-symbolic")}, {QStringLiteral("personalization"), QStringLiteral("draw-brush")},
        {QStringLiteral("ease"), QStringLiteral("preferences-desktop-accessibility-symbolic")}, {QStringLiteral("effects"), QStringLiteral("tools-wizard")},
        {QStringLiteral("update"), QStringLiteral("view-refresh")}, {QStringLiteral("display"), QStringLiteral("computer-symbolic")},
        {QStringLiteral("background"), QStringLiteral("view-preview")}, {QStringLiteral("colors"), QStringLiteral("color-management")},
        {QStringLiteral("lockscreen"), QStringLiteral("system-lock-screen")}, {QStringLiteral("fonts"), QStringLiteral("font")},
        {QStringLiteral("start"), QStringLiteral("view-grid")}, {QStringLiteral("taskbar"), QStringLiteral("user-desktop-symbolic")},
        {QStringLiteral("activation"), QStringLiteral("dialog-ok")}, {QStringLiteral("help"), QStringLiteral("help-contents")}, {QStringLiteral("document"), QStringLiteral("text-x-generic")},
        {QStringLiteral("laptop-battery"), QStringLiteral("battery-070-symbolic")}, {QStringLiteral("leaf"), QStringLiteral("battery-profile-powersave-symbolic")}, {QStringLiteral("lightning"), QStringLiteral("battery-profile-performance-symbolic")},
        {QStringLiteral("night-light"), QStringLiteral("night-light-symbolic")}, {QStringLiteral("saver"), QStringLiteral("battery-profile-powersave-symbolic")}, {QStringLiteral("project"), QStringLiteral("video-display")},
        {QStringLiteral("laptop-on"), QStringLiteral("computer-laptop-symbolic")}, {QStringLiteral("monitor-on"), QStringLiteral("computer-symbolic")},
        {QStringLiteral("monitor-more"), QStringLiteral("computer-symbolic")}, {QStringLiteral("monitor-off"), QStringLiteral("computer-symbolic")},
        {QStringLiteral("music"), QStringLiteral("folder-music-symbolic")}, {QStringLiteral("picture"), QStringLiteral("folder-pictures-symbolic")},
        {QStringLiteral("video"), QStringLiteral("folder-videos-symbolic")}, {QStringLiteral("personal-folder"), QStringLiteral("user-home-symbolic")},
        {QStringLiteral("all-apps"), QStringLiteral("view-list-details")}, {QStringLiteral("folder"), QStringLiteral("folder-symbolic")},
        {QStringLiteral("clock"), QStringLiteral("clock")}, {QStringLiteral("globe"), QStringLiteral("globe")}, {QStringLiteral("notes"), QStringLiteral("dialog-messages")},
        {QStringLiteral("snip-rectangle"), QStringLiteral("select-rectangular")}, {QStringLiteral("snip-freeform"), QStringLiteral("edit-select-lasso")},
        {QStringLiteral("snip-window"), QStringLiteral("window-symbolic")}, {QStringLiteral("snip-close"), QStringLiteral("window-close-symbolic")},
        {QStringLiteral("fit"), QStringLiteral("zoom-fit-best")}, {QStringLiteral("minus"), QStringLiteral("list-remove")},
        {QStringLiteral("fullscreen"), QStringLiteral("view-fullscreen")}, {QStringLiteral("fullscreen-end"), QStringLiteral("view-restore")},
        {QStringLiteral("rotate"), QStringLiteral("object-rotate-right")}, {QStringLiteral("edit"), QStringLiteral("document-edit-symbolic")},
        {QStringLiteral("undo"), QStringLiteral("edit-undo-symbolic")}, {QStringLiteral("redo"), QStringLiteral("edit-redo-symbolic")},
        {QStringLiteral("pen"), QStringLiteral("draw-freehand")}, {QStringLiteral("highlighter"), QStringLiteral("draw-highlight")},
        {QStringLiteral("eraser"), QStringLiteral("draw-eraser")}, {QStringLiteral("crop"), QStringLiteral("transform-crop")},
        {QStringLiteral("copy"), QStringLiteral("edit-copy-symbolic")}, {QStringLiteral("save"), QStringLiteral("document-save-symbolic")},
        {QStringLiteral("clipboard"), QStringLiteral("edit-paste-symbolic")}, {QStringLiteral("clipboard-smile"), QStringLiteral("labw10-clipboard")},
        {QStringLiteral("pinned"), QStringLiteral("window-pin")},
    };
    QString icon = names.value(name);
    if (name.startsWith(u"battery-")) // battery-7, battery-charging-7 and battery-saver-7 to battery-070, battery-070-charging and battery-070-profile-powersave
        icon = QStringLiteral("battery-%1%2").arg(name.section(u'-', -1).toInt() * 10, 3, 10, QLatin1Char('0'))
                   .arg(name.contains(u"charging") ? QStringLiteral("-charging") : name.contains(u"saver") ? QStringLiteral("-profile-powersave") : QString());
    const int drawn = name == u"gear" ? size * 3 / 4 : size; // Windows' gear does not fill its picture
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QImage i = QIcon::fromTheme(icon).pixmap(QSize(drawn, drawn), 1.0).toImage();
#else
    const QImage i = QIcon::fromTheme(icon).pixmap(drawn).toImage();
#endif
    if (drawn == size || i.isNull())
        return i;
    QImage framed(size, size, QImage::Format_ARGB32_Premultiplied);
    framed.fill(Qt::transparent);
    QPainter(&framed).drawImage((size - i.width()) / 2, (size - i.height()) / 2, i);
    return framed;
}

QPixmap symbol(const QString &name, int size, const QColor &color, qreal dpr)
{
    const QString key = QStringLiteral("labw10sym/%1/%2/%3/%4").arg(name).arg(size).arg(color.rgba(), 0, 16).arg(dpr);
    QPixmap pm;
    if (QPixmapCache::find(key, &pm))
        return pm;

    // the nearest stored size that is large enough, or else the largest one
    static constexpr int sizes[] = {10, 12, 13, 15, 16, 18, 20, 24, 25, 28, 30, 32, 36, 40, 45, 48, 60, 64, 72, 80, 96, 100, 125, 128, 150, 200};
    const auto file = [&name](int s) { return dataPath(QStringLiteral("glyphs/%1-%2.png").arg(name).arg(s)); };
    const int want = qRound(size * dpr);
    QImage mask;
    // For a file that is not there, Qt would load the code for all formats, which takes 30 ms and some MB.
    const auto load = [&](int s) { return QFile::exists(file(s)) && mask.load(file(s)); };
    for (int s : sizes)
        if (s >= want && load(s))
            break;
    for (auto s = std::rbegin(sizes); mask.isNull() && s != std::rend(sizes); ++s)
        load(*s);
    if (mask.isNull())
        mask = standIn(name, want);
    if (mask.isNull())
        return {};
    if (mask.width() != want)
        mask = mask.scaled(want, want, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    mask = mask.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter p(&mask);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(mask.rect(), color);
    p.end();
    pm = QPixmap::fromImage(mask);
    pm.setDevicePixelRatio(dpr);
    QPixmapCache::insert(key, pm);
    return pm;
}

} // namespace Labw10
