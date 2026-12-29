// SPDX-License-Identifier: GPL-2.0-or-later
// The night light: gives the screens warmer colours, by hand or as scheduled. The display hardware mixes them, so programs
// draw as always and nothing becomes slower.
#pragma once
#include <QHash>
#include <QObject>
#include <QTimer>

class QScreen;
struct zwlr_gamma_control_v1;

class WarmScreens : public QObject
{
    Q_OBJECT
public:
    static WarmScreens *instance();
    void refresh(); // after a change of the settings
    void preview(int strength); // for a moment, while somebody moves the slider in the Settings app
    bool isOn() const { return m_on; }

Q_SIGNALS:
    void changed(); // on or off

private:
    struct Lamp {
        zwlr_gamma_control_v1 *control = nullptr; // none if this screen cannot do it, or another program does it already
        uint32_t steps = 0;
    };
    WarmScreens();
    Lamp *lamp(QScreen *screen);
    void put(Lamp *lamp); // the screen gets its own colours back
    void show(double strength, bool softly);
    void apply();
    QHash<QScreen *, Lamp *> m_lamps;
    QTimer m_wait, m_preview, m_fade;
    double m_shown = 0, m_goal = 0, m_step = 0; // strengths
    bool m_on = false, m_first = true;
};
