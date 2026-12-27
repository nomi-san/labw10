// SPDX-License-Identifier: GPL-2.0-or-later
// The conversation is described in "man greetd-ipc": every message is a length and a piece of JSON.
#include "greetd.h"
#include "check.h"
#include "desktops.h"

#include <QByteArray>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

struct Answer
{
    QString type, kind, text;
    bool success() const { return type == u"success"; }
    bool question() const { return type == u"auth_message"; }
    bool wrong() const { return type == u"error" && kind == u"auth_error"; }
};

// A message to greetd. The password goes through it, so its memory is not written to the disk and is erased afterwards.
class Message
{
public:
    Message() { mlock(m_text, sizeof m_text); }
    ~Message() { explicit_bzero(m_text, sizeof m_text); }
    Q_DISABLE_COPY_MOVE(Message)

    Message &add(const char *s)
    {
        while (*s && m_length < sizeof m_text)
            m_text[m_length++] = *s++;
        return *this;
    }
    Message &quoted(const char *s)
    {
        add("\"");
        for (; *s; ++s) {
            const auto c = static_cast<unsigned char>(*s);
            char out[8] = {*s};
            if (c == '"' || c == '\\')
                std::snprintf(out, sizeof out, "\\%c", c);
            else if (c < 0x20)
                std::snprintf(out, sizeof out, "\\u%04x", c);
            add(out);
        }
        return add("\"");
    }
    Message &quoted(const QByteArray &s) { return quoted(s.constData()); }
    const char *text() const { return m_text; }
    size_t length() const { return m_length; }

private:
    char m_text[8192] = {};
    size_t m_length = 0;
};

class Greetd
{
public:
    bool connect()
    {
        const char *path = std::getenv("GREETD_SOCK");
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        if (!path || std::strlen(path) >= sizeof a.sun_path)
            return false;
        std::strcpy(a.sun_path, path);
        m_socket = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        return m_socket >= 0 && ::connect(m_socket, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0;
    }

    Answer say(const Message &m)
    {
        const auto length = uint32_t(m.length());
        if (!put(&length, sizeof length) || !put(m.text(), length))
            return broken();
        uint32_t size = 0;
        if (!get(&size, sizeof size) || size > 1 << 16)
            return broken();
        QByteArray json(size, 0);
        if (!get(json.data(), size))
            return broken();
        const QJsonObject o = QJsonDocument::fromJson(json).object();
        const auto text = [&o](const char *key) { return o[QLatin1StringView(key)].toString(); };
        const bool question = text("type") == u"auth_message";
        return {text("type"), text(question ? "auth_message_type" : "error_type"), text(question ? "auth_message" : "description")};
    }

private:
    static Answer broken() { return {QStringLiteral("error"), QStringLiteral("error"), QStringLiteral("greetd does not answer.")}; }
    bool put(const void *data, size_t n)
    {
        auto *p = static_cast<const char *>(data);
        while (n) {
            const ssize_t k = send(m_socket, p, n, MSG_NOSIGNAL);
            if (k < 0 && errno != EINTR)
                return false;
            p += qMax<ssize_t>(k, 0);
            n -= size_t(qMax<ssize_t>(k, 0));
        }
        return true;
    }
    bool get(void *data, size_t n)
    {
        auto *p = static_cast<char *>(data);
        while (n) {
            const ssize_t k = read(m_socket, p, n);
            if (k == 0 || (k < 0 && errno != EINTR))
                return false;
            p += qMax<ssize_t>(k, 0);
            n -= size_t(qMax<ssize_t>(k, 0));
        }
        return true;
    }

    int m_socket = -1;
};

void show(const QString &text)
{
    const QString line = text.simplified();
    if (!line.isEmpty())
        std::puts(qPrintable(line));
    std::fflush(stdout);
}

} // namespace

// greetd puts the parts of a command together with spaces and gives them to a shell.
static QByteArray forShell(QString text) { return ("'" + text.replace(u'\'', QStringLiteral("'\\''")) + "'").toUtf8(); }

int signIn(const char *user, const char *desktop)
{
    static char password[1025];
    mlock(password, sizeof password);
    size_t length = 0;
    for (ssize_t n; length < sizeof password - 1 && (n = read(STDIN_FILENO, password + length, sizeof password - 1 - length)) > 0;)
        length += size_t(n);

    Greetd greetd;
    if (!greetd.connect()) {
        show(QStringLiteral("The service that signs users in (greetd) cannot be reached."));
        return 1;
    }
    const auto create = [&] { return greetd.say(Message().add(R"({"type":"create_session","username":)").quoted(user).add("}")); };
    const auto cancel = [&] { greetd.say(Message().add(R"({"type":"cancel_session"})")); };
    Answer a = create();
    if (a.type == u"error" && !a.wrong()) { // an attempt that somebody gave up with Esc is still there
        cancel();
        a = create();
    }
    bool answered = false;
    while (a.question()) {
        const bool secret = a.kind == u"secret";
        if ((secret && answered) || a.kind == u"visible") { // such as a second factor
            show(QStringLiteral("This account asks for more than a password: %1").arg(a.text));
            cancel();
            return 1;
        }
        if (secret)
            a = greetd.say(Message().add(R"({"type":"post_auth_message_response","response":)").quoted(password).add("}"));
        else
            show(a.text);
        if (secret)
            answered = true;
        else
            a = greetd.say(Message().add(R"({"type":"post_auth_message_response"})"));
    }
    explicit_bzero(password, sizeof password);
    if (a.success()) {
        const QList<Desktop> all = Desktop::all();
        Desktop d = all.first();
        for (const Desktop &other : all)
            if (other.id == QLatin1StringView(desktop))
                d = other;
        Message m;
        m.add(R"({"type":"start_session","cmd":[)");
        if (d.file.isEmpty())
            m.quoted(LABW10_SESSION);
        else
            m.quoted(LABW10_START_DESKTOP).add(",").quoted(forShell(d.file));
        const QString id = QFileInfo(d.file.isEmpty() ? d.id : d.file).completeBaseName();
        m.add(R"(],"env":[)").quoted(d.xorg ? "XDG_SESSION_TYPE=x11" : "XDG_SESSION_TYPE=wayland").add(",").quoted(QByteArray("XDG_SESSION_DESKTOP=" + id.toUtf8()))
            .add(",").quoted(QByteArray("DESKTOP_SESSION=" + id.toUtf8()));
        if (!d.kinds.isEmpty())
            m.add(",").quoted(QByteArray("XDG_CURRENT_DESKTOP=" + d.kinds.toUtf8()));
        a = greetd.say(m.add("]}"));
    }
    if (a.success())
        return rightPassword;
    if (a.text.contains(u"NEW_AUTHTOK_REQD"))
        show(QStringLiteral("The password has expired. Sign in with Ctrl+Alt+F1 to choose a new one."));
    else if (!a.wrong())
        show(a.text);
    cancel();
    return 1;
}
