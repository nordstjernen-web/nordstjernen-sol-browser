/* Nordstjernen: starts the agent program outside the shell sandbox, carries its lines and runs its installer and sign-in. */

#include "agentproc.h"

#include <gio/gio.h>
#include <stdio.h>
#include <string.h>

#include "agentlink.h"
#include "agentprogram.h"
#include "procview.h"

#ifdef G_OS_WIN32
#include <windows.h>
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#define SHELL_LOOKUP_TIMEOUT_S 5
#define SHELL_OUTPUT_MAX       (256 * 1024)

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
    gboolean          is_job;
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
#else
    const char *pid = c->proc ? g_subprocess_get_identifier(c->proc) : NULL;
    if (pid) {
        gint64 p = g_ascii_strtoll(pid, NULL, 10);
        if (p > 1)
            kill(-(pid_t)p, SIGKILL);
    }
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
job_ended(GObject *src, GAsyncResult *res, gpointer data)
{
    Child *c = data;
    gboolean ended = g_subprocess_wait_finish(G_SUBPROCESS(src), res, NULL);
    child_finish(c, ended && g_subprocess_get_successful(c->proc)
                        ? NS_AGENT_EXIT_DONE : NS_AGENT_EXIT_FAILED);
    child_unref(c);
}

static void
child_line_done(GObject *src, GAsyncResult *res, gpointer data)
{
    Child *c = data;
    gsize len = 0;
    char *line = g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(src),
                                                      res, &len, NULL);
    if (!line && c->is_job && !c->gone) {
        g_subprocess_wait_async(c->proc, c->cancel, job_ended, c);
        return;
    }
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

#ifndef G_OS_WIN32
static void
own_process_group(gpointer data)
{
    (void)data;
    setpgid(0, 0);
}
#endif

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
#ifndef G_OS_WIN32
    g_subprocess_launcher_set_child_setup(l, own_process_group, NULL, NULL);
#endif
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
sign_in_page(const char *line)
{
    const char *start = strstr(line, "https://");
    if (!start)
        return NULL;
    char *url = g_strndup(start, strcspn(start, " \t\r\"'<>"));
    GUri *uri = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
    const char *host = uri ? g_uri_get_host(uri) : NULL;
    gboolean known = host && (!strcmp(host, "claude.ai") ||
                              !strcmp(host, "claude.com") ||
                              !strcmp(host, "auth.openai.com") ||
                              g_str_has_suffix(host, ".claude.com") ||
                              g_str_has_suffix(host, ".anthropic.com"));
    g_clear_pointer(&uri, g_uri_unref);
    if (!known)
        g_clear_pointer(&url, g_free);
    return url;
}

static char **
clean_environ(char **envp)
{
    static const char *const nested[] = { "CLAUDECODE", "CLAUDE_CODE_ENTRYPOINT",
                                          "CLAUDE_CODE_SSE_PORT" };
    envp = g_environ_setenv(envp, "CODEX_NON_INTERACTIVE", "true", TRUE);
    for (gsize i = 0; i < G_N_ELEMENTS(nested); i++)
        envp = g_environ_unsetenv(envp, nested[i]);
    return envp;
}

static char **
job_argv(const char *job, const NsAgentProgram *program, const char *path)
{
    if (!strcmp(job, NS_AGENT_JOB_INSTALL)) {
#ifdef G_OS_WIN32
        g_autofree char *script = g_strdup_printf("irm %s.ps1 | iex",
                                                  program->installer);
        const char *const install[] = {
            "powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
            "-Command", script, NULL };
#else
        g_autofree char *script = g_strdup_printf(
            "set -e; f=$(mktemp); trap 'rm -f \"$f\"' EXIT; "
            "curl -fsSL --proto '=https' %s.sh -o \"$f\"; bash \"$f\"",
            program->installer);
        const char *const install[] = { "/bin/sh", "-c", script, NULL };
#endif
        return g_strdupv((char **)install);
    }
    const char *const sign_in[] = { path, program->sign_in[0],
                                    program->sign_in[1], NULL };
    const char *const update[] = { path, program->update, NULL };
    if (path && !strcmp(job, NS_AGENT_JOB_SIGN_IN))
        return g_strdupv((char **)sign_in);
    if (path && !strcmp(job, NS_AGENT_JOB_UPDATE))
        return g_strdupv((char **)update);
    return NULL;
}

static const NsAgentProgram *
job_parse(const char *what, char **job)
{
    char **words = g_strsplit(what, " ", 2);
    const NsAgentProgram *program = g_strv_length(words) == 2
        ? ns_agent_program_find(words[1]) : NULL;
    *job = program ? g_strdup(words[0]) : NULL;
    g_strfreev(words);
    return program;
}

#ifdef G_OS_WIN32

static char *
agent_work_dir(void)
{
    char *dir = g_build_filename(g_get_user_cache_dir(), "nordstjernen",
                                 "agent", NULL);
    g_mkdir_with_parents(dir, 0700);
    return dir;
}

#endif

#ifndef G_OS_WIN32

static void
own_session(gpointer data)
{
    (void)data;
    setsid();
}

static char *
read_until(int fd, gint64 deadline_us)
{
    GString *text = g_string_new(NULL);
    char buf[4096];
    while (text->len < SHELL_OUTPUT_MAX) {
        gint64 left_ms = (deadline_us - g_get_monotonic_time()) / 1000;
        GPollFD poll_fd = { .fd = fd, .events = G_IO_IN | G_IO_HUP };
        if (left_ms <= 0 || g_poll(&poll_fd, 1, (int)left_ms) <= 0)
            break;
        gsize want = MIN(sizeof buf, (gsize)SHELL_OUTPUT_MAX - text->len);
        gssize got = read(fd, buf, want);
        if (got <= 0)
            break;
        g_string_append_len(text, buf, got);
    }
    return g_string_free(text, FALSE);
}

static char *
login_shell_output(char **argv)
{
    GPid pid = 0;
    int out_fd = -1;
    if (!g_spawn_async_with_pipes("/", argv, NULL,
                                  G_SPAWN_STDERR_TO_DEV_NULL |
                                  G_SPAWN_DO_NOT_REAP_CHILD, own_session, NULL,
                                  &pid, NULL, &out_fd, NULL, NULL))
        return NULL;
    char *out = read_until(out_fd, g_get_monotonic_time() +
                                   SHELL_LOOKUP_TIMEOUT_S * G_USEC_PER_SEC);
    close(out_fd);
    if (pid > 1)
        kill(-pid, SIGKILL);
    if (pid > 0)
        kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    g_spawn_close_pid(pid);
    return out;
}

static char *
login_shell_lookup(const char *binary)
{
    const char *login = g_getenv("SHELL");
    if (!login || !g_path_is_absolute(login))
        return NULL;
    char *script = g_strdup_printf("command -v %s", binary);
    char *argv[] = { (char *)login, (char *)"-l", (char *)"-i", (char *)"-c",
                     script, NULL };
    char *out = login_shell_output(argv);
    char *found = NULL;
    if (out) {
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
runnable(const char *dir, const char *binary)
{
    char *path = g_build_filename(dir, binary, NULL);
    if (!g_file_test(path, G_FILE_TEST_IS_EXECUTABLE))
        g_clear_pointer(&path, g_free);
    return path;
}

static char *
program_resolve(const NsAgentProgram *program)
{
    const char *forced = g_getenv(program->override_env);
    if (forced && g_path_is_absolute(forced))
        return g_file_test(forced, G_FILE_TEST_IS_EXECUTABLE)
            ? g_strdup(forced) : NULL;
    char *found = g_find_program_in_path(program->binary);
    static const char *const dirs[] = { ".local/bin", ".claude/local",
                                        ".npm-global/bin", ".volta/bin",
                                        ".bun/bin" };
    for (gsize i = 0; !found && i < G_N_ELEMENTS(dirs); i++) {
        g_autofree char *dir = g_build_filename(g_get_home_dir(), dirs[i], NULL);
        found = runnable(dir, program->binary);
    }
    const char *const system_dirs[] = { "/opt/homebrew/bin", "/usr/local/bin",
                                        program->inside_app };
    for (gsize i = 0; !found && i < G_N_ELEMENTS(system_dirs); i++)
        if (system_dirs[i])
            found = runnable(system_dirs[i], program->binary);
    return found ? found : login_shell_lookup(program->binary);
}

static const NsAgentProgram *
program_choose(const char *start, char **path)
{
    g_autofree char *wanted = ns_agent_link_wanted_program(start);
    if (wanted) {
        *path = program_resolve(ns_agent_program_find(wanted));
        return ns_agent_program_find(wanted);
    }
    *path = program_resolve(&ns_agent_claude);
    if (*path)
        return &ns_agent_claude;
    *path = program_resolve(&ns_agent_codex);
    return *path ? &ns_agent_codex : &ns_agent_claude;
}

static char **
program_environ(const char *resolved)
{
    char **envp = clean_environ(g_get_environ());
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
broker_keep(guint id, Child *c)
{
    c->id = id;
    g_hash_table_insert(broker.children, GUINT_TO_POINTER(id), c);
}

static void
broker_spawn(guint id, const char *start)
{
    static const NsAgentLinkHost host = {
        .to_program = child_to_program,
        .to_panel = broker_to_panel,
    };
    char *resolved = NULL;
    const NsAgentProgram *program = program_choose(start, &resolved);
    if (!resolved) {
        g_autofree char *named = g_strdup_printf("%c%s", NS_AGENT_LINE_PROGRAM,
                                                 program->id);
        broker_emit('O', id, named);
        broker_emit('X', id, NS_AGENT_EXIT_MISSING);
        return;
    }
    Child *c = NULL;
    NsAgentLink *link = ns_agent_link_new(program->id, broker.self_exe, start,
                                          &host);
    if (link) {
        char **argv = ns_agent_link_argv(link, resolved);
        char **envp = ns_agent_link_environ(link, program_environ(resolved));
        c = child_spawn(argv, envp, "/", broker_child_line, broker_child_exit,
                        NULL);
        g_strfreev(envp);
        g_strfreev(argv);
    }
    g_free(resolved);
    if (!c) {
        ns_agent_link_free(link);
        broker_emit('X', id, NS_AGENT_EXIT_FAILED);
        return;
    }
    c->link = link;
    ns_agent_link_set_user_data(link, c);
    broker_keep(id, c);
    ns_agent_link_begin(link);
}

static void
broker_job_line(Child *c, const char *line)
{
    char *url = sign_in_page(line);
    if (url)
        broker_emit('O', c->id, url);
    g_free(url);
}

static void
broker_run_job(guint id, const char *what)
{
    g_autofree char *job = NULL;
    const NsAgentProgram *program = job_parse(what, &job);
    char *path = program ? program_resolve(program) : NULL;
    char **argv = program ? job_argv(job, program, path) : NULL;
    char **envp = path ? program_environ(path)
                       : clean_environ(g_get_environ());
    Child *c = argv ? child_spawn(argv, envp, "/", broker_job_line,
                                  broker_child_exit, NULL) : NULL;
    g_strfreev(envp);
    g_strfreev(argv);
    g_free(path);
    if (!c) {
        broker_emit('X', id, NS_AGENT_EXIT_FAILED);
        return;
    }
    c->is_job = TRUE;
    broker_keep(id, c);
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
    else if (tag == 'J' && id && !c)
        broker_run_job(id, rest);
    else if (tag == 'C' && c && c->link)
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

static NsAgentProc *
shell_start(char tag, const char *what, NsAgentLineFn on_line,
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
    char *prefix = g_strdup_printf("%c %u ", tag, p->id);
    line_writer_push(shell.out, prefix, what);
    g_free(prefix);
    return p;
}

NsAgentProc *
ns_agent_proc_spawn(const char *start, NsAgentLineFn on_line,
                    NsAgentExitFn on_exit, gpointer user_data)
{
    return shell_start('S', start, on_line, on_exit, user_data);
}

NsAgentProc *
ns_agent_proc_run_job(const char *what, NsAgentLineFn on_line,
                      NsAgentExitFn on_exit, gpointer user_data)
{
    return shell_start('J', what, on_line, on_exit, user_data);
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

static gboolean direct_allowed;

void
ns_agent_broker_start(const char *self_exe)
{
    direct_allowed = self_exe != NULL;
}

gboolean
ns_agent_broker_ready(void)
{
    return direct_allowed;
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

static char *
direct_resolve(const NsAgentProgram *program)
{
    const char *forced = g_getenv(program->override_env);
    if (forced && *forced)
        return g_strdup(forced);
    g_autofree char *name = g_strconcat(program->binary, ".exe", NULL);
    char *found = g_find_program_in_path(name);
    if (found)
        return found;
    found = g_build_filename(g_get_home_dir(), ".local", "bin", name, NULL);
    if (!g_file_test(found, G_FILE_TEST_EXISTS))
        g_clear_pointer(&found, g_free);
    return found;
}

static const NsAgentProgram *
direct_choose(const char *start, char **path)
{
    g_autofree char *wanted = ns_agent_link_wanted_program(start);
    const NsAgentProgram *program = wanted ? ns_agent_program_find(wanted)
                                           : &ns_agent_claude;
    *path = direct_resolve(program);
    if (!*path && !wanted) {
        *path = direct_resolve(&ns_agent_codex);
        program = *path ? &ns_agent_codex : program;
    }
    return program;
}

static NsAgentProc *
direct_new(NsAgentLineFn on_line, NsAgentExitFn on_exit, gpointer user_data)
{
    NsAgentProc *p = g_new0(NsAgentProc, 1);
    p->on_line = on_line;
    p->on_exit = on_exit;
    p->user_data = user_data;
    return p;
}

NsAgentProc *
ns_agent_proc_spawn(const char *start, NsAgentLineFn on_line,
                    NsAgentExitFn on_exit, gpointer user_data)
{
    static const NsAgentLinkHost host = {
        .to_program = child_to_program,
        .to_panel = direct_to_panel,
    };
    NsAgentProc *p = direct_new(on_line, on_exit, user_data);
    char *path = NULL;
    const NsAgentProgram *program = direct_choose(start, &path);
    NsAgentLink *link = path
        ? ns_agent_link_new(program->id, ns_app_self_exe(), start, &host) : NULL;
    if (link) {
        char *cwd = agent_work_dir();
        char **argv = ns_agent_link_argv(link, path);
        char **envp = ns_agent_link_environ(link,
                                            clean_environ(g_get_environ()));
        p->child = child_spawn(argv, envp, cwd, direct_line, direct_exit, p);
        g_strfreev(envp);
        g_strfreev(argv);
        g_free(cwd);
    }
    g_free(path);
    if (!p->child) {
        ns_agent_link_free(link);
        proc_report_missing_later(p);
        return p;
    }
    p->child->link = link;
    ns_agent_link_set_user_data(link, p->child);
    ns_agent_link_begin(link);
    return p;
}

static void
direct_job_line(Child *c, const char *line)
{
    NsAgentProc *p = c->user_data;
    char *url = sign_in_page(line);
    if (url && !p->closed && p->on_line)
        p->on_line(url[0], url + 1, p->user_data);
    g_free(url);
}

NsAgentProc *
ns_agent_proc_run_job(const char *what, NsAgentLineFn on_line,
                      NsAgentExitFn on_exit, gpointer user_data)
{
    NsAgentProc *p = direct_new(on_line, on_exit, user_data);
    g_autofree char *job = NULL;
    const NsAgentProgram *program = job_parse(what, &job);
    char *path = program ? direct_resolve(program) : NULL;
    char **argv = program ? job_argv(job, program, path) : NULL;
    char **envp = clean_environ(g_get_environ());
    char *cwd = agent_work_dir();
    p->child = argv ? child_spawn(argv, envp, cwd, direct_job_line, direct_exit,
                                  p) : NULL;
    g_free(cwd);
    g_strfreev(envp);
    g_strfreev(argv);
    g_free(path);
    if (p->child)
        p->child->is_job = TRUE;
    else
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

const char *
ns_agent_program_label(const char *id)
{
    const NsAgentProgram *program = ns_agent_program_find(id);
    return program ? program->label : ns_agent_claude.label;
}

const char *
ns_agent_program_page(const char *id)
{
    const NsAgentProgram *program = ns_agent_program_find(id);
    return program ? program->install_page : ns_agent_claude.install_page;
}
