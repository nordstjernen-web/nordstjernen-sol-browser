/* Nordstjernen: starts the user's agent program outside the shell sandbox and carries its stdio lines. */

#include "agentproc.h"

#include <gio/gio.h>
#include <stdio.h>
#include <string.h>

#include "agentlink.h"
#include "procview.h"

#ifdef G_OS_WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#define AGENT_PROGRAM_BINARY   "claude-agent-acp"
#define AGENT_PROGRAM_OVERRIDE "NS_AGENT_CLAUDE_COMMAND"

typedef struct {
    GOutputStream *out;
    GQueue         queue;
    gboolean       busy;
    gboolean       failed;
    int            refs;
} LineWriter;

static LineWriter *
line_writer_new(GOutputStream *out)
{
    LineWriter *w = g_new0(LineWriter, 1);
    w->out = g_object_ref(out);
    w->refs = 1;
    g_queue_init(&w->queue);
    return w;
}

static void
line_writer_unref(LineWriter *w)
{
    if (--w->refs > 0)
        return;
    g_queue_clear_full(&w->queue, (GDestroyNotify)g_bytes_unref);
    g_object_unref(w->out);
    g_free(w);
}

static void line_writer_pump(LineWriter *w);

static void
line_writer_done(GObject *src, GAsyncResult *res, gpointer data)
{
    LineWriter *w = data;
    GBytes *sent = g_queue_pop_head(&w->queue);
    if (sent)
        g_bytes_unref(sent);
    if (!g_output_stream_write_all_finish(G_OUTPUT_STREAM(src), res, NULL, NULL))
        w->failed = TRUE;
    w->busy = FALSE;
    line_writer_pump(w);
    line_writer_unref(w);
}

static void
line_writer_pump(LineWriter *w)
{
    if (w->busy || w->failed || g_queue_is_empty(&w->queue))
        return;
    GBytes *next = g_queue_peek_head(&w->queue);
    gsize len = 0;
    const void *data = g_bytes_get_data(next, &len);
    w->busy = TRUE;
    w->refs++;
    g_output_stream_write_all_async(w->out, data, len, G_PRIORITY_DEFAULT,
                                    NULL, line_writer_done, w);
}

static void
line_writer_push(LineWriter *w, const char *prefix, const char *line)
{
    GString *s = g_string_new(prefix);
    g_string_append(s, line);
    g_string_append_c(s, '\n');
    g_queue_push_tail(&w->queue, g_string_free_to_bytes(s));
    line_writer_pump(w);
}

typedef struct Child Child;

typedef void (*ChildLineFn)(Child *c, const char *line);
typedef void (*ChildExitFn)(Child *c, const char *reason);

struct Child {
    int               refs;
    guint             id;
    GSubprocess      *proc;
    GDataInputStream *in;
    LineWriter       *out;
    GCancellable     *cancel;
    ChildLineFn       on_line;
    ChildExitFn       on_exit;
    gpointer          user_data;
    NsAgentLink      *link;
    gboolean          gone;
#ifdef G_OS_WIN32
    HANDLE            job;
#endif
};

#ifdef G_OS_WIN32

static HANDLE
process_tree_job(GSubprocess *proc)
{
    HANDLE job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit;
    memset(&limit, 0, sizeof limit);
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job)
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit,
                                sizeof limit);
    const char *id = g_subprocess_get_identifier(proc);
    HANDLE process = id && job
        ? OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE,
                      (DWORD)g_ascii_strtoull(id, NULL, 10)) : NULL;
    if (process) {
        AssignProcessToJobObject(job, process);
        CloseHandle(process);
    }
    return job;
}

#endif

static void
child_kill(Child *c)
{
#ifdef G_OS_WIN32
    if (c->job)
        TerminateJobObject(c->job, 1);
#endif
    if (c->proc)
        g_subprocess_force_exit(c->proc);
}

static void
child_unref(Child *c)
{
    if (--c->refs > 0)
        return;
    g_clear_object(&c->proc);
    g_clear_object(&c->in);
    g_clear_object(&c->cancel);
    if (c->out)
        line_writer_unref(c->out);
    ns_agent_link_free(c->link);
#ifdef G_OS_WIN32
    if (c->job)
        CloseHandle(c->job);
#endif
    g_free(c);
}

static void
child_finish(Child *c, const char *reason)
{
    if (c->gone)
        return;
    c->gone = TRUE;
    g_cancellable_cancel(c->cancel);
    child_kill(c);
    if (c->on_exit)
        c->on_exit(c, reason);
}

static void child_read_next(Child *c);

static void
child_line_done(GObject *src, GAsyncResult *res, gpointer data)
{
    Child *c = data;
    gsize len = 0;
    char *line = g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(src),
                                                      res, &len, NULL);
    if (!line) {
        child_finish(c, "exited");
        child_unref(c);
        return;
    }
    if (!c->gone && len > 0 && c->on_line)
        c->on_line(c, line);
    g_free(line);
    if (!c->gone)
        child_read_next(c);
    child_unref(c);
}

static void
child_read_next(Child *c)
{
    c->refs++;
    g_data_input_stream_read_line_async(c->in, G_PRIORITY_DEFAULT, c->cancel,
                                        child_line_done, c);
}

static Child *
child_spawn(char **argv, char **envp, const char *cwd, ChildLineFn on_line,
            ChildExitFn on_exit, gpointer user_data)
{
    GSubprocessFlags flags = G_SUBPROCESS_FLAGS_STDIN_PIPE |
                             G_SUBPROCESS_FLAGS_STDOUT_PIPE;
    if (!g_getenv("NS_AGENT_DEBUG"))
        flags |= G_SUBPROCESS_FLAGS_STDERR_SILENCE;
    GSubprocessLauncher *l = g_subprocess_launcher_new(flags);
    if (envp)
        g_subprocess_launcher_set_environ(l, envp);
    if (cwd)
        g_subprocess_launcher_set_cwd(l, cwd);
    GSubprocess *proc = g_subprocess_launcher_spawnv(
        l, (const char *const *)argv, NULL);
    g_object_unref(l);
    if (!proc)
        return NULL;
    Child *c = g_new0(Child, 1);
    c->refs = 1;
    c->proc = proc;
#ifdef G_OS_WIN32
    c->job = process_tree_job(proc);
#endif
    c->in = g_data_input_stream_new(g_subprocess_get_stdout_pipe(proc));
    g_data_input_stream_set_newline_type(c->in, G_DATA_STREAM_NEWLINE_TYPE_LF);
    c->out = line_writer_new(g_subprocess_get_stdin_pipe(proc));
    c->cancel = g_cancellable_new();
    c->on_line = on_line;
    c->on_exit = on_exit;
    c->user_data = user_data;
    child_read_next(c);
    return c;
}

static void
child_to_program(const char *line, gpointer data)
{
    Child *c = data;
    if (!c->gone)
        line_writer_push(c->out, "", line);
}

static char *
agent_work_dir(void)
{
#ifdef G_OS_WIN32
    char *dir = g_build_filename(g_get_user_cache_dir(), "nordstjernen",
                                 "agent", NULL);
    g_mkdir_with_parents(dir, 0700);
    return dir;
#else
    return g_strdup("/");
#endif
}

#ifndef G_OS_WIN32

static char *
login_shell_lookup(const char *binary)
{
    const char *login = g_getenv("SHELL");
    if (!login || !g_path_is_absolute(login))
        return NULL;
    char *script = g_strdup_printf("command -v %s", binary);
    char *argv[] = { (char *)login, (char *)"-l", (char *)"-i", (char *)"-c",
                     script, NULL };
    char *out = NULL;
    char *found = NULL;
    if (g_spawn_sync(NULL, argv, NULL, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL,
                     &out, NULL, NULL, NULL) && out) {
        char **lines = g_strsplit(out, "\n", -1);
        for (int i = 0; lines[i]; i++) {
            g_strstrip(lines[i]);
            if (g_path_is_absolute(lines[i]) &&
                g_file_test(lines[i], G_FILE_TEST_IS_EXECUTABLE)) {
                g_free(found);
                found = g_strdup(lines[i]);
            }
        }
        g_strfreev(lines);
    }
    g_free(out);
    g_free(script);
    return found;
}

static char *
program_resolve(void)
{
    const char *forced = g_getenv(AGENT_PROGRAM_OVERRIDE);
    if (forced && g_path_is_absolute(forced))
        return g_file_test(forced, G_FILE_TEST_IS_EXECUTABLE)
            ? g_strdup(forced) : NULL;
    char *found = g_find_program_in_path(AGENT_PROGRAM_BINARY);
    if (found)
        return found;
    const char *home = g_get_home_dir();
    const char *const dirs[] = { ".local/bin", ".npm-global/bin", ".volta/bin",
                                 ".bun/bin", NULL };
    for (int i = 0; dirs[i]; i++) {
        char *candidate = g_build_filename(home, dirs[i],
                                           AGENT_PROGRAM_BINARY, NULL);
        if (g_file_test(candidate, G_FILE_TEST_IS_EXECUTABLE))
            return candidate;
        g_free(candidate);
    }
    const char *const system_dirs[] = { "/opt/homebrew/bin", "/usr/local/bin",
                                        NULL };
    for (int i = 0; system_dirs[i]; i++) {
        char *candidate = g_build_filename(system_dirs[i],
                                           AGENT_PROGRAM_BINARY, NULL);
        if (g_file_test(candidate, G_FILE_TEST_IS_EXECUTABLE))
            return candidate;
        g_free(candidate);
    }
    return login_shell_lookup(AGENT_PROGRAM_BINARY);
}

static char **
program_environ(const char *resolved)
{
    char **envp = g_get_environ();
    char *dir = g_path_get_dirname(resolved);
    char *local = g_build_filename(g_get_home_dir(), ".local", "bin", NULL);
    const char *path = g_environ_getenv(envp, "PATH");
    char *joined = g_strjoin(":", dir, local, "/opt/homebrew/bin",
                             "/usr/local/bin", path ? path : "/usr/bin:/bin",
                             NULL);
    envp = g_environ_setenv(envp, "PATH", joined, TRUE);
    g_free(joined);
    g_free(local);
    g_free(dir);
    return envp;
}

typedef struct {
    GHashTable *children;
    const char *self_exe;
    GMutex      out_lock;
} Broker;

static Broker broker;

static void
broker_emit(char tag, guint id, const char *text)
{
    g_mutex_lock(&broker.out_lock);
    fprintf(stdout, "%c %u %s\n", tag, id, text ? text : "");
    fflush(stdout);
    g_mutex_unlock(&broker.out_lock);
}

static void
broker_to_panel(char kind, const char *line, gpointer data)
{
    Child *c = data;
    char *tagged = g_strdup_printf("%c%s", kind, line);
    broker_emit('O', c->id, tagged);
    g_free(tagged);
    if (kind == NS_AGENT_LINE_REFUSED)
        child_kill(c);
}

static void
broker_child_line(Child *c, const char *line)
{
    ns_agent_link_program_line(c->link, line);
}

static void
broker_child_exit(Child *c, const char *reason)
{
    broker_emit('X', c->id, reason);
    g_hash_table_remove(broker.children, GUINT_TO_POINTER(c->id));
}

static void
broker_spawn(guint id, const char *start)
{
    static const NsAgentLinkHost host = {
        .to_program = child_to_program,
        .to_panel = broker_to_panel,
    };
    char *resolved = program_resolve();
    if (!resolved) {
        broker_emit('X', id, NS_AGENT_EXIT_MISSING);
        return;
    }
    char *argv[] = { resolved, NULL };
    char **envp = program_environ(resolved);
    char *cwd = agent_work_dir();
    Child *c = child_spawn(argv, envp, cwd, broker_child_line,
                           broker_child_exit, NULL);
    if (c)
        c->link = ns_agent_link_new(broker.self_exe, cwd, start, &host, c);
    g_free(cwd);
    g_strfreev(envp);
    g_free(resolved);
    if (!c) {
        broker_emit('X', id, NS_AGENT_EXIT_MISSING);
        return;
    }
    c->id = id;
    g_hash_table_insert(broker.children, GUINT_TO_POINTER(id), c);
    if (c->link)
        ns_agent_link_begin(c->link);
    else
        child_finish(c, "refused");
}

static gboolean
broker_handle(gpointer data)
{
    char *line = data;
    char tag = line[0];
    char *end = NULL;
    guint id = line[0] && line[1] == ' '
        ? (guint)g_ascii_strtoull(line + 2, &end, 10) : 0;
    const char *rest = end && *end == ' ' ? end + 1 : "";
    Child *c = id ? g_hash_table_lookup(broker.children, GUINT_TO_POINTER(id))
                  : NULL;
    if (tag == 'S' && id && !c)
        broker_spawn(id, rest);
    else if (tag == 'C' && c)
        ns_agent_link_command(c->link, rest);
    else if (tag == 'K' && c)
        child_finish(c, "closed");
    g_free(line);
    return G_SOURCE_REMOVE;
}

static gpointer
broker_reader(gpointer data)
{
    GMainLoop *loop = data;
    GIOChannel *in = g_io_channel_unix_new(STDIN_FILENO);
    g_io_channel_set_encoding(in, NULL, NULL);
    g_io_channel_set_line_term(in, "\n", 1);
    char *line = NULL;
    gsize end = 0;
    while (g_io_channel_read_line(in, &line, NULL, &end, NULL) ==
           G_IO_STATUS_NORMAL) {
        line[end] = '\0';
        g_idle_add(broker_handle, line);
    }
    g_io_channel_unref(in);
    g_main_loop_quit(loop);
    return NULL;
}

static void
broker_child_destroy(gpointer data)
{
    Child *c = data;
    c->on_exit = NULL;
    child_finish(c, "closed");
    child_unref(c);
}

int
ns_agent_broker_main(const char *self_exe)
{
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    g_unsetenv("NS_CONFIG_VIA_PARENT");
    broker.self_exe = self_exe;
    g_mutex_init(&broker.out_lock);
    broker.children = g_hash_table_new_full(NULL, NULL, NULL,
                                            broker_child_destroy);
    GThread *reader = g_thread_new("agent-broker", broker_reader, loop);
    g_main_loop_run(loop);
    g_hash_table_destroy(broker.children);
    g_thread_unref(reader);
    g_main_loop_unref(loop);
    return 0;
}

#else

int
ns_agent_broker_main(const char *self_exe)
{
    (void)self_exe;
    return 0;
}

#endif

struct NsAgentProc {
    guint          id;
    NsAgentLineFn  on_line;
    NsAgentExitFn  on_exit;
    gpointer       user_data;
    gboolean       closed;
    gboolean       reporting;
#ifdef G_OS_WIN32
    Child         *child;
#endif
};

static gboolean
proc_report_missing(gpointer data)
{
    NsAgentProc *p = data;
    p->reporting = FALSE;
    if (p->closed)
        g_free(p);
    else if (p->on_exit)
        p->on_exit(NS_AGENT_EXIT_MISSING, p->user_data);
    return G_SOURCE_REMOVE;
}

static void
proc_report_missing_later(NsAgentProc *p)
{
    p->reporting = TRUE;
    g_idle_add(proc_report_missing, p);
}

#ifndef G_OS_WIN32

static struct {
    GSubprocess      *proc;
    LineWriter       *out;
    GDataInputStream *in;
    GHashTable       *procs;
    guint             next_id;
    gboolean          reading;
} shell;

gboolean
ns_agent_broker_ready(void)
{
    return shell.proc != NULL;
}

void
ns_agent_broker_start(const char *self_exe)
{
    if (shell.proc || !self_exe)
        return;
    shell.proc = g_subprocess_new(
        G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE, NULL,
        self_exe, NS_AGENT_BROKER_FLAG, NULL);
    if (!shell.proc)
        return;
    shell.out = line_writer_new(g_subprocess_get_stdin_pipe(shell.proc));
    shell.in = g_data_input_stream_new(g_subprocess_get_stdout_pipe(shell.proc));
    g_data_input_stream_set_newline_type(shell.in,
                                         G_DATA_STREAM_NEWLINE_TYPE_LF);
    shell.procs = g_hash_table_new(NULL, NULL);
}

static void shell_read_next(void);

static void
shell_fail_all(void)
{
    GList *all = g_hash_table_get_values(shell.procs);
    g_hash_table_remove_all(shell.procs);
    for (GList *l = all; l; l = l->next) {
        NsAgentProc *p = l->data;
        if (p->closed)
            g_free(p);
        else if (p->on_exit)
            p->on_exit("exited", p->user_data);
    }
    g_list_free(all);
}

static void
shell_line_done(GObject *src, GAsyncResult *res, gpointer data)
{
    (void)data;
    char *line = g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(src),
                                                      res, NULL, NULL);
    if (!line) {
        shell.reading = FALSE;
        shell_fail_all();
        return;
    }
    char *end = NULL;
    guint id = line[0] && line[1] == ' '
        ? (guint)g_ascii_strtoull(line + 2, &end, 10) : 0;
    const char *rest = end && *end == ' ' ? end + 1 : "";
    NsAgentProc *p = id ? g_hash_table_lookup(shell.procs, GUINT_TO_POINTER(id))
                        : NULL;
    if (p && line[0] == 'O' && *rest && !p->closed && p->on_line) {
        p->on_line(rest[0], rest + 1, p->user_data);
    } else if (p && line[0] == 'X') {
        g_hash_table_remove(shell.procs, GUINT_TO_POINTER(id));
        if (p->closed)
            g_free(p);
        else if (p->on_exit)
            p->on_exit(rest, p->user_data);
    }
    g_free(line);
    shell_read_next();
}

static void
shell_read_next(void)
{
    shell.reading = TRUE;
    g_data_input_stream_read_line_async(shell.in, G_PRIORITY_DEFAULT, NULL,
                                        shell_line_done, NULL);
}

NsAgentProc *
ns_agent_proc_spawn(const char *start, NsAgentLineFn on_line,
                    NsAgentExitFn on_exit, gpointer user_data)
{
    NsAgentProc *p = g_new0(NsAgentProc, 1);
    p->on_line = on_line;
    p->on_exit = on_exit;
    p->user_data = user_data;
    if (!shell.proc) {
        proc_report_missing_later(p);
        return p;
    }
    p->id = ++shell.next_id;
    g_hash_table_insert(shell.procs, GUINT_TO_POINTER(p->id), p);
    if (!shell.reading)
        shell_read_next();
    char *prefix = g_strdup_printf("S %u ", p->id);
    line_writer_push(shell.out, prefix, start);
    g_free(prefix);
    return p;
}

void
ns_agent_proc_command(NsAgentProc *p, const char *command)
{
    if (!p || p->closed || !p->id ||
        !g_hash_table_contains(shell.procs, GUINT_TO_POINTER(p->id)))
        return;
    char *prefix = g_strdup_printf("C %u ", p->id);
    line_writer_push(shell.out, prefix, command);
    g_free(prefix);
}

void
ns_agent_proc_close(NsAgentProc *p)
{
    if (!p || p->closed)
        return;
    p->closed = TRUE;
    if (p->id && g_hash_table_contains(shell.procs, GUINT_TO_POINTER(p->id))) {
        char *prefix = g_strdup_printf("K %u", p->id);
        line_writer_push(shell.out, prefix, "");
        g_free(prefix);
        return;
    }
    if (!p->reporting)
        g_free(p);
}

#else

void
ns_agent_broker_start(const char *self_exe)
{
    (void)self_exe;
}

gboolean
ns_agent_broker_ready(void)
{
    return TRUE;
}

static void
direct_to_panel(char kind, const char *line, gpointer data)
{
    Child *c = data;
    NsAgentProc *p = c->user_data;
    if (kind == NS_AGENT_LINE_REFUSED)
        child_kill(c);
    if (!p->closed && p->on_line)
        p->on_line(kind, line, p->user_data);
}

static void
direct_line(Child *c, const char *line)
{
    ns_agent_link_program_line(c->link, line);
}

static void
direct_exit(Child *c, const char *reason)
{
    NsAgentProc *p = c->user_data;
    if (!p->closed && p->on_exit)
        p->on_exit(reason, p->user_data);
}

NsAgentProc *
ns_agent_proc_spawn(const char *start, NsAgentLineFn on_line,
                    NsAgentExitFn on_exit, gpointer user_data)
{
    NsAgentProc *p = g_new0(NsAgentProc, 1);
    p->on_line = on_line;
    p->on_exit = on_exit;
    p->user_data = user_data;
    static const NsAgentLinkHost host = {
        .to_program = child_to_program,
        .to_panel = direct_to_panel,
    };
    const char *forced = g_getenv(AGENT_PROGRAM_OVERRIDE);
    char *resolved = forced && *forced ? g_strdup(forced)
        : g_find_program_in_path(AGENT_PROGRAM_BINARY ".cmd");
    if (resolved) {
        char *argv[] = { (char *)"cmd.exe", (char *)"/d", (char *)"/c",
                         resolved, NULL };
        char *cwd = agent_work_dir();
        p->child = child_spawn(argv, NULL, cwd, direct_line, direct_exit, p);
        if (p->child)
            p->child->link = ns_agent_link_new(ns_app_self_exe(), cwd, start,
                                               &host, p->child);
        if (p->child && p->child->link)
            ns_agent_link_begin(p->child->link);
        g_free(cwd);
        g_free(resolved);
    }
    if (!p->child)
        proc_report_missing_later(p);
    return p;
}

void
ns_agent_proc_command(NsAgentProc *p, const char *command)
{
    if (p && !p->closed && p->child && !p->child->gone && p->child->link)
        ns_agent_link_command(p->child->link, command);
}

void
ns_agent_proc_close(NsAgentProc *p)
{
    if (!p || p->closed)
        return;
    p->closed = TRUE;
    if (p->child) {
        p->child->on_exit = NULL;
        child_finish(p->child, "closed");
        child_unref(p->child);
        p->child = NULL;
    }
    if (!p->reporting)
        g_free(p);
}

#endif
