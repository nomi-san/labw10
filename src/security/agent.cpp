// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-polkit: polkit tells this program when it needs a password, and labw10-security then shows the window for it. This part
// runs all the time, so it is small and has no part of Qt in it.
#define POLKIT_AGENT_I_KNOW_API_IS_SUBJECT_TO_CHANGE
#include <polkitagent/polkitagent.h>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <glib-unix.h>
#include <string>
extern "C" { // glibc 2.44 does not say itself that these are functions of C
#include <sys/pidfd.h>
}
#include <unistd.h>

struct Question {
    GTask *answer;
    GCancellable *cancellable;
    gulong cancelled = 0;
    guint dropping = 0;
    std::string text; // names and values, with a zero byte after each
    GSubprocess *window = nullptr;
};

static GQueue questions = G_QUEUE_INIT; // the first one is on the screen, the others wait
static std::string windowProgram;

static void next();

static void finish(Question *q, bool answered)
{
    g_queue_remove(&questions, q);
    if (q->cancelled)
        g_cancellable_disconnect(q->cancellable, q->cancelled);
    if (q->dropping)
        g_source_remove(q->dropping);
    g_clear_object(&q->cancellable);
    g_clear_object(&q->window);
    // Whether the password was right, polkit knows by itself. "Cancelled" tells programs that the user did not want to answer.
    if (answered)
        g_task_return_boolean(q->answer, TRUE);
    else
        g_task_return_new_error(q->answer, POLKIT_ERROR, POLKIT_ERROR_CANCELLED, "The password window was closed");
    g_object_unref(q->answer);
    delete q;
}

static void ended(GObject *window, GAsyncResult *result, gpointer question)
{
    auto *q = static_cast<Question *>(question);
    g_subprocess_communicate_finish(G_SUBPROCESS(window), result, nullptr, nullptr, nullptr);
    finish(q, g_subprocess_get_if_exited(G_SUBPROCESS(window)) && g_subprocess_get_exit_status(G_SUBPROCESS(window)) == 0);
    next();
}

static void next()
{
    while (auto *q = static_cast<Question *>(g_queue_peek_head(&questions))) {
        if (q->window)
            return;
        GError *error = nullptr;
        q->window = g_subprocess_new(G_SUBPROCESS_FLAGS_STDIN_PIPE, &error, windowProgram.c_str(), nullptr);
        if (q->window) {
            // not as an argument, because everybody could read those
            GBytes *text = g_bytes_new(q->text.data(), q->text.size());
            g_subprocess_communicate_async(q->window, text, nullptr, ended, q);
            g_bytes_unref(text);
            return;
        }
        g_printerr("labw10-polkit: %s\n", error->message);
        g_error_free(error);
        finish(q, false);
    }
}

// The program that asked has given up or ended.
static gboolean drop(gpointer question)
{
    auto *q = static_cast<Question *>(question);
    q->dropping = 0;
    if (q->window)
        g_subprocess_send_signal(q->window, SIGTERM); // the rest happens when it has ended
    else
        finish(q, false);
    return G_SOURCE_REMOVE;
}

// ------------------------------------------------------------------------------------------------- what polkit's library calls

struct Agent { PolkitAgentListener parent; };
struct AgentClass { PolkitAgentListenerClass parent; };
G_DEFINE_TYPE(Agent, agent, POLKIT_AGENT_TYPE_LISTENER)

static void initiate(PolkitAgentListener *listener, const char *action, const char *message, const char *, PolkitDetails *details, const char *cookie,
                     GList *identities, GCancellable *cancellable, GAsyncReadyCallback callback, gpointer data)
{
    auto *q = new Question{g_task_new(listener, nullptr, callback, data), G_CANCELLABLE(g_object_ref(cancellable))};
    const auto add = [q](const std::string &name, const char *value) { ((q->text += name) += '\0').append(value ? value : "") += '\0'; };
    add("action", action);
    add("message", message);
    add("cookie", cookie);
    for (GList *i = identities; i; i = i->next)
        if (POLKIT_IS_UNIX_USER(i->data))
            add("user", std::to_string(polkit_unix_user_get_uid(POLKIT_UNIX_USER(i->data))).c_str());
    for (const char *process : {"polkit.subject-pid", "polkit.caller-pid"})
        if (const char *id = details ? polkit_details_lookup(details, process) : nullptr)
            add(process, id);
    g_queue_push_tail(&questions, q);
    // From the main loop, because this can come in the middle of something else.
    q->cancelled = g_cancellable_connect(cancellable, G_CALLBACK(+[](GCancellable *, gpointer question) { static_cast<Question *>(question)->dropping = g_idle_add(drop, question); }), q, nullptr);
    next();
}

static gboolean initiateFinish(PolkitAgentListener *, GAsyncResult *result, GError **error) { return g_task_propagate_boolean(G_TASK(result), error); }

static void agent_init(Agent *) {}
static void agent_class_init(AgentClass *c)
{
    c->parent.initiate_authentication = initiate;
    c->parent.initiate_authentication_finish = initiateFinish;
}

// -------------------------------------------------------------------------------------------------

int main()
{
    std::signal(SIGPIPE, SIG_IGN); // a window that closes early must not end this program
    if (char *self = g_file_read_link("/proc/self/exe", nullptr)) {
        char *folder = g_path_get_dirname(self);
        windowProgram = std::string(folder) + "/labw10-security";
        g_free(folder);
        g_free(self);
    }

    auto *listener = static_cast<PolkitAgentListener *>(g_object_new(agent_get_type(), nullptr));
    gpointer registered = nullptr;
    for (int i = 0; !registered; ++i) { // right after signing in, everything can take a little longer
        GError *error = nullptr;
        if (PolkitSubject *session = polkit_unix_session_new_for_process_sync(getpid(), nullptr, &error)) {
            registered = polkit_agent_listener_register(listener, POLKIT_AGENT_REGISTER_FLAGS_NONE, session, "/org/labw10/PolicyKit1/AuthenticationAgent", nullptr, &error);
            g_object_unref(session);
        }
        if (registered)
            break;
        if (i == 4) {
            g_printerr("labw10-polkit: %s\n", error ? error->message : "cannot find the session");
            return 0; // trying again would not help
        }
        g_clear_error(&error);
        sleep(2);
    }

    GMainLoop *loop = g_main_loop_new(nullptr, FALSE);
    // Nothing else would end it together with the desktop.
    const char *desktop = std::getenv("LABWC_PID");
    if (const int fd = desktop ? pidfd_open(std::atoi(desktop), 0) : -1; desktop && fd < 0 && errno == ESRCH)
        return 0;
    else if (fd >= 0)
        g_unix_fd_add(fd, G_IO_IN, [](int, GIOCondition, gpointer l) -> gboolean { g_main_loop_quit(static_cast<GMainLoop *>(l)); return G_SOURCE_REMOVE; }, loop);
    for (const int signal : {SIGTERM, SIGINT, SIGHUP})
        g_unix_signal_add(signal, [](gpointer l) -> gboolean { g_main_loop_quit(static_cast<GMainLoop *>(l)); return G_SOURCE_REMOVE; }, loop);
    g_main_loop_run(loop);
    if (auto *q = static_cast<Question *>(g_queue_peek_head(&questions)); q && q->window)
        g_subprocess_send_signal(q->window, SIGTERM);
    polkit_agent_listener_unregister(registered);
    return 0;
}
