// SPDX-License-Identifier: GPL-2.0-or-later
// All pages of the app. Only settings that work are listed.
#pragma once
#include <QList>
#include <QString>
#include <QStringList>

class Page;

struct Category {
    QString id, symbol, title, about;
};

struct PageInfo {
    QString id, category, symbol, title;
    // For the search: titles of the entries, each with more words after a |
    QStringList entries;
    Page *(*create)();
    QStringList related = {}; // other pages that fit
    QList<std::pair<QString, QString>> help = {}; // questions, and the articles of the ArchWiki that answer them
    bool (*useful)() = [] { return true; }; // on this computer. Otherwise nothing leads to it
};

const QList<Category> &categories();
const QList<PageInfo> &pages();
const PageInfo *pageInfo(const QString &id);

Page *newActivationPage();
Page *newAdvancedDisplayPage();
Page *newDisplayPage();
Page *newEffectsPage();
Page *newBackgroundPage();
Page *newBatteryPage();
Page *newClipboardPage();
Page *newColorsPage();
Page *newFontsPage();
Page *newGraphicsPage();
Page *newLockScreenPage();
Page *newNightLightPage();
Page *newPowerPage();
Page *newStartMenuPage();
Page *newStartFoldersPage();
Page *newTaskbarPage();
Page *newTrayIconsPage();
Page *newSystemIconsPage();
#ifdef LABW10_TESTS
Page *newTestPage();
#endif
