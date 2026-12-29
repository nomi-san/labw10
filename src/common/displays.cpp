// SPDX-License-Identifier: GPL-2.0-or-later
#include "displays.h"
#include "arrange.h"
#include "data.h"
#include "screens.h"

#include <QSettings>
#include <algorithm>

using Displays::States;

static const QList<ScreenInfo> &all() { return Outputs::instance()->screens(); }
static QString line(const char *group, const QString &screen) { return Labw10::settings().value(QLatin1StringView(group) + screen).toString().trimmed(); }
static QString saved(const QString &screen) { return line("screens/", screen); }
static bool showSame(const ScreenInfo &a, const ScreenInfo &b) { return a.name != b.name && a.now.on && b.now.on && a.now.at == b.now.at; }
static bool isCopy(const ScreenInfo &s) { return std::any_of(all().cbegin(), all().cend(), [&s](const ScreenInfo &t) { return showSame(s, t); }); }

static QList<ScreenInfo> some(Displays::Which which)
{
    QList<ScreenInfo> list = all();
    if (which == Displays::Real)
        list.removeIf([](const ScreenInfo &s) { return s.isVirtual(); });
    return list;
}

// Puts all of them next to each other. Those with the same picture stay together. Screens without an entry stay as they are, but where
// they stood the last time.
static States joined(States states)
{
    QList<QRect> places;
    QHash<QString, qsizetype> own;
    for (const ScreenInfo &s : all()) { // the real ones first
        const bool given = states.contains(s.name);
        ScreenState &x = states[s.name];
        if (!given) {
            x = s.now;
            if (const QString last = line("displays/", s.name); !last.isEmpty() && !isCopy(s))
                x.at = Labw10::screenState(last, s).at;
        }
        if (!x.on)
            continue;
        QRect r(x.at, x.room());
        if (!given && !places.contains(r) && std::any_of(places.cbegin(), places.cend(), [&r](const QRect &p) { return p.intersects(r); }))
            r.moveTopLeft({std::max_element(places.cbegin(), places.cend(), [](const QRect &p, const QRect &q) { return p.right() < q.right(); })->right() + 1, 0});
        if (!places.contains(r))
            places << r;
        own[s.name] = places.indexOf(r);
    }
    places = Arrange::join(places, -1);
    for (auto it = own.cbegin(); it != own.cend(); ++it)
        states[it.key()].at = places[it.value()].topLeft();
    return states;
}

States Displays::now()
{
    States states;
    for (const ScreenInfo &s : all())
        states.insert(s.name, s.now);
    return states;
}

Displays::Use Displays::use(Which which)
{
    int on = 0;
    bool same = true;
    QPoint at;
    const QList<ScreenInfo> list = some(which);
    for (const ScreenInfo &s : list)
        if (s.now.on) {
            same &= !on || s.now.at == at;
            at = s.now.at;
            ++on;
        }
    return on == 1 ? Single : !on || on < list.size() ? Mixed : same ? Duplicated : Extended;
}

// How a screen was when it last had a picture of its own, and where it stood then
static ScreenState own(const ScreenInfo &s)
{
    if (s.isVirtual())
        return Displays::lastState(s.name);
    const QString last = line("displays/", s.name);
    ScreenState x = Labw10::screenState(isCopy(s) ? last : saved(s.name).remove(QStringLiteral("off")), s);
    if (const ScreenMode *m = s.preferred(); m && (!s.mode(x.size) || (isCopy(s) && last.isEmpty()))) // perhaps another monitor is there now
        x.size = m->size, x.refresh = m->refresh;
    if (!last.isEmpty())
        x.at = Labw10::screenState(last, s).at;
    x.on = true;
    return x;
}

States Displays::extended(Which which)
{
    States states;
    QList<QRect> places;
    const QList<ScreenInfo> list = some(which);
    for (const ScreenInfo &s : list) {
        states.insert(s.name, own(s));
        places << QRect(states[s.name].at, states[s.name].room());
    }
    bool overlap = false;
    for (int i = 0; i < places.size(); ++i)
        for (int k = 0; k < i; ++k)
            overlap |= places[i].intersects(places[k]);
    for (int i = 0, x = 0; overlap && i < places.size(); x += places[i++].width())
        states[list[i].name].at = {x, 0};
    return joined(states);
}

// What all of them get. Next to virtual displays, which can have any size, the only real screen keeps its own. Several real ones get
// the largest size that each of them can show.
static ScreenState samePicture()
{
    const QList<ScreenInfo> real = some(Displays::Real);
    if (real.isEmpty())
        return all().value(0).now;
    if (real.size() == 1)
        return real[0].now.on ? real[0].now : own(real[0]);
    ScreenState x;
    for (const ScreenMode &m : real[0].modes)
        if (m.size.width() * m.size.height() > x.size.width() * x.size.height() && std::all_of(real.cbegin(), real.cend(), [&m](const ScreenInfo &s) { return s.mode(m.size); }))
            x.size = m.size;
    for (const ScreenInfo &s : real)
        if (s.now.on && s.now.size == x.size)
            x.scale = s.now.scale; // it looks as before there
    return x;
}

bool Displays::canDuplicate() { return samePicture().size.isValid(); }

States Displays::duplicated(Which which)
{
    const ScreenState same = samePicture();
    States states;
    for (const ScreenInfo &s : some(which)) {
        ScreenState x = same;
        if (s.isVirtual())
            x.refresh = lastState(s.name).refresh;
        else if (const ScreenMode *m = s.mode(x.size, x.refresh ? x.refresh : 60000))
            x.refresh = m->refresh;
        states.insert(s.name, x);
    }
    return joined(states);
}

// It stays where it is next to the others, so that everything is as before when they come back.
States Displays::only(const QString &name, Which which)
{
    States states = extended(which);
    for (const ScreenInfo &s : some(which))
        states[s.name].on = s.name == name;
    const auto on = std::count_if(states.cbegin(), states.cend(), [](const ScreenState &s) { return s.on; });
    return on > 1 ? joined(states) : states;
}

States Displays::with(const QString &name, const ScreenState &to)
{
    States states = now();
    const ScreenState old = states.value(name);
    QStringList first; // of each picture
    QList<QRect> places;
    int own = 0;
    for (const ScreenInfo &s : all()) {
        if (!s.now.on)
            continue;
        const QRect r(s.now.at, s.now.room());
        if (s.now.at == old.at)
            own = int(places.contains(r) ? places.indexOf(r) : places.size());
        if (!std::any_of(places.cbegin(), places.cend(), [&r](const QRect &p) { return p.topLeft() == r.topLeft(); })) {
            places << r;
            first << s.name;
        }
    }
    const QList<QRect> after = Arrange::resized(places, own, to.room());
    for (const ScreenInfo &s : all()) {
        if (!s.now.on)
            continue;
        ScreenState &x = states[s.name];
        if (s.now.at == old.at) {
            const int refresh = x.refresh;
            x = to;
            if (s.name != name && s.isVirtual())
                x.refresh = refresh;
            else if (s.name != name) // another monitor has other refresh rates
                if (const ScreenMode *m = s.mode(to.size, refresh))
                    x.refresh = m->refresh;
        }
        for (int i = 0; i < places.size(); ++i)
            if (places[i].topLeft() == s.now.at)
                x.at = after[i].topLeft();
    }
    return states;
}

void Displays::save()
{
    const auto dark = [](const ScreenInfo &s) { return s.isVirtual() || !s.now.on; };
    if (std::all_of(all().cbegin(), all().cend(), dark))
        return;
    QSettings &settings = Labw10::settings();
    const bool whole = use() == Extended;
    for (const ScreenInfo &s : all()) {
        QString text = Labw10::screenText(s.now);
        if (!s.now.on) // it keeps the rest of its entry
            text = saved(s.name).remove(QStringLiteral("off")).simplified() + QStringLiteral(" off");
        settings.setValue(QStringLiteral("screens/") + s.name, text.trimmed());
        // how they stand next to each other, and the size of a virtual one
        if (!s.now.on || isCopy(s) || !(whole || s.isVirtual()))
            continue;
        ScreenState x = s.now;
        if (const QString last = line("displays/", s.name); !whole && !last.isEmpty())
            x.at = Labw10::screenState(last, s).at;
        settings.setValue(QStringLiteral("displays/") + s.name, Labw10::screenText(x));
    }
    settings.sync();
}

// -------------------------------------------------------------------------------------------------

QStringList Displays::virtualNames() { return {QStringLiteral("labw10-1"), QStringLiteral("labw10-2")}; }

QList<QSize> Displays::virtualSizes()
{
    return {{2560, 1600}, {2560, 1440}, {1920, 1200}, {1920, 1080}, {1600, 900}, {1440, 900}, {1366, 768}, {1280, 800}, {1280, 720}};
}

QList<int> Displays::virtualRates() { return {30, 60, 120}; }

QSize Displays::allowedSize(const QSize &wanted)
{
    if (wanted.isEmpty())
        return {1920, 1080};
    const bool upright = wanted.height() > wanted.width();
    const double w = upright ? wanted.height() : wanted.width(), h = upright ? wanted.width() : wanted.height();
    const double factor = qMax(qMin(1.0, qMin(largest.width() / w, largest.height() / h)), qMax(smallest.width() / w, smallest.height() / h));
    // Programs that send the picture elsewhere need even numbers.
    const QSize s(qBound(smallest.width(), qRound(w * factor / 2) * 2, largest.width()), qBound(smallest.height(), qRound(h * factor / 2) * 2, largest.height()));
    return upright ? s.transposed() : s;
}

int Displays::allowedRate(double wanted)
{
    int best = 60;
    for (int r : virtualRates()) // of two that are equally close, the faster one
        if (wanted > 0 && qAbs(r - wanted) <= qAbs(best - wanted))
            best = r;
    return best;
}

ScreenState Displays::lastState(const QString &name)
{
    ScreenInfo s;
    s.name = name;
    for (const ScreenInfo &x : all())
        if (x.now.on && x.name != name)
            s.now.at.setX(qMax(s.now.at.x(), x.now.at.x() + x.now.room().width()));
    s.now.size = {1920, 1080};
    s.now.refresh = 60000;
    ScreenState state = Labw10::screenState(line("displays/", name), s);
    state.on = true;
    state.size = allowedSize(state.size);
    state.refresh = 1000 * allowedRate(state.refresh / 1000.0);
    return state;
}

const ScreenInfo &Displays::original(const ScreenInfo &screen)
{
    if (screen.isVirtual())
        for (const ScreenInfo &s : all())
            if (!s.isVirtual() && showSame(screen, s))
                return s;
    return screen;
}
