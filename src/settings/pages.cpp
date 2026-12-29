// SPDX-License-Identifier: GPL-2.0-or-later
#include "pages.h"
#include "common/battery.h"
#include "common/nightlight.h"

#include <QCoreApplication>

static QString tr(const char *text) { return QCoreApplication::translate("pages", text); }

const QList<Category> &categories()
{
    static const QList<Category> all = {
        {QStringLiteral("system"), QStringLiteral("system"), tr("System"), tr("Display, power")},
        {QStringLiteral("personalization"), QStringLiteral("personalization"), tr("Personalization"), tr("Background, lock screen, colors")},
        {QStringLiteral("ease"), QStringLiteral("ease"), tr("Ease of Access"), tr("Visual effects")},
        {QStringLiteral("update"), QStringLiteral("update"), tr("Update & Security"), tr("Activation")},
    };
    return all;
}

const QList<PageInfo> &pages()
{
    static const QList<PageInfo> all = {
        {QStringLiteral("display"), QStringLiteral("system"), QStringLiteral("display"), tr("Display"),
         {tr("Change brightness for the built-in display|screen dim bright"), tr("Change the size of text, apps, and other items|scale scaling dpi zoom bigger"),
          tr("Display resolution|screen size pixels"), tr("Display orientation|rotate turn portrait landscape"),
          tr("Multiple displays|second screen monitor extend duplicate projector"), tr("Rearrange your displays|second screen monitor arrange order")}, newDisplayPage,
         {QStringLiteral("powersleep"), QStringLiteral("effects")}, {{tr("Fixing screen brightness"), QStringLiteral("Backlight")}, {tr("Making blurry programs sharp"), QStringLiteral("HiDPI")}}},
        {QStringLiteral("nightlight"), {}, QStringLiteral("display"), tr("Night light settings"),
         {tr("Strength|blue light warm color temperature eyes sleep"), tr("Schedule night light|blue light warm color temperature sunset sunrise hours")}, newNightLightPage, {}, {},
         [] { return NightLight::available(); }},
        {QStringLiteral("display-advanced"), {}, QStringLiteral("display"), tr("Advanced display settings"),
         {tr("Refresh rate|hertz hz monitor")}, newAdvancedDisplayPage},
        {QStringLiteral("display-graphics"), {}, QStringLiteral("display"), tr("Graphics settings"),
         {tr("Variable refresh rate|vrr adaptive sync freesync g-sync games hertz"), tr("Hardware-accelerated GTK 4 apps|gpu card acceleration memory gnome")}, newGraphicsPage},
        {QStringLiteral("powersleep"), QStringLiteral("system"), QStringLiteral("power"), tr("Power & sleep"),
         {tr("On battery power, turn off after|screen display monitor dark black time energy"), tr("When plugged in, turn off after|screen display monitor dark black time energy"),
          tr("On battery power, PC goes to sleep after|suspend standby time energy"), tr("When plugged in, PC goes to sleep after|suspend standby time energy"),
          tr("Power mode|performance energy battery life speed fast slow economical balanced saver")}, newPowerPage,
         {QStringLiteral("battery"), QStringLiteral("display"), QStringLiteral("lockscreen")}, {{tr("Fixing problems with sleep"), QStringLiteral("Power_management/Suspend_and_hibernate#Troubleshooting")}}},
        {QStringLiteral("battery"), QStringLiteral("system"), QStringLiteral("laptop-battery"), tr("Battery"),
         {tr("Battery saver|energy power low economical charge"), tr("Turn battery saver on automatically at|percent low charge"),
          tr("Lower screen brightness while in battery saver|dark dim display")}, newBatteryPage,
         {QStringLiteral("powersleep"), QStringLiteral("display")}, {{tr("Getting more from your battery"), QStringLiteral("Power_management#Power_saving")}},
         [] { return Battery::instance()->present(); }},
        {QStringLiteral("clipboard"), QStringLiteral("system"), QStringLiteral("clipboard"), tr("Clipboard"),
         {tr("Clipboard history|copy cut paste win v items"), tr("Clear clipboard data|copy cut paste delete remove items")}, newClipboardPage, {},
         {{tr("Pasting with a middle click"), QStringLiteral("Clipboard#Selections")}, {tr("Using the clipboard in scripts"), QStringLiteral("Clipboard#Tools")}}},
        {QStringLiteral("background"), QStringLiteral("personalization"), QStringLiteral("background"), tr("Background"),
         {tr("Background|wallpaper desktop picture photo slideshow solid color"), tr("Choose a fit|fill stretch tile center span wallpaper"), tr("Shuffle|slideshow random"), tr("Desktop icon settings|this pc computer recycle bin user files trash")}, newBackgroundPage,
         {QStringLiteral("colors"), QStringLiteral("lockscreen")}},
        {QStringLiteral("colors"), QStringLiteral("personalization"), QStringLiteral("colors"), tr("Colors"),
         {tr("Accent colors|theme blue red green"), tr("Automatically pick an accent color from my background"), tr("Custom color|accent"),
          tr("Start, taskbar, and action center|accent color"), tr("Title bars and window borders|accent color")}, newColorsPage,
         {QStringLiteral("background"), QStringLiteral("taskbar")}, {{tr("Using a dark theme in every program"), QStringLiteral("Dark_mode_switching")}}},
        {QStringLiteral("lockscreen"), QStringLiteral("personalization"), QStringLiteral("lockscreen"), tr("Lock screen"),
         {tr("Lock screen|background picture photo spotlight sign-in"), tr("Show lock screen background picture on the sign-in screen|login password")}, newLockScreenPage,
         {QStringLiteral("background"), QStringLiteral("powersleep")}},
        {QStringLiteral("fonts"), QStringLiteral("personalization"), QStringLiteral("fonts"), tr("Fonts"),
         {tr("Fonts|typeface text letters selawik segoe")}, newFontsPage,
         {QStringLiteral("display")}, {{tr("Adding new fonts"), QStringLiteral("Fonts#Installation")}}},
        {QStringLiteral("start"), QStringLiteral("personalization"), QStringLiteral("start"), tr("Start"),
         {tr("Show more tiles on Start"), tr("Show app list in Start menu"), tr("Show recently added apps"), tr("Show most used apps")}, newStartMenuPage,
         {QStringLiteral("taskbar")}, {{tr("Adding a program to Start"), QStringLiteral("Desktop_entries")}}},
        {QStringLiteral("start-folders"), {}, QStringLiteral("start"), tr("Choose which folders appear on Start"),
         {tr("Documents|start menu sidebar folder"), tr("Downloads|start menu sidebar folder"), tr("Pictures|start menu sidebar folder")}, newStartFoldersPage},
        {QStringLiteral("taskbar"), QStringLiteral("personalization"), QStringLiteral("taskbar"), tr("Taskbar"),
         {tr("Automatically hide the taskbar|autohide"), tr("Use small taskbar buttons|size icons"), tr("Taskbar location on screen|position left top right bottom move"),
          tr("Show taskbar on all displays|second screen monitor"), tr("Show taskbar buttons on|second screen monitor windows")}, newTaskbarPage,
         {QStringLiteral("start"), QStringLiteral("colors")}},
        {QStringLiteral("taskbar-icons"), {}, QStringLiteral("taskbar"), tr("Select which icons appear on the taskbar"),
         {tr("Always show all icons in the notification area|tray hidden")}, newTrayIconsPage},
        {QStringLiteral("taskbar-system"), {}, QStringLiteral("taskbar"), tr("Turn system icons on or off"),
         {tr("Clock|tray time"), tr("Volume|tray sound speaker"), tr("Network|tray wifi"), tr("Action Center|tray notifications")}, newSystemIconsPage},
        {QStringLiteral("effects"), QStringLiteral("ease"), QStringLiteral("effects"), tr("Visual effects"),
         {tr("Show animations|motion effects performance reduce turn off fade slide"), tr("Windows (opening, closing, minimizing and maximizing)|animations motion restore snap fade"),
          tr("Start menu, taskbar popups and notifications|animations motion slide fade"),
          tr("Taskbar buttons|animations motion highlight icon"), tr("Menus, drop-down lists and tooltips|animations motion fade slide"),
          tr("Buttons, scrolling and other controls in apps|animations motion smooth"), tr("Show shadows|effects performance drop shadow turn off"),
          tr("Under windows|drop shadow"), tr("Under menus|drop shadow lists tooltips"), tr("Under the mouse pointer|drop shadow cursor"),
          tr("Under the names of desktop icons|drop shadow labels")}, newEffectsPage,
         {QStringLiteral("display")}},
        {QStringLiteral("activation"), QStringLiteral("update"), QStringLiteral("activation"), tr("Activation"),
         {tr("Watermark|activate linux windows license")}, newActivationPage},
    };
#ifdef LABW10_TESTS
    static const QList<PageInfo> withTest = all + QList<PageInfo>{{QStringLiteral("test"), QStringLiteral("personalization"), QStringLiteral("taskbar"), QStringLiteral("Taskbar"), {}, newTestPage}};
    if (QCoreApplication::arguments().contains(QStringLiteral("test"))) // only when it is asked for
        return withTest;
#endif
    return all;
}

const PageInfo *pageInfo(const QString &id)
{
    for (const PageInfo &p : pages())
        if (p.id == id)
            return &p;
    return nullptr;
}
