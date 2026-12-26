// SPDX-License-Identifier: GPL-2.0-or-later
#include "programs.h"
#include "common/apps.h"
#include "common/toplevels.h"
#include "units.h"

#include <QCoreApplication>
#include <QMultiHash>
#include <QSet>

quint64 Program::id() const
{
    const Process *p = processes.isEmpty() ? nullptr : Processes::instance()->byId([this] {
        const auto it = Processes::instance()->all().constFind(processes.first());
        return it == Processes::instance()->all().constEnd() ? 0 : it->id();
    }());
    return programBit | (p ? p->id() : 1);
}

namespace Programs {

static QString tr(const char *text) { return QCoreApplication::translate("Programs", text); }

static const App *appOf(const Process &p) { return Apps::instance()->byAppId(p.name); }

QString nameOf(const Process &p)
{
    static const QHash<QString, const char *> own = {
        {QStringLiteral("labwc"), QT_TRANSLATE_NOOP("Programs", "Desktop Window Manager")},
        {QStringLiteral("labw10-shell"), QT_TRANSLATE_NOOP("Programs", "Taskbar and Start")},
        {QStringLiteral("lxqt-policykit-agent"), QT_TRANSLATE_NOOP("Programs", "Password prompt")},
    };
    if (const char *n = own.value(p.name))
        return tr(n);
    const App *a = appOf(p);
    return a && !a->hidden ? a->name : p.name;
}

QIcon iconOf(const Process &p)
{
    // Helpers are not in the start menu, and what they name as their icon is a symbol. They look like programs without one.
    const App *a = appOf(p);
    return Apps::icon(a && !a->hidden ? a->icon : QString());
}

// Parts of the desktop that a user starts without knowing it
static bool isDesktop(const Process &p)
{
    static const QSet<QString> names = {QStringLiteral("labwc"), QStringLiteral("labw10-shell"), QStringLiteral("labw10-session"), QStringLiteral("labw10-vmware-wake"),
                                        QStringLiteral("lxqt-policykit-agent"), QStringLiteral("Xwayland"), QStringLiteral("dbus-run-session")};
    return names.contains(p.name);
}

std::vector<Program> all()
{
    const QHash<int, Process> &processes = Processes::instance()->all();
    const uint me = Processes::me();

    QMultiHash<int, Toplevel *> windows;
    QHash<QString, int> scopes; // of programs with windows
    for (Toplevel *w : Toplevels::instance()->windows())
        if (const auto p = processes.constFind(w->pid); p != processes.constEnd()) {
            windows.insert(w->pid, w);
            if (p->unit.startsWith(u"app-") && p->unit.endsWith(u".scope"))
                scopes.insert(p->unit, w->pid);
        }
    // A process belongs to its closest ancestor with a window, unless that is only the one that started it as its own program.
    const auto withWindow = [&](const Process &p) {
        const Process *q = &p;
        for (int steps = 0; q && steps < 64; ++steps) {
            if (windows.contains(q->pid))
                return q->pid;
            const auto up = processes.constFind(q->parent);
            q = up == processes.constEnd() ? nullptr : &*up;
        }
        return scopes.value(p.unit);
    };

    QHash<QString, Program> found;
    for (const Process &p : processes) {
        const bool desktop = p.owner == me && isDesktop(p);
        QString key;
        Program::Kind kind = Program::Background;
        const int window = p.owner == me && !desktop ? withWindow(p) : 0;
        if (window) {
            key = QStringLiteral("window %1").arg(window);
            kind = Program::Application;
        } else {
            const bool service = p.unit.endsWith(u".service") || p.unit == u"init.scope";
            const bool scope = p.unit.startsWith(u"app-") && p.unit.endsWith(u".scope");
            if (p.owner != me || desktop || p.plumbing || !p.ofUser && service)
                kind = Program::System;
            if (desktop)
                key = QStringLiteral("process %1").arg(p.pid);
            else if (service || scope)
                key = (p.ofUser ? QStringLiteral("user ") : QStringLiteral("system ")) + p.unit;
            else { // a program without a unit of its own takes the copies of itself along that it has started
                const Process *top = &p;
                for (auto up = processes.constFind(p.parent); up != processes.constEnd() && up->name == top->name && up->owner == top->owner; up = processes.constFind(top->parent))
                    top = &*up;
                key = QStringLiteral("process %1").arg(top->pid);
            }
        }
        Program &g = found[key];
        g.kind = kind;
        g.processes << p.pid;
        g.isShell |= desktop && p.name == u"labw10-shell";
    }

    std::vector<Program> out;
    out.reserve(size_t(found.size()) + 1);
    for (Program &g : found) {
        std::sort(g.processes.begin(), g.processes.end(), [&](int a, int b) {
            const bool wa = windows.contains(a), wb = windows.contains(b);
            return wa != wb ? wa : processes[a].start != processes[b].start ? processes[a].start < processes[b].start : a < b;
        });
        const Process &main = *processes.constFind(g.processes.first());
        if (g.kind == Program::Application) {
            for (int pid : std::as_const(g.processes))
                for (Toplevel *w : windows.values(pid))
                    g.windows << w;
            const App *a = Apps::instance()->byAppId(g.windows.first()->appId);
            if (!a)
                a = appOf(main);
            g.name = a ? a->name : g.windows.first()->title;
            g.icon = Apps::icon(a ? a->icon : g.windows.first()->appId);
        } else {
            const QString service = main.unit.endsWith(u".service") ? Units::instance()->description(main.unit, main.ofUser) : QString();
            g.name = !service.isEmpty() && !appOf(main) ? service : main.unit == u"init.scope" ? (main.ofUser ? tr("Service manager for your programs") : tr("Service manager of the system")) : nameOf(main);
            g.icon = iconOf(main);
        }
        out.push_back(std::move(g));
    }
    Program kernel;
    kernel.kind = Program::System;
    kernel.name = tr("System");
    kernel.icon = Apps::icon({});
    out.push_back(std::move(kernel));
    return out;
}

} // namespace Programs
