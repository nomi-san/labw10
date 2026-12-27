// SPDX-License-Identifier: GPL-2.0-or-later
#include "question.h"
#include "common/apps.h"

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <pwd.h>

static QString tr(const char *text) { return QCoreApplication::translate("Question", text); }

Question Question::read(const QByteArray &data)
{
    Question q;
    const QByteArrayList parts = data.split('\0');
    for (qsizetype i = 0; i + 1 < parts.size(); i += 2) {
        const QByteArray &name = parts[i], &value = parts[i + 1];
        if (name == "action")
            q.action = QString::fromUtf8(value);
        else if (name == "message")
            q.message = QString::fromUtf8(value);
        else if (name == "cookie")
            q.cookie = value;
        else if (name == "user" && !q.users.contains(value.toUInt()) && getpwuid(value.toUInt()))
            q.users << value.toUInt();
        else if (name == "polkit.subject-pid")
            q.askingProcess = value.toInt();
        else if (name == "polkit.caller-pid")
            q.servingProcess = value.toInt();
    }
    return q;
}

// Programs choose parts of these texts. Characters that cannot be seen could hide a piece of a command or turn its order around,
// so they are written as numbers.
static QString readable(const QString &text, bool lines)
{
    QString out;
    for (const char32_t c : text.toUcs4()) {
        bool shown = true;
        switch (QChar::category(c)) {
        case QChar::Other_Control: shown = lines && c == U'\n'; break;
        case QChar::Other_Format: shown = lines && c >= 0x200c && c <= 0x200f; break; // some languages need these
        case QChar::Separator_Line: case QChar::Separator_Paragraph: case QChar::Other_Surrogate: case QChar::Other_PrivateUse: case QChar::Other_NotAssigned: shown = false; break;
        default: break;
        }
        out += shown ? QString::fromUcs4(&c, 1) : QStringLiteral("\\u{%1}").arg(uint(c), 0, 16);
    }
    static constexpr int start = 3000, end = 900;
    if (out.size() > start + end + 100)
        out = out.first(start) + u'\n' + tr("[%1 more characters]").arg(out.size() - start - end) + u'\n' + out.last(end);
    return out;
}

// ------------------------------------------------------------------------------------------------- who asks

namespace {
struct Process {
    QString name, scope;
    QStringList command;
    int parent = 0;
    bool isRoot = false;
};
} // namespace

static QByteArray contents(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

static Process process(int pid)
{
    const QString folder = QStringLiteral("/proc/%1/").arg(pid);
    const QByteArray stat = contents(folder + QStringLiteral("stat"));
    const qsizetype from = stat.indexOf('('), to = stat.lastIndexOf(')');
    if (from < 0 || to < from)
        return {};
    Process p{QString::fromUtf8(stat.sliced(from + 1, to - from - 1)), QString::fromUtf8(contents(folder + QStringLiteral("cgroup"))).trimmed().section(u'/', -1),
              QString::fromUtf8(contents(folder + QStringLiteral("cmdline"))).split(u'\0')};
    p.command.removeLast(); // what comes after the last zero byte
    p.parent = stat.sliced(to + 1).simplified().split(' ').value(1).toInt();
    const QByteArray status = contents(folder + QStringLiteral("status"));
    const qsizetype ids = status.indexOf("\nUid:");
    p.isRoot = ids >= 0 && status.sliced(ids + 5).simplified().split(' ').value(1) == "0"; // the one that counts
    return p;
}

static const App *appOf(const Process &p)
{
    const QString file = p.command.value(0).section(u'/', -1);
    if (file == u"labw10-taskmgr" && p.command.value(1) == u"--run")
        return Apps::instance()->byId(QStringLiteral("labw10-run"));
    // These run others, so their name says nothing.
    static const QSet<QString> general = {QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("dash"), QStringLiteral("zsh"), QStringLiteral("fish"), QStringLiteral("env"), QStringLiteral("xdg-open"),
                                          QStringLiteral("python"), QStringLiteral("python3"), QStringLiteral("perl"), QStringLiteral("java"), QStringLiteral("gjs"), QStringLiteral("flatpak"), QStringLiteral("bwrap"),
                                          QStringLiteral("sudo"), QStringLiteral("pkexec"), QStringLiteral("systemctl"), QStringLiteral("loginctl")};
    for (const QString &name : {p.name, file})
        if (!general.contains(name))
            if (const App *a = Apps::instance()->byAppId(name))
                return a;
    // The start menu puts each program into a group with its name. systemd wants some letters of it written as \x2d.
    static const QRegularExpression group(QStringLiteral("^app-(?:labw10-)?(.+)-\\d+\\.scope$")), code(QStringLiteral("\\\\x([0-9a-f]{2})"));
    QString id = group.match(p.scope).captured(1);
    for (auto m = code.match(id); m.hasMatch(); m = code.match(id, m.capturedStart() + 1))
        id.replace(m.capturedStart(), m.capturedLength(), QChar(m.captured(1).toInt(nullptr, 16)));
    return Apps::instance()->byAppId(id);
}

QString Question::asker() const
{
    const Process first = process(askingProcess);
    if (first.name == u"labw10-shell")
        return tr("Taskbar and Start");
    // Programs often let others do such work, for example a terminal its shell. So the parents count too.
    QString name = first.name;
    Process p = first;
    for (int steps = 0; steps < 16 && !p.name.isEmpty() && p.name != u"labwc" && p.name != u"labw10-shell" && p.name != u"systemd"; ++steps) {
        if (const App *a = appOf(p)) {
            name = a->name;
            break;
        }
        p = process(p.parent);
    }
    return readable(name, false).left(80);
}

// ------------------------------------------------------------------------------------------------- what it wants

static const auto pkexec = QStringLiteral("org.freedesktop.policykit.exec");

// What pkexec would start, and as which user. Empty if somebody else asks, or if polkit's own text does not agree with it.
QStringList Question::rootCommand(QString *user) const
{
    const Process p = action == pkexec ? process(servingProcess) : Process();
    if (!p.isRoot)
        return {};
    // These are all the options that count for pkexec. Anything else is the program, even if its name looks like an option.
    QStringList own{QStringLiteral("pkexec"), QStringLiteral("--keep-cwd")};
    bool keepsFolder = false;
    qsizetype i = 1;
    for (; i < p.command.size(); ++i) {
        if ((p.command[i] == u"--user" || p.command[i] == u"-u") && i + 1 < p.command.size())
            *user = p.command[++i];
        else if (p.command[i] == own.last())
            keepsFolder = true;
        else if (p.command[i] != u"--disable-internal-agent")
            break;
    }
    QStringList command = p.command.sliced(qMin(i, p.command.size()));
    if (command.isEmpty())
        return {};
    // pkexec looks for a program without a path by itself. The path that it has found is the first one in polkit's text:
    // "Authentication is needed to run `/usr/bin/id -u' as the super user". Later ones do not count, they are arguments.
    if (!command.first().startsWith(u'/')) {
        const QRegularExpression found(QStringLiteral("^[^/]*(/\\S*/%1)(?![\\w./-])").arg(QRegularExpression::escape(command.first())));
        command.first() = found.match(message).captured(1);
    }
    // Of a long command, polkit's text has the first 38 and the last 37 bytes.
    QByteArray known = command.join(u' ').toUtf8();
    if (known.size() > 80)
        known = known.first(38) + " ... " + known.last(37);
    if (command.first().isEmpty() || !message.contains(QString::fromUtf8(known)))
        return {};
    return keepsFolder ? own + command : command; // with this option, the program may read files from the folder of whoever asks
}

QString Question::text() const
{
    // Polkit's own text cuts long commands in the middle, so this one shows everything.
    QString user;
    QStringList command = rootCommand(&user);
    if (command.isEmpty())
        return readable(message, action != pkexec);
    // This program and our displays come before what was typed under "Run".
    const QString display = qEnvironmentVariable("WAYLAND_DISPLAY"), socket = display.startsWith(u'/') ? display : qEnvironmentVariable("XDG_RUNTIME_DIR") + u'/' + display;
    if (command.size() > 3 && command[0] == QStringLiteral(LABW10_LIBEXEC "/labw10-as-root") && command[1] == socket && command[2] == qEnvironmentVariable("DISPLAY"))
        command.remove(0, 3);
    static const QRegularExpression special(QStringLiteral("[\\s\"'`$\\\\&|;<>()*?\\[\\]{}!#~]|^$"));
    for (QString &word : command) // as one would type it in a terminal
        if (word.contains(special))
            word = u'\'' + word.replace(u'\'', QStringLiteral("'\\''")) + u'\'';
    const QString who = asker().isEmpty() ? tr("A program") : asker();
    return (user.isEmpty() || user == u"root" ? tr("%1 is trying to start a program with sudo privileges:").arg(who) : tr("%1 is trying to start a program as the user %2:").arg(who, user))
        + u'\n' + readable(command.join(u' '), false);
}
