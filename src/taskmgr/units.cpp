// SPDX-License-Identifier: GPL-2.0-or-later
#include "units.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>

static QDBusMessage call(const char *method)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"), QStringLiteral("org.freedesktop.systemd1.Manager"), QLatin1StringView(method));
    m.setAutoStartService(false); // it is there or it is not
    return m;
}

Units *Units::instance()
{
    static auto *u = new Units;
    return u;
}

QDBusConnection Units::bus(bool ofUser) { return ofUser ? QDBusConnection::sessionBus() : QDBusConnection::systemBus(); }

Units::Units()
{
    for (bool ofUser : {false, true})
        bus(ofUser).connect(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"), QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("JobRemoved"),
                            this, SLOT(jobDone(uint, QDBusObjectPath, QString, QString)));
    refresh();
}

QString Units::description(const QString &name, bool ofUser) const { return m_units[ofUser].value(name).description; }

QList<Unit> Units::services()
{
    if (!std::exchange(m_askedFiles, true))
        refreshFiles();
    QList<Unit> all;
    for (int of = 0; of < 2; ++of) {
        for (const Unit &u : std::as_const(m_units[of]))
            if (u.name.endsWith(u".service"))
                all << u;
        for (const Unit &u : std::as_const(m_files[of]))
            if (!m_units[of].contains(u.name))
                all << u;
    }
    return all;
}

void Units::refresh()
{
    ask(false);
    ask(true);
}

void Units::refreshFiles()
{
    askFiles(false);
    askFiles(true);
}

static Unit::State stateOf(const QString &active, const QString &sub)
{
    return active == u"active" ? sub == u"exited" ? Unit::Finished : Unit::Running : active == u"reloading" || active == u"refreshing" ? Unit::Running : active == u"activating" ? Unit::Starting
        : active == u"deactivating" ? Unit::Stopping : active == u"failed" ? Unit::Failed : Unit::Stopped;
}

void Units::ask(bool ofUser)
{
    QDBusMessage m = call("ListUnitsByPatterns");
    m << QStringList() << QStringList{QStringLiteral("*.service"), QStringLiteral("*.scope")};
    auto *w = new QDBusPendingCallWatcher(bus(ofUser).asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, ofUser] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty())
            return;
        QHash<QString, Unit> now;
        const auto a = r.arguments().constFirst().value<QDBusArgument>();
        a.beginArray();
        while (!a.atEnd()) {
            Unit u;
            QString load, active, sub, follows, jobType;
            QDBusObjectPath path, job;
            uint jobId;
            a.beginStructure();
            a >> u.name >> u.description >> load >> active >> sub >> follows >> path >> jobId >> jobType >> job;
            a.endStructure();
            u.ofUser = ofUser;
            u.state = stateOf(active, sub);
            if (load == u"loaded") // the others are not installed, or blocked
                now.insert(u.name, u);
        }
        a.endArray();
        m_units[ofUser] = std::move(now);
        Q_EMIT changed();
    });
}

// systemd reads the file of a service only when something needs it, so the descriptions of the others come from here.
static QString descriptionIn(const QString &file)
{
    QFile f(file);
    if (f.open(QFile::ReadOnly))
        while (!f.atEnd())
            if (const QByteArray line = f.readLine(4096).trimmed(); line.startsWith("Description="))
                return QString::fromUtf8(line.mid(12)).trimmed();
    return {};
}

void Units::askFiles(bool ofUser)
{
    QDBusMessage m = call("ListUnitFilesByPatterns");
    m << QStringList() << QStringList{QStringLiteral("*.service")};
    auto *w = new QDBusPendingCallWatcher(bus(ofUser).asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, ofUser] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty())
            return;
        QHash<QString, Unit> now;
        const auto a = r.arguments().constFirst().value<QDBusArgument>();
        a.beginArray();
        while (!a.atEnd()) {
            QString file, state;
            a.beginStructure();
            a >> file >> state;
            a.endStructure();
            const QString name = file.section(u'/', -1);
            // Not other names of a service, blocked ones, and templates, which need a name after the @
            if (state == u"alias" || state.startsWith(u"masked") || state == u"bad" || name.contains(u"@."))
                continue;
            now.insert(name, {name, m_units[ofUser].contains(name) ? QString() : descriptionIn(file), Unit::Stopped, ofUser});
        }
        a.endArray();
        m_files[ofUser] = std::move(now);
        Q_EMIT changed();
    });
}

void Units::run(Action action, const Unit &u, std::function<void(const QString &)> then)
{
    static const char *const methods[] = {"StartUnit", "StopUnit", "RestartUnit"};
    bus(u.ofUser).asyncCall(call("Subscribe")); // else nothing tells when it is done
    QDBusMessage m = call(methods[action]);
    m << u.name << QStringLiteral("replace");
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(bus(u.ofUser).asyncCall(m, 600000), this); // typing a password takes time
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, then, ofUser = u.ofUser] {
        w->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> r = *w;
        if (!r.isError())
            m_jobs.insert(r.value().path(), then);
        else if (r.error().type() != QDBusError::AccessDenied)
            then(r.error().message());
        ask(ofUser);
    });
}

void Units::jobDone(uint, const QDBusObjectPath &job, const QString &, const QString &result)
{
    refresh();
    if (const auto then = m_jobs.take(job.path()))
        then(result == u"done" || result == u"skipped" ? QString()
             : result == u"timeout"    ? tr("The service did not respond in time.")
             : result == u"dependency" ? tr("Another service that it needs could not be started.")
             : result == u"canceled"   ? tr("The operation was canceled by another one.")
                                       : tr("The service has ended with an error. The system log tells more about it."));
}
