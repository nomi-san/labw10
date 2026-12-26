// SPDX-License-Identifier: GPL-2.0-or-later
// The Taskbar page of Windows 10 with all its entries, to compare the controls of the Settings app with a screenshot.
// "labw10-settings test" shows it in builds with -DLABW10_TESTS=ON.
#include "page.h"
#include "pages.h"

Page *newTestPage()
{
    auto *p = new Page;
    const auto toggle = [p](const char *title, bool on, int above) {
        auto *t = p->add(new Toggle(QString::fromUtf8(title)), above);
        t->setChecked(on);
        return t;
    };
    toggle("Lock the taskbar", true, 5);
    toggle("Automatically hide the taskbar in desktop mode", false, 10);
    toggle("Automatically hide the taskbar in tablet mode", false, 10);
    toggle("Use small taskbar buttons", false, 10);
    toggle("Use Peek to preview the desktop when you move your mouse to the Show desktop button at the end of the taskbar", false, 10);
    toggle("Replace Command Prompt with Windows PowerShell in the menu when I right-click the start button or press Windows key+X", true, 10);
    toggle("Show badges on taskbar buttons", true, 10);
    p->add(new Combo(QStringLiteral("Taskbar location on screen"), 340), 10)->setItems({QStringLiteral("Left"), QStringLiteral("Top"), QStringLiteral("Right"), QStringLiteral("Bottom")}, 3);
    p->add(new Combo(QStringLiteral("Combine taskbar buttons"), 448), 28)->setItems({QStringLiteral("Always, hide labels"), QStringLiteral("Never")}, 0);
    p->link(QStringLiteral("How do I customize taskbars?"), {}, 28);
    p->heading(QStringLiteral("Notification area"), 39);
    p->link(QStringLiteral("Select which icons appear on the taskbar"), {}, 20);
    p->link(QStringLiteral("Turn system icons on or off"), {}, 20);
    // and what other pages have
    p->heading(QStringLiteral("More"), 43);
    p->add(new Check(QStringLiteral("Automatically pick an accent color from my background")), 20);
    auto *c = p->add(new Check(QStringLiteral("Start, taskbar, and action center")), 12);
    c->setChecked(true);
    c = p->add(new Check(QStringLiteral("Make this my main display")), 12);
    c->setChecked(true);
    c->setEnabled(false);
    p->add(new Radio(QStringLiteral("Light")), 12);
    p->add(new Radio(QStringLiteral("Dark")), 12)->setChecked(true);
    toggle("Hover to open news and interests from the taskbar", false, 12)->setEnabled(false);
    toggle("Power", true, 12)->setEnabled(false);
    p->add(new Slider(QStringLiteral("Strength")), 20)->setValue(21);
    p->add(new Button(QStringLiteral("Turn off now")), 20);
    auto *off = p->add(new Combo({}, 125), 20);
    off->setItems({QStringLiteral("Icon and text")}, 0);
    off->setEnabled(false);
    return p;
}
