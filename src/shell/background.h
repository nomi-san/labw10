// SPDX-License-Identifier: GPL-2.0-or-later
// What the desktop shows now: the picture or colour from the settings, or one picture of a slideshow.
#pragma once
#include "common/backdrop.h"

#include <QObject>
#include <QTimer>

class Background : public QObject
{
    Q_OBJECT
public:
    static Background *instance();
    const Backdrop::Scene &scene() const { return m_scene; }
    void refresh(); // after a change of the settings

Q_SIGNALS:
    void changed();

private:
    Background();
    void next(); // the next picture of the slideshow
    void show(const Backdrop::Scene &scene);

    Backdrop::Scene m_scene;
    QString m_folder;
    double m_minutes = 0;
    bool m_shuffle = false, m_auto = false;
    QTimer m_turn;
};
