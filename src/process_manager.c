/*
 * process_manager.c - Child process management module (Student 2)
 *
 * See include/process_manager.h for the public interface.
 */
#define _POSIX_C_SOURCE 200809L

#include "process_manager.h"
#include "logger.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* Workers started by pm_start_all(); covers the scenarios of the project. */
typedef struct {
    const char *name;
    const char *mode;
    int         duration;
} child_spec_t;

static const child_spec_t k_default_children[] = {
    { "worker-A", "forever", 0 }, /* long running: status report, SIGKILL test */
    { "worker-B", "crash",   5 }, /* fails every 5 s: restart and limit test   */
    { "worker-C", "normal",  8 }, /* finishes after 8 s: normal termination    */
};

#define DEFAULT_CHILD_COUNT \
    ((int)(sizeof(k_default_children) / sizeof(k_default_children[0])))

static child_info_t g_children[PM_MAX_CHILDREN];
static int          g_child_count   = 0;
static int          g_initialized   = 0;
static int          g_shutting_down = 0;

/* ------------------------------------------------------------------------ */
/* Internal helpers                                                          */
/* ------------------------------------------------------------------------ */

/*
 * Runs in the child between fork() and exec(). exec() resets caught signals
 * to their default action, but ignored signals and the signal mask are
 * inherited, so both are reset explicitly to give the worker a clean state.
 */
static void reset_signals_in_child(void)
{
    static const int sigs[] = { SIGINT, SIGTERM, SIGUSR1, SIGCHLD, SIGALRM };
    struct sigaction sa;
    sigset_t empty;
    size_t i;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    for (i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++)
        sigaction(sigs[i], &sa, NULL);

    sigemptyset(&empty);
    sigprocmask(SIG_SETMASK, &empty, NULL);
}

/*
 * Starts one child with fork() + execv(). On success the slot is updated and
 * the child's PID is returned; on failure -1 is returned.
 */
static pid_t spawn_child(child_info_t *c)
{
    char path[] = PM_WORKER_PATH;
    char duration[16];
    char *argv[5];
    pid_t pid;

    snprintf(duration, sizeof(duration), "%d", c->duration);
    argv[0] = path;
    argv[1] = c->name;
    argv[2] = c->mode;
    argv[3] = duration;
    argv[4] = NULL;

    pid = fork();
    if (pid == -1) {
        log_event("ERROR fork() failed for %s: %s", c->name, strerror(errno));
        return -1;
    }

    if (pid == 0) {
        /* Child process. */
        static const char msg[] = "watchdog: execv() failed\n";

        reset_signals_in_child();
        execv(path, argv);
        /* Only reached if exec failed; use async-signal-safe calls only. */
        (void)write(STDERR_FILENO, msg, sizeof(msg) - 1);
        _exit(127);
    }

    /* Parent process. */
    c->pid        = pid;
    c->state      = CHILD_RUNNING;
    c->start_time = time(NULL);
    log_event("START %s pid=%ld mode=%s duration=%d restarts=%d/%d",
              c->name, (long)pid, c->mode, c->duration,
              c->restart_count, PM_MAX_RESTARTS);
    return pid;
}

static void load_default_children(void)
{
    int i;

    g_child_count = 0;
    for (i = 0; i < DEFAULT_CHILD_COUNT && i < PM_MAX_CHILDREN; i++) {
        child_info_t *c = &g_children[g_child_count++];

        memset(c, 0, sizeof(*c));
        snprintf(c->name, sizeof(c->name), "%s", k_default_children[i].name);
        snprintf(c->mode, sizeof(c->mode), "%s", k_default_children[i].mode);
        c->duration       = k_default_children[i].duration;
        c->pid            = -1;
        c->state          = CHILD_NOT_STARTED;
        c->restart_count  = 0;
        c->last_exit_code = -1;
        c->last_signal    = 0;
        c->start_time     = 0;
    }
}

/* ------------------------------------------------------------------------ */
/* Public interface                                                          */
/* ------------------------------------------------------------------------ */

int pm_init(void)
{
    if (g_initialized)
        return 0;

    load_default_children();
    g_shutting_down = 0;
    g_initialized   = 1;
    return 0;
}

int pm_start_all(void)
{
    int i;
    int started = 0;

    if (!g_initialized || g_shutting_down)
        return -1;

    for (i = 0; i < g_child_count; i++) {
        if (g_children[i].state != CHILD_NOT_STARTED)
            continue;
        if (spawn_child(&g_children[i]) > 0)
            started++;
    }

    log_event("STARTUP %d of %d children started", started, g_child_count);
    return started > 0 ? started : -1;
}

int pm_get_child_count(void)
{
    return g_child_count;
}

const child_info_t *pm_get_child(int i)
{
    if (i < 0 || i >= g_child_count)
        return NULL;
    return &g_children[i];
}

const char *pm_state_str(child_state_t state)
{
    switch (state) {
    case CHILD_NOT_STARTED: return "NOT_STARTED";
    case CHILD_RUNNING:     return "RUNNING";
    case CHILD_EXITED:      return "EXITED";
    case CHILD_CRASHED:     return "CRASHED";
    case CHILD_FAILED:      return "FAILED";
    case CHILD_STOPPED:     return "STOPPED";
    }
    return "UNKNOWN";
}
