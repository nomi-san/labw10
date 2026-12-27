// SPDX-License-Identifier: GPL-2.0-or-later
// Pictures in the small size that a page shows. Reading a large one takes a second or more, and the page must not stand still for
// that. So a copy with at most 1024 pixels on each side is made first, by a program of its own. It is kept in the folder for such
// copies that all programs of the user share, so this happens only once.
#pragma once
#include "common/backdrop.h"

#include <QPixmap>
#include <QProcess>
#include <QSet>
#include <QStringList>

class Pictures : public QObject
{
    Q_OBJECT
public:
    static Pictures *instance();
    // This scene on a screen of that size, made small. Nothing while the copy is being made.
    QPixmap of(const Backdrop::Scene &scene, const QSize &screen, const QSize &size);

Q_SIGNALS:
    void arrived(); // ask again

private:
    Pictures();
    void make();
    QProcess m_maker;
    QStringList m_wanted;
    QSet<QString> m_never; // no copy can be made of these, so they are read as a whole
};
