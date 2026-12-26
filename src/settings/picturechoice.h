// SPDX-License-Identifier: GPL-2.0-or-later
// Parts of a page that the desktop background and the lock screen have in common
#pragma once
#include "common/spotlight.h"
#include "page.h"

class PictureTiles;

// "Choose your picture": the last ones, those that came with the installation, and a button for others
class PictureChoice : public QObject
{
    Q_OBJECT
public:
    // picture and recent are settings: the picture in use, and those before it
    PictureChoice(Page *page, const QString &picture, const QString &recent, const QString &installed);
    void setVisible(bool on); // also brings the pictures up to date

private:
    QStringList choices() const;
    void choose(const QString &file);

    const QString m_picture, m_recent, m_installed;
    PictureTiles *m_tiles;
    QList<QWidget *> m_parts;
};

// The picture of the day: where it comes from, and what today's one shows
class SpotlightChoice : public QObject
{
    Q_OBJECT
public:
    SpotlightChoice(Page *page, Spotlight::Place place);
    void setVisible(bool on);

private:
    const Spotlight::Place m_place;
    Combo *m_source;
    Text *m_about;
    Link *m_more;
};
