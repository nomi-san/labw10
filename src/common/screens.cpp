// SPDX-License-Identifier: GPL-2.0-or-later
#include "screens.h"
#include "data.h"

#include <QRegularExpression>
#include <QSettings>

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

void Labw10::setUpScreens()
{
    static QHash<QString, QString> done; // screens that are connected, and what was applied to them
    static const bool once = [] { QObject::connect(Outputs::instance(), &Outputs::changed, [] { setUpScreens(); }); return true; }();
    Q_UNUSED(once)
    const auto &screens = Outputs::instance()->screens();
    QStringList names;
    for (const ScreenInfo &s : screens)
        names << s.name;
    names.sort();
    static QStringList before;
    if (std::exchange(before, names) != names)
        done.clear(); // a screen came or went, so all of them get their places again

    QHash<QString, ScreenState> wanted;
    bool light = false; // is any screen on afterwards?
    for (const ScreenInfo &s : screens) {
        const QString text = settings().value(QStringLiteral("screens/") + s.name).toString().trimmed();
        if (text.isEmpty() || done.value(s.name) == text) {
            light |= s.now.on;
            continue;
        }
        done.insert(s.name, text);
        const ScreenState w = screenState(text, s);
        light |= w.on;
        if (w != s.now)
            wanted.insert(s.name, w);
    }
    if (!light) // the only screen that was on is gone, such as after a presentation
        for (const ScreenInfo &s : screens) {
            ScreenState w = wanted.value(s.name, screenState(settings().value(QStringLiteral("screens/") + s.name).toString(), s));
            w.on = true;
            wanted.insert(s.name, w);
        }
    if (!wanted.isEmpty())
        Outputs::instance()->apply(wanted);
}
