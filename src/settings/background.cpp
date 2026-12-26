// SPDX-License-Identifier: GPL-2.0-or-later
// The desktop background: a picture, a colour or a slideshow
#include "colorpicker.h"
#include "common/backdrop.h"
#include "common/battery.h"
#include "common/data.h"
#include "common/spotlight.h"
#include "page.h"
#include "pages.h"
#include "preview.h"
#include "store.h"
#include "tiles.h"

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QStandardPaths>

namespace {
constexpr QRgb plain[] = {0xff8c00, 0xe81123, 0xd13438, 0xc30052, 0xbf0077, 0x9a0089, 0x881798, 0x744da9, 0x10893e, 0x107c10, 0x018574, 0x2d7d9a,
                                0x0063b1, 0x6b69d6, 0x8e8cd8, 0x8764b8, 0x038387, 0x486860, 0x525e54, 0x7e735f, 0x4c4a48, 0x515c6b, 0x4a5459, 0x000000};
const QString shell = QStringLiteral("org.labw10.Shell");

class BackgroundPage : public Page
{
    Q_OBJECT
public:
    BackgroundPage()
    {
        m_preview = add(new DesktopPreview(false), 0);
        m_kind = add(new Combo(tr("Background")), 48);
        m_kind->setItems({tr("Picture"), tr("Solid color"), tr("Slideshow"), tr("Spotlight")}, 0);
        connect(m_kind, &Combo::chosen, this, [](int i) { Store::set(QStringLiteral("background/kind"), kinds[i]); });

        m_picture << add(new Text(tr("Choose your picture")), 28);
        m_pictures = add(new PictureTiles(tr("Choose your picture")), 8);
        auto *browse = add(new Button(tr("Browse")), 8);
        m_picture << m_pictures << browse;
        connect(m_pictures, &PictureTiles::chosen, this, &BackgroundPage::choose);
        connect(browse, &QPushButton::clicked, this, [this] {
            const QString file = QFileDialog::getOpenFileName(window(), tr("Open"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), tr("All Picture Files (%1)").arg(Backdrop::patterns().join(u' ')), nullptr, QFileDialog::HideNameFilterDetails);
            if (!file.isEmpty())
                choose(file);
        });

        m_plain << add(new Text(tr("Choose your background color")), 48);
        m_colors = add(new ColorTiles(tr("Choose your background color")), 8);
        auto *custom = add(new SymbolEntry(QStringLiteral("add"), tr("Custom color"), true), 22);
        connect(custom, &QPushButton::clicked, this, [this] {
            askForColor(window(), tr("Choose a custom background color"), Backdrop::scene().color, false, [](const QColor &c) { Store::set(QStringLiteral("background/color"), c.name()); });
        });
        m_plain << m_colors << custom;
        connect(m_colors, &ColorTiles::chosen, this, [](const QColor &c) { Store::set(QStringLiteral("background/color"), c.name()); });

        m_slides << add(new Text(tr("Choose albums for your slideshow")), 28);
        m_folder = add(new SymbolEntry(QStringLiteral("folder"), {}, false), 8);
        auto *other = add(new Button(tr("Browse")), 8);
        connect(other, &QPushButton::clicked, this, [this] {
            const QString folder = QFileDialog::getExistingDirectory(window(), tr("Select Folder"), Labw10::expanded(Store::get(QStringLiteral("background/folder")).toString()));
            if (!folder.isEmpty())
                Store::set(QStringLiteral("background/folder"), folder);
        });
        m_every = add(new Combo(tr("Change picture every")), 30);
        connect(m_every, &Combo::chosen, this, [](int i) { Store::set(QStringLiteral("background/minutes"), minutes[i]); });
        auto *shuffle = toggle(tr("Shuffle"), QStringLiteral("background/shuffle"), false, 28);
        m_battery = toggle(tr("Let slideshow run even if I'm on battery power"), QStringLiteral("background/onBattery"), false, 10);
        m_slides << m_folder << other << m_every << shuffle;

        m_source = add(new Combo(tr("Get a new picture every day from")), 28);
        m_source->setItems({tr("Bing"), tr("Wikimedia Commons")}, 0);
        connect(m_source, &Combo::chosen, this, [](int i) { Store::set(QStringLiteral("spotlight/source"), i ? QStringLiteral("wikimedia") : QStringLiteral("bing")); });
        m_about = add(new Text({}, Text::Grey), 15);
        m_more = add(new Link(tr("Learn about this picture")), 8);
        connect(m_more, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(Spotlight::picture(Spotlight::source()).link)); });

        m_fit = add(new Combo(tr("Choose a fit")), 28);
        m_fit->setItems({tr("Fill"), tr("Fit"), tr("Stretch"), tr("Tile"), tr("Center"), tr("Span")}, 0);
        connect(m_fit, &Combo::chosen, this, [](int i) { Store::set(QStringLiteral("background/fit"), Backdrop::nameOf(Backdrop::Fit(i))); });

        connect(Store::instance(), &Store::changed, this, &BackgroundPage::refresh);
        connect(Battery::instance(), &Battery::changed, this, &BackgroundPage::refresh);
        QDBusConnection::sessionBus().connect(shell, QStringLiteral("/Shell"), shell, QStringLiteral("pictureChanged"), this, SLOT(shown(QString)));
        refresh();
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(shell, QStringLiteral("/Shell"), shell, QStringLiteral("Picture"))), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            if (const QDBusPendingReply<QString> file = *w; !file.isError())
                shown(file.value());
            w->deleteLater();
        });
    }

private Q_SLOTS:
    // The slideshow went on. The shell knows which picture it shows.
    void shown(const QString &file)
    {
        m_shown = file;
        refresh();
    }

private:
    static inline const QStringList kinds{QStringLiteral("picture"), QStringLiteral("color"), QStringLiteral("slideshow"), QStringLiteral("spotlight")};
    static inline const QList<int> minutes{1, 10, 30, 60, 360, 1440};

    // The picture in use, those before it, and then the ones that came with the installation
    static QStringList choices()
    {
        QStringList all{Labw10::expanded(Store::get(QStringLiteral("wallpaper")).toString())};
        all << Store::get(QStringLiteral("background/recent")).toStringList() << Backdrop::ownPicture();
        const QDir more(Labw10::dataPath(QStringLiteral("wallpapers")));
        for (const QString &f : more.entryList(Backdrop::patterns(), QDir::Files))
            all << more.filePath(f);
        QStringList good;
        for (const QString &f : std::as_const(all))
            if (good.size() < 5 && !f.isEmpty() && !good.contains(f) && QFileInfo::exists(f))
                good << f;
        return good;
    }

    void choose(QString file)
    {
        QStringList recent = choices();
        recent.removeAll(file);
        recent.prepend(file);
        Store::set(QStringLiteral("background/recent"), recent.first(5));
        Store::set(QStringLiteral("wallpaper"), file);
    }

    void refresh()
    {
        const Backdrop::Scene scene = Backdrop::scene();
        const QString kind = Backdrop::kind();
        Backdrop::Scene now = scene;
        if (kind == u"slideshow")
            now.file = m_shown;
        if (std::exchange(m_last, now) != now || m_first)
            m_preview->show(now);
        m_first = false;
        m_kind->setCurrent(int(kinds.indexOf(kind)));
        const auto show = [](const QList<QWidget *> &group, bool on) { for (QWidget *w : group) w->setVisible(on); };
        show(m_picture, kind == u"picture");
        show(m_plain, kind == u"color");
        show(m_slides, kind == u"slideshow");
        m_battery->setVisible(kind == u"slideshow" && Battery::instance()->present());
        const Spotlight::Picture day = Spotlight::picture(Spotlight::source());
        m_source->setCurrent(Spotlight::source() == u"wikimedia");
        m_about->setText(day.file.isEmpty() ? tr("The first picture comes as soon as you are online.") : QString(day.title + u'\n' + day.by).trimmed());
        show({m_source, m_about}, kind == u"spotlight");
        m_more->setVisible(kind == u"spotlight" && !day.link.isEmpty());
        m_fit->setVisible(kind != u"color");
        setAbove(m_fit, kind == u"slideshow" ? 10 : 28);
        if (kind == u"picture")
            m_pictures->setFiles(choices());
        m_colors->setColors(QList<QColor>(std::begin(plain), std::end(plain)), scene.color);
        m_fit->setCurrent(scene.fit);
        m_folder->setText(QDir(Labw10::expanded(Store::get(QStringLiteral("background/folder")).toString())).dirName());
        m_every->setItems({tr("1 minute"), tr("10 minutes"), tr("30 minutes"), tr("1 hour"), tr("6 hours"), tr("1 day")}, int(minutes.indexOf(Store::get(QStringLiteral("background/minutes"), 30).toInt())));
    }

    DesktopPreview *m_preview;
    Combo *m_kind, *m_every, *m_fit, *m_source;
    Text *m_about;
    Link *m_more;
    PictureTiles *m_pictures;
    ColorTiles *m_colors;
    SymbolEntry *m_folder;
    Toggle *m_battery;
    QList<QWidget *> m_picture, m_plain, m_slides;
    Backdrop::Scene m_last;
    QString m_shown;
    bool m_first = true;
};
} // namespace

Page *newBackgroundPage() { return new BackgroundPage; }

#include "background.moc"
