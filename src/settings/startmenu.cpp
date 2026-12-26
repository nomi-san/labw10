// SPDX-License-Identifier: GPL-2.0-or-later
// What the start menu shows, and which folders its sidebar has
#include "page.h"
#include "pages.h"
#include "store.h"

Page *newStartMenuPage()
{
    auto *p = new Page;
    p->toggle(QCoreApplication::translate("StartMenuPage", "Show more tiles on Start"), QStringLiteral("start/moreTiles"), false, 5);
    p->toggle(QCoreApplication::translate("StartMenuPage", "Show app list in Start menu"), QStringLiteral("start/appList"), true, 10);
    p->toggle(QCoreApplication::translate("StartMenuPage", "Show recently added apps"), QStringLiteral("start/recentlyAdded"), true, 10);
    p->toggle(QCoreApplication::translate("StartMenuPage", "Show most used apps"), QStringLiteral("start/mostUsed"), false, 10);
    p->link(QCoreApplication::translate("StartMenuPage", "Choose which folders appear on Start"), QStringLiteral("start-folders"), 10);
    return p;
}

Page *newStartFoldersPage()
{
    auto *p = new Page;
    const QString key = QStringLiteral("start/folders");
    const std::pair<const char *, QString> folders[] = {
        {"explorer", QCoreApplication::translate("StartFoldersPage", "File manager")}, {"settings", QCoreApplication::translate("StartFoldersPage", "Settings")},
        {"documents", QCoreApplication::translate("StartFoldersPage", "Documents")}, {"downloads", QCoreApplication::translate("StartFoldersPage", "Downloads")},
        {"music", QCoreApplication::translate("StartFoldersPage", "Music")}, {"pictures", QCoreApplication::translate("StartFoldersPage", "Pictures")},
        {"videos", QCoreApplication::translate("StartFoldersPage", "Videos")}, {"personal", QCoreApplication::translate("StartFoldersPage", "Personal folder")}};
    for (const auto &[id, text] : folders) {
        const QString name = QString::fromLatin1(id);
        auto *t = p->add(new Toggle(text), id == folders[0].first ? 20 : 10);
        t->setChecked(Store::get(key).toStringList().contains(name));
        QObject::connect(t, &QCheckBox::toggled, t, [key, name](bool on) {
            QStringList all = Store::get(key).toStringList();
            all.removeAll(name);
            if (on)
                all << name;
            Store::set(key, all);
        });
    }
    return p;
}
