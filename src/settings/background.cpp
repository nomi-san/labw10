// SPDX-License-Identifier: GPL-2.0-or-later
// The desktop background: a picture, a colour or a slideshow
#include "colorpicker.h"
#include "common/backdrop.h"
#include "common/battery.h"
#include "common/data.h"
#include "deskicons.h"
#include "page.h"
#include "pages.h"
#include "picturechoice.h"
#include "preview.h"
#include "store.h"
#include "tiles.h"

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileDialog>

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

        m_pictures = new PictureChoice(this, QStringLiteral("wallpaper"), QStringLiteral("background/recent"), Backdrop::ownPicture());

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

        m_spotlight = new SpotlightChoice(this, Spotlight::Desktop);

        m_fit = add(new Combo(tr("Choose a fit")), 28);
        m_fit->setItems({tr("Fill"), tr("Fit"), tr("Stretch"), tr("Tile"), tr("Center"), tr("Span")}, 0);
        connect(m_fit, &Combo::chosen, this, [](int i) { Store::set(QStringLiteral("background/fit"), Backdrop::nameOf(Backdrop::Fit(i))); });

        heading(tr("Related Settings"), 43);
        auto *icons = add(new Link(tr("Desktop icon settings")), 20);
        connect(icons, &QPushButton::clicked, this, [this] {
            if (!m_icons)
                m_icons = new DesktopIconSettings(window());
            m_icons->show();
            m_icons->activateWindow();
        });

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
        m_pictures->setVisible(kind == u"picture");
        show(m_plain, kind == u"color");
        show(m_slides, kind == u"slideshow");
        m_battery->setVisible(kind == u"slideshow" && Battery::instance()->present());
        m_spotlight->setVisible(kind == u"spotlight");
        m_fit->setVisible(kind != u"color");
        setAbove(m_fit, kind == u"slideshow" ? 10 : 28);
        m_colors->setColors(QList<QColor>(std::begin(plain), std::end(plain)), scene.color);
        m_fit->setCurrent(scene.fit);
        m_folder->setText(QDir(Labw10::expanded(Store::get(QStringLiteral("background/folder")).toString())).dirName());
        m_every->setItems({tr("1 minute"), tr("10 minutes"), tr("30 minutes"), tr("1 hour"), tr("6 hours"), tr("1 day")}, int(minutes.indexOf(Store::get(QStringLiteral("background/minutes"), 30).toInt())));
    }

    DesktopPreview *m_preview;
    Combo *m_kind, *m_every, *m_fit;
    PictureChoice *m_pictures;
    SpotlightChoice *m_spotlight;
    ColorTiles *m_colors;
    SymbolEntry *m_folder;
    Toggle *m_battery;
    QList<QWidget *> m_plain, m_slides;
    QPointer<DesktopIconSettings> m_icons;
    Backdrop::Scene m_last;
    QString m_shown;
    bool m_first = true;
};
} // namespace

Page *newBackgroundPage() { return new BackgroundPage; }

#include "background.moc"
