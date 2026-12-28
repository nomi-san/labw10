// SPDX-License-Identifier: GPL-2.0-or-later
// What moves and what casts a shadow
#include "page.h"
#include "pages.h"
#include "store.h"

namespace {

class EffectsPage : public Page
{
    Q_OBJECT
public:
    EffectsPage()
    {
        const QString motion = QStringLiteral("effects/animations"), shadow = QStringLiteral("effects/shadows");
        heading(tr("Animations"), 16);
        toggle(tr("Show animations"), motion, true, 21);
        auto *saver = add(new Text(tr("Animations are off while battery saver is on."), Text::Grey), 8);
        const auto tell = [saver] { saver->setVisible(Store::isOn(QStringLiteral("power/saving"), false)); };
        connect(Store::instance(), &Store::changed, saver, tell);
        tell();
        box(motion, tr("Windows (opening, closing, minimizing and maximizing)"), QStringLiteral("effects/windows"), true, 14);
        box(motion, tr("Start menu, taskbar popups and notifications"), QStringLiteral("effects/popups"), true);
        box(motion, tr("Taskbar buttons"), QStringLiteral("effects/taskbar"), true);
        box(motion, tr("Menus, drop-down lists and tooltips"), QStringLiteral("effects/menus"), true);
        box(motion, tr("Buttons, scrolling and other controls in apps"), QStringLiteral("effects/controls"), true);

        heading(tr("Shadows"), 28);
        toggle(tr("Show shadows"), shadow, true, 21);
        box(shadow, tr("Under windows"), QStringLiteral("effects/windowShadow"), true, 14);
        box(shadow, tr("Under menus"), QStringLiteral("effects/menuShadow"), true);
        box(shadow, tr("Under the mouse pointer"), QStringLiteral("effects/pointerShadow"), false);
        box(shadow, tr("Under the names of desktop icons"), QStringLiteral("effects/iconShadow"), true);
    }

private:
    // It is grey while the main switch is off, but keeps its choice.
    void box(const QString &main, const QString &text, const QString &key, bool usual, int above = 4)
    {
        Check *c = check(text, key, usual, above);
        const auto offer = [c, main] { c->setEnabled(Store::isOn(main, true)); };
        connect(Store::instance(), &Store::changed, c, offer);
        offer();
    }
};
} // namespace

Page *newEffectsPage() { return new EffectsPage; }

#include "effects.moc"
