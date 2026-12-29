// SPDX-License-Identifier: GPL-2.0-or-later
#include "changescreens.h"
#include "controls.h"
#include "dialog.h"

#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <memory>

using Displays::States;

// Where a question stands: on the screen that has changed, but not where nobody sees it
static QScreen *placeFor(const QString &changed)
{
    QScreen *best = QGuiApplication::primaryScreen();
    int most = -1;
    for (QScreen *s : QGuiApplication::screens()) {
        const ScreenInfo *i = Outputs::instance()->find(s->name());
        const int points = 2 * (i && !i->isVirtual()) + (s->name() == changed);
        if (points > most)
            best = s, most = points;
    }
    return best;
}

static void keepOrRevert(QWidget *window, const States &before, const QString &screen, std::function<void(bool)> done)
{
    const auto tr = [](const char *text) { return QCoreApplication::translate("display", text); };
    auto *text = new Text(QStringLiteral(" "), Text::Body);
    auto *left = new QTimer;
    auto *d = new Dialog(window, tr("Keep these display settings?"), text, {tr("Keep changes"), tr("Revert")}, [before, done](int button) {
        if (button != 0)
            return Outputs::instance()->apply(before);
        Displays::save();
        done(true);
    }, placeFor(screen));
    left->setParent(d);
    const auto seconds = std::make_shared<int>(15);
    const auto count = [text, d, seconds, tr] {
        if (*seconds < 1)
            return d->choose(1);
        text->setText(tr("Reverting to previous display settings in %1 seconds.").arg((*seconds)--, 2));
    };
    QObject::connect(left, &QTimer::timeout, d, count);
    count();
    left->start(1000);
    d->setFocusOn(1); // a second Enter too many does no harm
}

void changeScreens(QWidget *window, const States &to, const QString &screen, bool ask, std::function<void(bool)> done)
{
    const States before = Displays::now();
    if (before == to)
        return;
    if (Displays::use() == Displays::Extended)
        Displays::save(); // so that they come back like this, also if nobody has ever arranged them
    QObject *owner = window ? static_cast<QObject *>(window) : qApp;
    Outputs::instance()->apply(to, [owner = QPointer(owner), window, before, screen, ask, done](bool ok) {
        if (!owner)
            return;
        if (!ok)
            return done(false);
        QTimer::singleShot(200, owner, [window, before, screen, ask, done] { // labwc first reports the new state
            if (ask)
                return keepOrRevert(window, before, screen, done);
            Displays::save();
            done(true);
        });
    });
}
