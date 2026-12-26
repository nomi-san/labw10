// SPDX-License-Identifier: GPL-2.0-or-later
// Prints how Task Manager puts processes together. Windows are missing here, so there are no apps.
// With a command line as argument, it starts that first, as the start menu does.
#include "common/appscope.h"
#include "common/apps.h"
#include "taskmgr/programs.h"
#include "taskmgr/units.h"

#include <QGuiApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <cstdio>

QSettings &state()
{
    static QSettings s(QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/labw10-test.ini"), QSettings::IniFormat);
    return s;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    Processes::instance();
    Units::instance();
    AppScope::install();
    if (argc > 1)
        Apps::run(QString::fromLocal8Bit(argv[1]));
    QTimer::singleShot(1200, &app, [] {
        Processes::instance()->refresh();
        auto all = Programs::all();
        std::sort(all.begin(), all.end(), [](const auto &a, const auto &b) { return a.kind != b.kind ? a.kind < b.kind : a.name < b.name; });
        for (const Program &g : all) {
            quint64 memory = 0;
            double cpu = 0;
            QStringList names;
            for (int pid : g.processes) {
                const Process p = Processes::instance()->all().value(pid);
                memory += p.memory;
                cpu += p.cpu;
                names << p.name;
            }
            std::printf("%-10s %-52s %5.1f%% %8.1f MB  %s (%s)\n", g.kind == Program::Application ? "app" : g.kind == Program::Background ? "background" : "system", qPrintable(g.name), cpu, double(memory) / 1048576, qPrintable(names.join(u' ')), qPrintable(Processes::instance()->all().value(g.processes.value(0)).unit));
        }
        std::printf("%d kernel threads, %.1f%% of the processor in all\n", Processes::instance()->kernelThreads(), Processes::instance()->cpu());
        QCoreApplication::quit();
    });
    return app.exec();
}
