// SPDX-License-Identifier: GPL-2.0-or-later
#include "pages.h"

#include <QCoreApplication>

static QString tr(const char *text) { return QCoreApplication::translate("pages", text); }

const QList<Category> &categories()
{
    static const QList<Category> all = {
        {QStringLiteral("system"), QStringLiteral("system"), tr("System"), tr("Display")},
        {QStringLiteral("personalization"), QStringLiteral("personalization"), tr("Personalization"), tr("Background, lock screen, colors")},
        {QStringLiteral("update"), QStringLiteral("update"), tr("Update & Security"), tr("Activation")},
    };
    return all;
}

const QList<PageInfo> &pages()
{
    static const QList<PageInfo> all = {
        {QStringLiteral("fonts"), QStringLiteral("personalization"), QStringLiteral("fonts"), tr("Fonts"),
         {tr("Fonts|typeface text letters selawik segoe")}, newFontsPage},
        {QStringLiteral("activation"), QStringLiteral("update"), QStringLiteral("activation"), tr("Activation"),
         {tr("Watermark|activate linux windows license")}, newActivationPage},
#ifdef LABW10_TESTS
        {QStringLiteral("test"), QStringLiteral("personalization"), QStringLiteral("taskbar"), QStringLiteral("Taskbar"), {}, newTestPage},
#endif
    };
    return all;
}

const PageInfo *pageInfo(const QString &id)
{
    for (const PageInfo &p : pages())
        if (p.id == id)
            return &p;
    return nullptr;
}
