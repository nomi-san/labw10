// SPDX-License-Identifier: GPL-2.0-or-later
// The screens as labwc knows them, with everything that can be changed. Several screens change in one go.
#pragma once
#include <QHash>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QSize>
#include <functional>

struct ScreenMode {
    QSize size;
    int refresh = 0; // in thousandths of a hertz
    bool preferred = false;
};

struct ScreenState {
    bool on = true;
    QSize size; // in pixels, as if the screen was not turned
    int refresh = 0;
    double scale = 1;
    enum Turn { Landscape, Portrait, LandscapeFlipped, PortraitFlipped } turn = Landscape; // in quarters, from how the screen is built
    QPoint at;

    // How the picture stands. The screens of many tablets are built upright, so there the quarters are counted from Portrait.
    bool isUpright() const { return size.height() > size.width(); }
    Turn shown() const { return Turn((turn + isUpright()) & 3); }
    void show(Turn t) { turn = Turn((t - isUpright()) & 3); }
    QSize turned(const QSize &s) const { return turn & 1 ? s.transposed() : s; } // this size as one sees it, and back
    QSize room() const; // turned and scaled: what the desktop has on this screen
    bool operator==(const ScreenState &) const = default;
};

struct ScreenInfo {
    QString name, description, make, model;
    QSize millimeters;
    QList<ScreenMode> modes;
    ScreenState now;

    bool isBuiltIn() const { return name.startsWith(u"eDP") || name.startsWith(u"LVDS") || name.startsWith(u"DSI"); }
    bool isVirtual() const { return name.startsWith(u"labw10-"); } // it exists only in memory, see displays.h
    const ScreenMode *preferred() const;
    // The mode of this size with the refresh rate that is closest, or the highest one for 0
    const ScreenMode *mode(const QSize &size, int refresh = 0) const;
};

class Outputs : public QObject
{
    Q_OBJECT
public:
    static Outputs *instance();
    const QList<ScreenInfo> &screens() const { return m_screens; }
    const ScreenInfo *find(const QString &name) const;
    bool isSettled() const; // the screens are known, and labwc has answered to every change that it was asked for

    // Screens without an entry stay as they are. Calls back with false if the computer cannot do it.
    void apply(const QHash<QString, ScreenState> &wanted, std::function<void(bool)> done = {});

    // Dark screens are lit again. If others came or went meanwhile, labwc has told every program that the dark ones are off, and it corrects
    // that only when something changes.
    void awake();

    // A variable refresh rate: the screen waits for each picture of a program instead of showing them at fixed times.
    void canVary(std::function<void(bool)> answer) { askVary(0, std::move(answer)); } // whether one of the screens is able to
    void stopVarying(); // where labwc has switched it on

Q_SIGNALS:
    void changed(); // also once at the start, when the screens are known

private:
    Outputs();
    void askVary(qsizetype from, std::function<void(bool)> answer);
    friend struct OutputsPrivate;
    QList<ScreenInfo> m_screens;
    struct OutputsPrivate *d;
};
