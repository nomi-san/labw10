// SPDX-License-Identifier: GPL-2.0-or-later
#include "screens.h"
#include "data.h"
#include "displays.h"

#include <QGuiApplication>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>
#include <QTimer>

static const QString turns[] = {QStringLiteral("landscape"), QStringLiteral("portrait"), QStringLiteral("landscape-flipped"), QStringLiteral("portrait-flipped")};

ScreenState Labw10::screenState(const QString &text, const ScreenInfo &screen)
{
    ScreenState s = screen.now;
    if (!s.size.isValid())
        if (const ScreenMode *m = screen.preferred())
            s.size = m->size, s.refresh = m->refresh;
    s.on = true;
    static const QRegularExpression size(QStringLiteral("^(\\d+)x(\\d+)(?:@([\\d.]+))?$")), scale(QStringLiteral("^(\\d+)%$")), place(QStringLiteral("^([+-]\\d+)([+-]\\d+)$"));
    for (const QString &word : text.split(u' ', Qt::SkipEmptyParts)) {
        if (const auto m = size.match(word); m.hasMatch()) {
            s.size = {m.captured(1).toInt(), m.captured(2).toInt()};
            s.refresh = qRound(m.captured(3).toDouble() * 1000);
            if (const ScreenMode *own = screen.mode(s.size, s.refresh))
                s.refresh = own->refresh;
        } else if (const auto m = scale.match(word); m.hasMatch()) {
            s.scale = qBound(50, m.captured(1).toInt(), 400) / 100.0;
        } else if (const auto m = place.match(word); m.hasMatch()) {
            s.at = {m.captured(1).toInt(), m.captured(2).toInt()};
        } else if (word == u"off") {
            s.on = false;
        } else {
            for (int t = 0; t < 4; ++t)
                if (word == turns[t])
                    s.turn = ScreenState::Turn(t);
        }
    }
    return s;
}

QString Labw10::screenText(const ScreenState &s)
{
    QStringList words{QStringLiteral("%1x%2").arg(s.size.width()).arg(s.size.height())};
    if (s.refresh)
        words[0] += u'@' + QString::number(s.refresh / 1000.0, 'g', 6);
    words << QStringLiteral("%1%").arg(qRound(s.scale * 100)) << QString::asprintf("%+d%+d", s.at.x(), s.at.y());
    if (s.turn != ScreenState::Landscape)
        words << turns[s.turn];
    if (!s.on)
        words << QStringLiteral("off");
    return words.join(u' ');
}

int Labw10::recommendedScale(const ScreenInfo &s)
{
    const ScreenMode *m = s.preferred();
    if (!m || s.millimeters.width() < 100) // virtual screens and projectors do not know their size
        return 100;
    const double dpi = m->size.width() / (s.millimeters.width() / 25.4);
    // from laptops and monitors that are sold with Windows
    for (const auto &[upTo, percent] : {std::pair(125, 100), std::pair(150, 125), std::pair(220, 150), std::pair(275, 200), std::pair(300, 250)})
        if (dpi < upTo)
            return percent;
    return 300;
}

void Labw10::setUpScreens()
{
    static QHash<QString, QString> done; // screens that are connected, and what was applied to them
    static const bool once = [] { QObject::connect(Outputs::instance(), &Outputs::changed, [] { setUpScreens(); }); return true; }();
    Q_UNUSED(once)
    const auto &screens = Outputs::instance()->screens();
    QStringList names; // of the real ones: a virtual one comes and goes without changing the others
    for (const ScreenInfo &s : screens)
        if (!s.isVirtual())
            names << s.name;
    static QStringList before;
    const bool others = std::exchange(before, names) != names;
    // When a screen came or went, all of them get their places again.
    done.removeIf([others](const auto &entry) { return others || !Outputs::instance()->find(entry.key()); });

    QHash<QString, ScreenState> wanted;
    bool light = false, seen = false; // is any screen on afterwards, and a real one?
    bool placed = false; // has the user ever arranged them?
    for (const ScreenInfo &s : screens) {
        const QString text = settings().value(QStringLiteral("screens/") + s.name).toString().trimmed();
        placed |= !text.isEmpty();
        // A screen that nobody has set up yet only gets the scale that fits it.
        const bool fits = text.isEmpty() && (!s.now.on || s.now.scale != 1 || recommendedScale(s) == 100);
        if (fits || (done.contains(s.name) && done.value(s.name) == text)) {
            light |= s.now.on;
            seen |= s.now.on && !s.isVirtual();
            continue;
        }
        done.insert(s.name, text);
        ScreenState w = screenState(text, s);
        if (text.isEmpty())
            w.scale = recommendedScale(s) / 100.0;
        light |= w.on;
        seen |= w.on && !s.isVirtual();
        if (w != s.now)
            wanted.insert(s.name, w);
    }
    if (others && !placed && screens.size() > 1) { // side by side: the one of the laptop, then the others in the order they came
        QList<ScreenInfo> row = screens;
        std::stable_sort(row.begin(), row.end(), [](const ScreenInfo &a, const ScreenInfo &b) {
            return a.isBuiltIn() != b.isBuiltIn() ? a.isBuiltIn() : a.now.at.x() < b.now.at.x(); // labwc has put every new one to the right
        });
        int x = 0;
        for (const ScreenInfo &s : std::as_const(row)) {
            ScreenState w = wanted.value(s.name, s.now);
            if (!w.on)
                continue;
            w.at = {x, 0};
            x += w.room().width();
            wanted.insert(s.name, w);
        }
    }
    // The only screen that was on is gone, such as after a presentation. A virtual one alone is enough only for somebody who asks for it.
    if (!light || (others && !seen))
        wanted = Displays::extended();
    if (!wanted.isEmpty())
        Outputs::instance()->apply(wanted);
}

// Qt hears of a change a moment later than labwc has answered.
static bool isKnownToQt()
{
    for (const QScreen *q : QGuiApplication::screens())
        if (const ScreenInfo *s = Outputs::instance()->find(q->name()); s && s->now.on) {
            const QSize differs = q->size() - s->now.room();
            if (qAbs(differs.width()) > 1 || qAbs(differs.height()) > 1) // they round differently
                return false;
        }
    return true;
}

void Labw10::awaitScreens()
{
    QTimer limit;
    limit.setSingleShot(true);
    limit.start(1000);
    while (limit.isActive() && !(Outputs::instance()->isSettled() && isKnownToQt()))
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
}
