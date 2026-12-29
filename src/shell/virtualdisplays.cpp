// SPDX-License-Identifier: GPL-2.0-or-later
#include "virtualdisplays.h"
#include "common/arrange.h"
#include "common/data.h"
#include "common/displays.h"
#include "common/labwcrule.h"
#include "common/screens.h"

#include <QRegularExpression>
#include <QSettings>
#include <QTimer>

static const ScreenInfo *find(const QString &name) { return Outputs::instance()->find(name); }

// Those that the user has, in the order they came
static QStringList list()
{
    QStringList names = Labw10::settings().value(QStringLiteral("displays/virtual")).toStringList();
    names.removeIf([](const QString &n) { return !Displays::virtualNames().contains(n); });
    names.removeDuplicates();
    return names;
}

static void setList(const QStringList &names)
{
    Labw10::settings().setValue(QStringLiteral("displays/virtual"), names.isEmpty() ? QVariant(QString()) : QVariant(names));
}

// Asks labwc for a display, or to take it away, and waits until that is done
static void request(const QString &name, bool there, VirtualDisplays::Done done)
{
    auto *limit = new QTimer(Outputs::instance());
    limit->setSingleShot(true);
    const auto look = [name, there, done, limit](bool late) {
        const ScreenInfo *s = find(name);
        if (!late && !(there ? s && s->now.on : !s))
            return;
        limit->deleteLater();
        QObject::disconnect(Outputs::instance(), nullptr, limit, nullptr);
        if (done)
            done(!late);
    };
    QObject::connect(limit, &QTimer::timeout, limit, [look] { look(true); });
    QObject::connect(Outputs::instance(), &Outputs::changed, limit, [look] { look(false); });
    limit->start(2000);
    runLabwcRule((there ? QStringLiteral("labw10-add-display-") : QStringLiteral("labw10-remove-display-")) + name.section(u'-', -1));
}

static void keep()
{
    Displays::save();
    Labw10::setUpScreens(); // so that it knows that these lines are in effect already
}

// Puts a new one where it was the last time, or closes the gap that one has left. As long as they fit, the others stay where they are.
static void arrange(const QString &name, const QPoint &at, VirtualDisplays::Done done)
{
    Displays::States all = Displays::now();
    const auto taken = [&all, &name, &at](const QString &other) { return other != name && all[other].on && QRect(all[other].at, all[other].room()).contains(at); };
    const QStringList known = all.keys();
    if (known.contains(name) && std::none_of(known.cbegin(), known.cend(), taken)) // otherwise it stays at the right
        all[name].at = at;
    QList<QRect> before;
    QHash<QString, int> place;
    for (auto it = all.cbegin(); it != all.cend(); ++it)
        if (const QRect r(it->at, it->room()); it->on) {
            if (!before.contains(r)) // those with the same picture stay together
                before << r;
            place[it.key()] = int(before.indexOf(r));
        }
    const QList<QRect> after = Arrange::join(before, place.value(name, -1));
    bool fits = true;
    for (int i = 1; i < before.size(); ++i)
        fits &= after[i].topLeft() - after[0].topLeft() == before[i].topLeft() - before[0].topLeft();
    for (auto it = place.cbegin(); !fits && it != place.cend(); ++it)
        all[it.key()].at = after[it.value()].topLeft();
    const auto then = [done](bool) {
        keep();
        done(true);
    };
    all == Displays::now() ? then(true) : Outputs::instance()->apply(all, then);
}

// It starts to the right of all others, and then goes to its place. With a place from the start, labwc would push those aside that never
// got one by name, and the mouse pointer would end up on a display that nobody sees.
static void make(const QString &name, const ScreenState &state, VirtualDisplays::Done done)
{
    static const QRegularExpression place(QStringLiteral(" [+-]\\d+[+-]\\d+"));
    Labw10::settings().setValue(QStringLiteral("screens/") + name, Labw10::screenText(state).remove(place));
    Labw10::settings().sync(); // labwc reads the file when it makes a display
    request(name, true, [name, at = state.at, done](bool ok) { ok ? arrange(name, at, done) : done(false); });
}

// Those that are left, one after the other
static void bring(QStringList names)
{
    if (names.isEmpty())
        return;
    const QString name = names.takeFirst();
    const auto next = [names](bool) { bring(names); };
    if (find(name))
        return next(true);
    const auto text = [](const QString &screen) { return Labw10::settings().value(QStringLiteral("screens/") + screen).toString().trimmed(); };
    // Usually everything is as it was, and labwc finds all it needs in the file. But the real screens can be others now.
    const auto &all = Outputs::instance()->screens();
    const bool same = std::all_of(all.cbegin(), all.cend(), [&text](const ScreenInfo &s) { return s.isVirtual() || !s.now.on || (!text(s.name).isEmpty() && Labw10::screenState(text(s.name), s) == s.now); });
    if (same && !text(name).isEmpty())
        return request(name, true, next);
    make(name, Displays::lastState(name), next);
}

void VirtualDisplays::start() { bring(list()); }

void VirtualDisplays::add(const QString &wish, Done done)
{
    QString name;
    for (const QString &n : Displays::virtualNames())
        if (name.isEmpty() && !find(n))
            name = n;
    const bool another = !name.isEmpty();
    if (!another)
        name = list().isEmpty() ? Displays::virtualNames().last() : list().last();

    ScreenState state = another ? Displays::lastState(name) : find(name)->now;
    static const QRegularExpression size(QStringLiteral("(\\d{1,5})\\s*[x×]\\s*(\\d{1,5})")), rate(QStringLiteral("(?:@|\\s|^)([\\d.]{1,7})(?:\\s*hz)?\\s*$"), QRegularExpression::CaseInsensitiveOption);
    if (const auto m = size.match(wish); m.hasMatch())
        state.size = Displays::allowedSize({m.captured(1).toInt(), m.captured(2).toInt()});
    if (const auto m = rate.match(QString(wish).remove(size)); m.hasMatch())
        state.refresh = 1000 * Displays::allowedRate(m.captured(1).toDouble());
    if (!another) {
        const bool other = state != find(name)->now;
        if (!other)
            return done(true);
        return Outputs::instance()->apply(Displays::with(name, state), [done](bool ok) {
            if (ok)
                QTimer::singleShot(200, Outputs::instance(), &keep); // labwc first reports the new state
            done(ok);
        });
    }

    setList(list() << name);
    make(name, state, done);
}

void VirtualDisplays::remove(const QString &which, Done done)
{
    const QStringList known = list();
    QString name = which;
    for (const QString &n : Displays::virtualNames() + known)
        if (which.isEmpty() && find(n))
            name = n;
    QStringList rest = known;
    rest.removeAll(name);
    setList(rest);
    if (!Displays::virtualNames().contains(name) || !find(name))
        return done(true); // it is gone already

    const auto away = [name, done](bool) {
        request(name, false, [name, done](bool ok) {
            if (!ok)
                return done(false);
            Labw10::settings().remove(QStringLiteral("screens/") + name);
            arrange({}, {}, done);
        });
    };
    // If it is the only one that is on, the others have to come back first.
    const Displays::States states = Displays::now();
    const bool light = std::any_of(states.keyValueBegin(), states.keyValueEnd(), [&name](const auto &s) { return s.second.on && s.first != name; });
    light || states.size() < 2 ? away(true) : Outputs::instance()->apply(Displays::extended(), away);
}
