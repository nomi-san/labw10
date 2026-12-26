// SPDX-License-Identifier: GPL-2.0-or-later
#include "picturechoice.h"
#include "common/backdrop.h"
#include "common/data.h"
#include "store.h"
#include "tiles.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QStandardPaths>
#include <QUrl>

PictureChoice::PictureChoice(Page *page, const QString &picture, const QString &recent, const QString &installed)
    : QObject(page), m_picture(picture), m_recent(recent), m_installed(installed)
{
    m_parts << page->add(new Text(tr("Choose your picture")), 28);
    m_tiles = page->add(new PictureTiles(tr("Choose your picture")), 8);
    auto *browse = page->add(new Button(tr("Browse")), 8);
    m_parts << m_tiles << browse;
    connect(m_tiles, &PictureTiles::chosen, this, &PictureChoice::choose);
    connect(browse, &QPushButton::clicked, this, [this, page] {
        const QString file = QFileDialog::getOpenFileName(page->window(), tr("Open"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                                                          tr("All Picture Files (%1)").arg(Backdrop::patterns().join(u' ')), nullptr, QFileDialog::HideNameFilterDetails);
        if (!file.isEmpty())
            choose(file);
    });
}

void PictureChoice::setVisible(bool on)
{
    if (on)
        m_tiles->setFiles(choices());
    for (QWidget *w : std::as_const(m_parts))
        w->setVisible(on);
}

QStringList PictureChoice::choices() const
{
    QStringList all{Labw10::expanded(Store::get(m_picture).toString())};
    all << Store::list(m_recent) << m_installed;
    const QDir more(Labw10::dataPath(QStringLiteral("wallpapers")));
    for (const QString &f : more.entryList(Backdrop::patterns(), QDir::Files))
        all << more.filePath(f);
    QStringList good;
    for (const QString &f : std::as_const(all))
        if (good.size() < 5 && !f.isEmpty() && !good.contains(f) && QFileInfo::exists(f))
            good << f;
    return good;
}

void PictureChoice::choose(const QString &file)
{
    QStringList recent = choices();
    recent.removeAll(file);
    recent.prepend(file);
    Store::set(m_recent, recent.first(qMin(5, recent.size())));
    Store::set(m_picture, file);
}

SpotlightChoice::SpotlightChoice(Page *page, Spotlight::Place place) : QObject(page), m_place(place)
{
    m_source = page->add(new Combo(tr("Get a new picture every day from")), 28);
    m_source->setItems({tr("Bing"), tr("Wikimedia Commons")}, 0);
    connect(m_source, &Combo::chosen, this, [place](int i) { Store::set(Spotlight::sourceKey(place), i ? QStringLiteral("wikimedia") : QStringLiteral("bing")); });
    m_about = page->add(new Text({}, Text::Grey), 15);
    m_more = page->add(new Link(tr("Learn about this picture")), 8);
    connect(m_more, &QPushButton::clicked, this, [place] { QDesktopServices::openUrl(QUrl(Spotlight::picture(Spotlight::source(place)).link)); });
}

void SpotlightChoice::setVisible(bool on)
{
    const QString source = Spotlight::source(m_place);
    const Spotlight::Picture day = Spotlight::picture(source);
    m_source->setCurrent(source == u"wikimedia");
    m_about->setText(day.file.isEmpty() ? tr("The first picture comes as soon as you are online.") : QString(day.title + u'\n' + day.by).trimmed());
    m_source->setVisible(on);
    m_about->setVisible(on);
    m_more->setVisible(on && !day.link.isEmpty());
}
