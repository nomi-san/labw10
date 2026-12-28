// SPDX-License-Identifier: GPL-2.0-or-later
#include "effects.h"
#include "data.h"

#include <QElapsedTimer>
#include <QSettings>

namespace Effects {

static const struct { const char *key; Effect main; bool usual = true; } boxes[] = { // in the order of the enum
    {"effects/animations", Motion}, {"effects/windows", Motion}, {"effects/popups", Motion}, {"effects/taskbar", Motion},
    {"effects/menus", Motion}, {"effects/controls", Motion}, {"effects/shadows", Shadow}, {"effects/windowShadow", Shadow},
    {"effects/menuShadow", Shadow}, {"effects/pointerShadow", Shadow, false}, {"effects/iconShadow", Shadow}};

bool on(Effect effect)
{
    // Most programs do not watch the file. To look whether it is a new one takes only a few microseconds.
    static QElapsedTimer looked;
    if (!looked.isValid() || looked.hasExpired(200)) {
        Labw10::settings().sync();
        looked.start();
    }
    const auto isSet = [](Effect e) { return Labw10::settings().value(QLatin1String(boxes[e].key), boxes[e].usual).toBool(); };
    if (boxes[effect].main == Motion && Labw10::settings().value(QStringLiteral("power/saving")).toBool()) // battery saver
        return false;
    return isSet(effect) && isSet(boxes[effect].main);
}

} // namespace Effects
