// SPDX-License-Identifier: GPL-2.0-or-later
#define POLKIT_AGENT_I_KNOW_API_IS_SUBJECT_TO_CHANGE
#include <polkitagent/polkitagent.h> // before Qt, which has its own idea of the word "signals"

#include "check.h"

#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <cstring>

static bool wantsOnlyPassword(uint user, const QString &service, int depth)
{
    static const QSet<QString> plain = {
        QStringLiteral("pam_unix"), QStringLiteral("pam_faillock"), QStringLiteral("pam_faildelay"), QStringLiteral("pam_deny"), QStringLiteral("pam_permit"), QStringLiteral("pam_env"), QStringLiteral("pam_cap"),
        QStringLiteral("pam_nologin"), QStringLiteral("pam_shells"), QStringLiteral("pam_succeed_if"), QStringLiteral("pam_usertype"), QStringLiteral("pam_localuser"), QStringLiteral("pam_rootok"), QStringLiteral("pam_wheel"),
        QStringLiteral("pam_gnome_keyring"), QStringLiteral("pam_kwallet5"), QStringLiteral("pam_kwallet"), QStringLiteral("pam_ecryptfs"), QStringLiteral("pam_krb5"), QStringLiteral("pam_ldap"),
    };
    QFile f(QStringLiteral("/etc/pam.d/") + service);
    if (!f.exists())
        f.setFileName(QStringLiteral("/usr/lib/pam.d/") + service);
    if (depth > 8 || !f.open(QIODevice::ReadOnly))
        return false;
    static const QRegularExpression rule(QStringLiteral("^\\s*(?:-?auth\\s+(\\[[^\\]]*\\]|\\S+)\\s+(\\S+)|@include\\s+(\\S+))"), QRegularExpression::CaseInsensitiveOption);
    for (const QString &line : QString::fromUtf8(f.readAll()).replace(QStringLiteral("\\\n"), QStringLiteral(" ")).split(u'\n')) {
        const auto m = rule.match(line);
        if (!m.hasMatch())
            continue;
        const QString what = m.captured(2);
        if (const bool other = m.hasCaptured(3); other || m.captured(1) == u"include" || m.captured(1) == u"substack") {
            if (!wantsOnlyPassword(user, other ? m.captured(3) : what, depth + 1))
                return false;
        } else if (const QString module = what.section(u'/', -1).section(u'.', 0, 0); !plain.contains(module)) {
            // This one is there for everybody, but it has questions only for users whose home folder belongs to systemd-homed.
            if (module != u"pam_systemd_home" || (user >= 60001 && user <= 60513))
                return false;
        }
    }
    return true;
}

bool PasswordCheck::wantsOnlyPassword(uint user) { return ::wantsOnlyPassword(user, QStringLiteral("polkit-1"), 0); }

void PasswordCheck::start(uint user)
{
    stop();
    PolkitIdentity *identity = polkit_unix_user_new(int(user));
    m_session = polkit_agent_session_new(identity, m_cookie.constData());
    g_object_unref(identity);
    g_signal_connect(m_session, "request", G_CALLBACK(+[](PolkitAgentSession *, const char *what, gboolean visible, gpointer c) { Q_EMIT static_cast<PasswordCheck *>(c)->asks(QString::fromUtf8(what), visible); }), this);
    const auto says = +[](PolkitAgentSession *, const char *message, gpointer c) { Q_EMIT static_cast<PasswordCheck *>(c)->says(QString::fromUtf8(message).trimmed()); };
    g_signal_connect(m_session, "show-info", G_CALLBACK(says), this);
    g_signal_connect(m_session, "show-error", G_CALLBACK(says), this);
    g_signal_connect(m_session, "completed", G_CALLBACK(+[](PolkitAgentSession *, gboolean right, gpointer c) {
        auto *check = static_cast<PasswordCheck *>(c);
        check->stop();
        Q_EMIT check->ended(right);
    }), this);
    polkit_agent_session_initiate(m_session);
}

void PasswordCheck::answer(const QString &text)
{
    if (!m_session)
        return;
    QByteArray t = text.toUtf8();
    polkit_agent_session_response(m_session, t.constData());
    explicit_bzero(t.data(), size_t(t.size()));
}

void PasswordCheck::stop()
{
    PolkitAgentSession *s = std::exchange(m_session, nullptr);
    if (!s)
        return;
    g_signal_handlers_disconnect_by_data(s, this);
    polkit_agent_session_cancel(s); // does nothing if it has ended
    // Not at once, because this can be called by the library itself, which goes on using it for a moment.
    g_idle_add([](gpointer session) -> gboolean { g_object_unref(session); return G_SOURCE_REMOVE; }, s);
}
