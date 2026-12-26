// SPDX-License-Identifier: GPL-2.0-or-later
// A tray icon with a menu, for testing the taskbar. Prints what the user does with it.
// trayicon [name] [icon name]
#include <QtWidgets>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    const QStringList args = app.arguments();
    const QString name = args.value(1, "Test mail");
    app.setApplicationName(name);
    QMenu menu;
    menu.addAction(QIcon::fromTheme("document-open"), "Open", [] { puts("menu: open"); fflush(stdout); });
    menu.addAction("Disabled entry")->setEnabled(false);
    QMenu *sub = menu.addMenu("Status");
    for (const char *s : {"Online", "Away"}) {
        QAction *a = sub->addAction(s);
        a->setCheckable(true);
        a->setChecked(s[0] == 'O');
    }
    menu.addSeparator();
    menu.addAction("Quit", &app, &QApplication::quit);
    QSystemTrayIcon icon(QIcon::fromTheme(args.value(2, "internet-mail")));
    icon.setToolTip(name + "\n3 unread");
    icon.setContextMenu(&menu);
    QObject::connect(&icon, &QSystemTrayIcon::activated, [](QSystemTrayIcon::ActivationReason r) { printf("activated: %d\n", int(r)); fflush(stdout); });
    icon.show();
    return app.exec();
}
