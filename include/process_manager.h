/*
 * process_manager.h - Child process management module (Student 2)
 *
 * Responsibilities:
 *   - Starting worker child processes with fork() + exec()
 *   - Detecting child termination with SIGCHLD + waitpid()
 *   - Telling normal exits apart from unexpected terminations
 *   - Restarting unexpectedly terminated children (bounded)
 *   - Periodic health check driven by SIGALRM / setitimer()
 *
 * Signal ownership:
 *   This module installs the SIGCHLD and SIGALRM handlers itself.
 *   The handlers only set volatile sig_atomic_t flags; all real work
 *   (waitpid, restart, logging) is done in pm_process_events(), which
 *   the main loop calls every time it wakes up.
 *
 *   Because SIGALRM is used for the periodic check, the rest of the
 *   program must NOT use sleep() or alarm(). Use pause() / sigsuspend()
 *   (or nanosleep() for short waits) instead.
 */
#ifndef PROCESS_MANAGER_H
#define PROCESS_MANAGER_H

#include <sys/types.h>
#include <time.h>

/* Upper bound on the number of supervised children. */
#define PM_MAX_CHILDREN        8

/* A child that terminates unexpectedly is restarted at most this many times. */
#define PM_MAX_RESTARTS        3

/* Period of the SIGALRM-driven health check, in seconds. */
#define PM_CHECK_INTERVAL_SEC  5

/* Timer period during shutdown, so the main loop can enforce its timeout. */
#define PM_SHUTDOWN_TICK_SEC   1

/* Worker executable started by exec(); the Makefile builds it here. */
#define PM_WORKER_PATH         "./worker"

/* Life-cycle state of a supervised child. */
typedef enum {
    CHILD_NOT_STARTED = 0, /* slot configured, never started            */
    CHILD_RUNNING,         /* process is alive                           */
    CHILD_EXITED,          /* exited normally with status 0, no restart  */
    CHILD_CRASHED,         /* died unexpectedly, waiting to be restarted */
    CHILD_FAILED,          /* restart limit exceeded, given up           */
    CHILD_STOPPED          /* terminated by us during shutdown           */
} child_state_t;

/* Information kept for every supervised child (read-only for other modules). */
typedef struct {
    char          name[32];      /* logical name, e.g. "worker-A"            */
    char          mode[16];      /* worker mode: "normal", "crash", "forever" */
    int           duration;      /* seconds argument passed to the worker   */
    pid_t         pid;           /* current PID, or -1 when not running      */
    child_state_t state;         /* current life-cycle state                 */
    int           restart_count; /* restarts performed so far                */
    int           last_exit_code;/* exit code of the last termination, or -1 */
    int           last_signal;   /* signal that killed it last time, or 0    */
    time_t        start_time;    /* when the current instance was started    */
} child_info_t;

/*
 * Installs the SIGCHLD and SIGALRM handlers and starts the periodic timer.
 * Must be called once, before pm_start_all().
 * Returns 0 on success, -1 on error.
 */
int pm_init(void);

/*
 * Starts every configured worker (at least two) using fork() + exec().
 * Returns the number of children started, or -1 if none could be started.
 */
int pm_start_all(void);

/*
 * Main-loop hook. Call it every time the main loop wakes up (after
 * pause() / sigsuspend() returns). It reaps terminated children with
 * waitpid(WNOHANG), classifies how they ended, restarts them when allowed,
 * and runs the periodic check when the timer has fired.
 * Safe to call at any time, even when no signal arrived.
 */
void pm_process_events(void);

/*
 * Enters shutdown mode: no child is started or restarted after this call.
 * The periodic timer switches to PM_SHUTDOWN_TICK_SEC ticks, so a main loop
 * blocked in pause() / sigsuspend() wakes up at least once per tick and can
 * enforce its shutdown timeout even if no child terminates.
 * Typical sequence (main):
 *   pm_begin_shutdown();
 *   pm_signal_all(SIGTERM);
 *   while (pm_alive_count() > 0 && !timeout) { wait; pm_process_events(); }
 *   if (pm_alive_count() > 0) { pm_signal_all(SIGKILL); wait and reap again; }
 */
void pm_begin_shutdown(void);

/*
 * Sends signal 'sig' to every running child with kill().
 * Returns the number of children the signal was sent to.
 */
int pm_signal_all(int sig);

/*
 * Returns the number of children that are still running. A child is counted
 * until it has been reaped, so call pm_process_events() before checking.
 */
int pm_alive_count(void);

/* Returns the number of configured child slots. */
int pm_get_child_count(void);

/*
 * Returns a read-only pointer to the i-th child (0 <= i < pm_get_child_count()),
 * or NULL if the index is out of range.
 */
const child_info_t *pm_get_child(int i);

/* Returns a printable name for a state, e.g. "RUNNING". */
const char *pm_state_str(child_state_t state);

#endif /* PROCESS_MANAGER_H */
