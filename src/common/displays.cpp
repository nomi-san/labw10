// SPDX-License-Identifier: GPL-2.0-or-later
#include "displays.h"
#include "arrange.h"
#include "data.h"
#include "screens.h"

#include <QSettings>
#include <algorithm>

using Displays::States;

static const QList<ScreenInfo> &all() { return Outputs::instance()->screens(); }
static QString saved(const QString &screen) { return Labw10::settings().value(QStringLiteral("screens/") + screen).toString().trimmed(); }
static bool showSame(const ScreenInfo &a, const ScreenInfo &b) { return a.name != b.name && a.now.on && b.now.on && a.now.at == b.now.at; }

States Displays::now()
{
    States states;
    for (const ScreenInfo &s : all())
        states.insert(s.name, s.now);
    return states;
}

States Displays::extended()
{
    States states;
    QList<QRect> places;
    for (const ScreenInfo &s : all()) {
        ScreenState x = s.isVirtual() ? lastState(s.name) : Labw10::screenState(saved(s.name).remove(QStringLiteral("off")), s);
        const bool copy = !s.isVirtual() && std::any_of(all().cbegin(), all().cend(), [&s](const ScreenInfo &t) { return !t.isVirtual() && showSame(s, t); });
        if (const ScreenMode *m = s.preferred(); m && !s.isVirtual() && (copy || !x.size.isValid()))
            x.size = m->size, x.refresh = m->refresh;
        x.on = true;
        states.insert(s.name, x);
        places << QRect(x.at, x.room());
    }
    bool overlap = false;
    for (int i = 0; i < places.size(); ++i)
        for (int k = 0; k < i; ++k)
            overlap |= places[i].intersects(places[k]);
    for (int i = 0, x = 0; overlap && i < places.size(); x += places[i++].width())
        places[i].moveTopLeft({x, 0});
    places = Arrange::join(places, -1);
    for (int i = 0; i < all().size(); ++i)
        states[all()[i].name].at = places[i].topLeft();
    return states;
}

// What all of them get. Next to virtual displays, which can have any size, the only real screen keeps its own. Several real ones get
// the largest size that each of them can show.
static ScreenState samePicture()
{
    QList<ScreenInfo> real;
    std::copy_if(all().cbegin(), all().cend(), std::back_inserter(real), [](const ScreenInfo &s) { return !s.isVirtual(); });
    if (real.isEmpty())
        return all().value(0).now;
    ScreenState x;
    if (real.size() == 1) {
        x = real[0].now.on ? real[0].now : Labw10::screenState(saved(real[0].name).remove(QStringLiteral("off")), real[0]);
        x.on = true;
        x.at = {};
        return x;
    }
    for (const ScreenMode &m : std::as_const(real[0].modes))
        if (m.size.width() * m.size.height() > x.size.width() * x.size.height() && std::all_of(real.cbegin(), real.cend(), [&m](const ScreenInfo &s) { return s.mode(m.size); }))
            x.size = m.size;
    for (const ScreenInfo &s : std::as_const(real))
        if (s.now.on && s.now.size == x.size)
            x.scale = s.now.scale; // it looks as before there
    return x;
}

bool Displays::canDuplicate() { return samePicture().size.isValid(); }

States Displays::duplicated()
{
    const ScreenState same = samePicture();
    States states;
    for (const ScreenInfo &s : all()) {
        ScreenState x = same;
        if (s.isVirtual())
            x.refresh = lastState(s.name).refresh;
        else if (const ScreenMode *m = s.mode(x.size, x.refresh ? x.refresh : 60000))
            x.refresh = m->refresh;
        states.insert(s.name, x);
    }
    return states;
}

States Displays::only(const QString &name)
{
    States states = extended();
    for (auto it = states.begin(); it != states.end(); ++it)
        it->on = it.key() == name;
    states[name].at = {0, 0};
    return states;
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
    for (const ScreenInfo &s : all()) {
        QString text = Labw10::screenText(s.now);
        if (!s.now.on) // it keeps the rest of its entry
            text = saved(s.name).remove(QStringLiteral("off")).simplified() + QStringLiteral(" off");
        settings.setValue(QStringLiteral("screens/") + s.name, text.trimmed());
        if (s.isVirtual() && s.now.on && std::none_of(all().cbegin(), all().cend(), [&s](const ScreenInfo &t) { return showSame(s, t); }))
            settings.setValue(QStringLiteral("displays/") + s.name, text);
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
    ScreenState state = Labw10::screenState(Labw10::settings().value(QStringLiteral("displays/") + name).toString(), s);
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
