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
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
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

/* Set by the SIGCHLD handler, consumed by pm_process_events(). */
static volatile sig_atomic_t g_sigchld_pending = 0;

/* Set by the SIGALRM handler (periodic timer), consumed by pm_process_events(). */
static volatile sig_atomic_t g_alarm_pending = 0;

static pid_t spawn_child(child_info_t *c);
static void  reap_children(void);

/* ------------------------------------------------------------------------ */
/* Signal handlers (async-signal-safe: they only set a flag)                 */
/* ------------------------------------------------------------------------ */

static void on_sigchld(int sig)
{
    (void)sig;
    g_sigchld_pending = 1;
}

static int install_sigchld_handler(void)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigchld;
    sigemptyset(&sa.sa_mask);
    /* SA_NOCLDSTOP: only terminations, not stop/continue, raise SIGCHLD.
     * SA_RESTART: slow system calls interrupted by SIGCHLD are restarted. */
    sa.sa_flags = SA_NOCLDSTOP | SA_RESTART;
    if (sigaction(SIGCHLD, &sa, NULL) == -1) {
        log_event("ERROR sigaction(SIGCHLD) failed: %s", strerror(errno));
        return -1;
    }
    return 0;
}

static void on_sigalrm(int sig)
{
    (void)sig;
    g_alarm_pending = 1;
}

/* (Re)arms the repeating ITIMER_REAL timer with the given period. */
static int set_timer_period(int seconds)
{
    struct itimerval tv;

    memset(&tv, 0, sizeof(tv));
    tv.it_value.tv_sec    = seconds; /* first expiry */
    tv.it_interval.tv_sec = seconds; /* then periodic */
    if (setitimer(ITIMER_REAL, &tv, NULL) == -1) {
        log_event("ERROR setitimer() failed: %s", strerror(errno));
        return -1;
    }
    return 0;
}

/*
 * Installs the SIGALRM handler and starts a repeating ITIMER_REAL timer
 * that fires every PM_CHECK_INTERVAL_SEC seconds.
 */
static int start_periodic_timer(void)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigalrm;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    if (sigaction(SIGALRM, &sa, NULL) == -1) {
        log_event("ERROR sigaction(SIGALRM) failed: %s", strerror(errno));
        return -1;
    }

    if (set_timer_period(PM_CHECK_INTERVAL_SEC) == -1)
        return -1;
    log_event("TIMER periodic check every %d s", PM_CHECK_INTERVAL_SEC);
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Internal helpers                                                          */
/* ------------------------------------------------------------------------ */

static child_info_t *find_child_by_pid(pid_t pid)
{
    int i;

    for (i = 0; i < g_child_count; i++) {
        if (g_children[i].pid == pid)
            return &g_children[i];
    }
    return NULL;
}

/*
 * Records how a reaped child ended and moves it to its next state:
 *   - during shutdown            -> STOPPED
 *   - exit status 0              -> EXITED  (normal termination)
 *   - non-zero exit or a signal  -> CRASHED (unexpected termination)
 */
static void handle_child_exit(child_info_t *c, int status)
{
    long pid    = (long)c->pid;
    long uptime = (long)(time(NULL) - c->start_time);

    c->pid = -1;

    if (WIFEXITED(status)) {
        c->last_exit_code = WEXITSTATUS(status);
        c->last_signal    = 0;
    } else if (WIFSIGNALED(status)) {
        c->last_exit_code = -1;
        c->last_signal    = WTERMSIG(status);
    }

    if (g_shutting_down) {
        c->state = CHILD_STOPPED;
        if (c->last_signal != 0)
            log_event("STOPPED %s pid=%ld by signal %d (%s) during shutdown",
                      c->name, pid, c->last_signal, strsignal(c->last_signal));
        else
            log_event("STOPPED %s pid=%ld exit_code=%d during shutdown",
                      c->name, pid, c->last_exit_code);
        return;
    }

    if (c->last_signal == 0 && c->last_exit_code == 0) {
        c->state = CHILD_EXITED;
        log_event("EXIT %s pid=%ld exit_code=0 after %lds (normal termination)",
                  c->name, pid, uptime);
        return;
    }

    c->state = CHILD_CRASHED;
    if (c->last_signal != 0)
        log_event("CRASH %s pid=%ld killed by signal %d (%s) after %lds "
                  "(unexpected termination)",
                  c->name, pid, c->last_signal, strsignal(c->last_signal),
                  uptime);
    else
        log_event("CRASH %s pid=%ld exit_code=%d after %lds "
                  "(unexpected termination)",
                  c->name, pid, c->last_exit_code, uptime);
}

/*
 * Bounded automatic restart. Every CRASHED child is restarted while its
 * restart_count is below PM_MAX_RESTARTS; once the limit is reached it is
 * marked FAILED and never started again, so the watchdog cannot enter an
 * infinite restart loop. A failed fork() also consumes an attempt, so the
 * retry is bounded as well. Nothing is restarted during shutdown.
 */
static void restart_crashed_children(void)
{
    int i;

    if (g_shutting_down)
        return;

    for (i = 0; i < g_child_count; i++) {
        child_info_t *c = &g_children[i];

        if (c->state != CHILD_CRASHED)
            continue;

        if (c->restart_count >= PM_MAX_RESTARTS) {
            c->state = CHILD_FAILED;
            log_event("GIVEUP %s restart limit (%d) reached, "
                      "no further restart attempts",
                      c->name, PM_MAX_RESTARTS);
            continue;
        }

        c->restart_count++;
        log_event("RESTART %s attempt %d/%d",
                  c->name, c->restart_count, PM_MAX_RESTARTS);
        if (spawn_child(c) == -1)
            log_event("ERROR restart of %s failed, will retry", c->name);
    }
}

/*
 * Periodic health check, run from the main flow when SIGALRM has fired.
 *   1. Reaps children even if no SIGCHLD was seen. Signals are not queued
 *      and can be lost, so this is a safety net against missed terminations
 *      and zombie processes.
 *   2. Verifies with kill(pid, 0) that every RUNNING child still exists.
 *   3. Logs a one-line summary of all child states.
 * Children left in CRASHED state (e.g. a failed fork) are retried by
 * restart_crashed_children(), which pm_process_events() runs afterwards.
 */
static void periodic_check(void)
{
    int counts[CHILD_STOPPED + 1];
    int i;

    reap_children();

    memset(counts, 0, sizeof(counts));
    for (i = 0; i < g_child_count; i++) {
        child_info_t *c = &g_children[i];

        if (c->state == CHILD_RUNNING && kill(c->pid, 0) == -1 &&
            errno == ESRCH) {
            log_event("WARN %s pid=%ld no longer exists, marking as crashed",
                      c->name, (long)c->pid);
            c->pid   = -1;
            c->state = CHILD_CRASHED;
        }
        counts[c->state]++;
    }

    log_event("CHECK running=%d exited=%d crashed=%d failed=%d stopped=%d",
              counts[CHILD_RUNNING], counts[CHILD_EXITED],
              counts[CHILD_CRASHED], counts[CHILD_FAILED],
              counts[CHILD_STOPPED]);
}

/*
 * Reaps every terminated child without blocking. One SIGCHLD may stand for
 * several terminations (signals are not queued), so waitpid() is called in a
 * loop until no more terminated children are left. This also prevents
 * zombie processes.
 */
static void reap_children(void)
{
    for (;;) {
        int status;
        pid_t pid = waitpid(-1, &status, WNOHANG);
        child_info_t *c;

        if (pid == 0)
            break;                      /* children exist, none finished */
        if (pid == -1) {
            if (errno == EINTR)
                continue;
            if (errno != ECHILD)        /* ECHILD: no children at all */
                log_event("ERROR waitpid() failed: %s", strerror(errno));
            break;
        }

        c = find_child_by_pid(pid);
        if (c == NULL) {
            log_event("WARN reaped unknown child pid=%ld", (long)pid);
            continue;
        }
        handle_child_exit(c, status);
    }
}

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
    g_shutting_down   = 0;
    g_sigchld_pending = 0;
    g_alarm_pending   = 0;

    if (install_sigchld_handler() == -1)
        return -1;
    if (start_periodic_timer() == -1)
        return -1;

    g_initialized = 1;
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

void pm_process_events(void)
{
    if (!g_initialized)
        return;

    /* Clear the flag before reaping: a SIGCHLD that arrives while we are
     * reaping sets it again and is handled on the next call. */
    if (g_sigchld_pending) {
        g_sigchld_pending = 0;
        reap_children();
    }

    if (g_alarm_pending) {
        g_alarm_pending = 0;
        periodic_check();
    }

    restart_crashed_children();
}

void pm_begin_shutdown(void)
{
    if (g_shutting_down)
        return;

    g_shutting_down = 1;
    log_event("SHUTDOWN process manager: no more starts or restarts");

    /* Faster ticks so the main loop can enforce its shutdown timeout. */
    if (g_initialized)
        set_timer_period(PM_SHUTDOWN_TICK_SEC);
}

int pm_signal_all(int sig)
{
    int i;
    int sent = 0;

    for (i = 0; i < g_child_count; i++) {
        child_info_t *c = &g_children[i];

        if (c->state != CHILD_RUNNING || c->pid <= 0)
            continue;

        if (kill(c->pid, sig) == 0) {
            sent++;
            log_event("SIGNAL sent %s to %s pid=%ld",
                      strsignal(sig), c->name, (long)c->pid);
        } else if (errno != ESRCH) {
            /* ESRCH: already dead, it will be reaped on the next event. */
            log_event("ERROR kill(%ld, %d) for %s failed: %s",
                      (long)c->pid, sig, c->name, strerror(errno));
        }
    }
    return sent;
}

int pm_alive_count(void)
{
    int i;
    int alive = 0;

    for (i = 0; i < g_child_count; i++) {
        if (g_children[i].state == CHILD_RUNNING)
            alive++;
    }
    return alive;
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
