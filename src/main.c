#define _POSIX_C_SOURCE 200809L

#include "signal_manager.h"
#include "process_manager.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define SHUTDOWN_TIMEOUT_SECONDS 5

/*
 * Temporary status output for integration testing.
 * Student 3's logger/reporting function will replace this later.
 */
static void print_status_to_console(void)
{
    int i;
    int child_count = pm_get_child_count();

    printf("Status report (temporary console output):\n");

    for (i = 0; i < child_count; i++) {
        const child_info_t *child = pm_get_child(i);

        if (child == NULL)
            continue;

        if (child->state == CHILD_RUNNING && child->pid > 0) {
            printf("  %s: PID=%ld, state=%s\n",
                   child->name, (long)child->pid,
                   pm_state_str(child->state));
        } else {
            printf("  %s: PID=none, state=%s\n",
                   child->name, pm_state_str(child->state));
        }
    }

    fflush(stdout);
}

/*
 * Stop all supervised children. The process manager's one-second SIGALRM
 * tick wakes this loop while the shutdown deadline is being enforced.
 */
static int shutdown_children(const sigset_t *wait_mask)
{
    time_t deadline;

    pm_process_events();
    pm_begin_shutdown();
    (void)pm_signal_all(SIGTERM);

    deadline = time(NULL) + SHUTDOWN_TIMEOUT_SECONDS;

    while (pm_alive_count() > 0) {
        pm_process_events();

        if (pm_alive_count() == 0)
            break;

        if (time(NULL) >= deadline)
            break;

        if (sigsuspend(wait_mask) == -1 && errno != EINTR) {
            perror("sigsuspend during graceful shutdown");
            break;
        }
    }

    pm_process_events();

    if (pm_alive_count() > 0) {
        fprintf(stderr,
                "Shutdown timeout (%d seconds): sending SIGKILL to remaining children.\n",
                SHUTDOWN_TIMEOUT_SECONDS);
        (void)pm_signal_all(SIGKILL);

        /* Reap every child after SIGKILL before allowing the watchdog to exit. */
        while (pm_alive_count() > 0) {
            pm_process_events();

            if (pm_alive_count() == 0)
                break;

            if (sigsuspend(wait_mask) == -1 && errno != EINTR) {
                perror("sigsuspend while waiting for SIGKILL cleanup");
                /* Continue polling through pm_process_events(). */
            }
        }
    }

    pm_process_events();
    return (pm_alive_count() == 0) ? 0 : -1;
}

int main(void)
{
    sigset_t blocked_signals;
    sigset_t previous_mask;
    sigset_t wait_mask;
    int started;
    int exit_status = EXIT_SUCCESS;

    /* Block every signal managed by the main program and process manager. */
    if (sigemptyset(&blocked_signals) == -1 ||
        sigaddset(&blocked_signals, SIGINT) == -1 ||
        sigaddset(&blocked_signals, SIGTERM) == -1 ||
        sigaddset(&blocked_signals, SIGUSR1) == -1 ||
        sigaddset(&blocked_signals, SIGCHLD) == -1 ||
        sigaddset(&blocked_signals, SIGALRM) == -1) {
        perror("Signal set initialization");
        return EXIT_FAILURE;
    }

    /* Keep managed signals blocked while their handlers are installed. */
    if (sigprocmask(SIG_BLOCK, &blocked_signals, &previous_mask) == -1) {
        perror("sigprocmask");
        return EXIT_FAILURE;
    }

    if (signal_manager_init() == -1) {
        perror("signal_manager_init");
        (void)sigprocmask(SIG_SETMASK, &previous_mask, NULL);
        return EXIT_FAILURE;
    }

    /* Student 2's module installs SIGCHLD/SIGALRM handlers and its timer. */
    if (pm_init() == -1) {
        fprintf(stderr, "pm_init failed.\n");
        (void)sigprocmask(SIG_SETMASK, &previous_mask, NULL);
        return EXIT_FAILURE;
    }

    /* Restore the caller's mask for unrelated signals, but unblock all five
     * managed signals atomically whenever sigsuspend() waits. */
    wait_mask = previous_mask;
    if (sigdelset(&wait_mask, SIGINT) == -1 ||
        sigdelset(&wait_mask, SIGTERM) == -1 ||
        sigdelset(&wait_mask, SIGUSR1) == -1 ||
        sigdelset(&wait_mask, SIGCHLD) == -1 ||
        sigdelset(&wait_mask, SIGALRM) == -1) {
        perror("sigdelset");
        (void)shutdown_children(&wait_mask);
        (void)sigprocmask(SIG_SETMASK, &previous_mask, NULL);
        return EXIT_FAILURE;
    }

    printf("Watchdog started. PID: %ld\n", (long)getpid());
    fflush(stdout);

    started = pm_start_all();
    if (started < 2) {
        fprintf(stderr,
                "Unable to start the required minimum of two child processes.\n");
        (void)shutdown_children(&wait_mask);
        (void)sigprocmask(SIG_SETMASK, &previous_mask, NULL);
        return EXIT_FAILURE;
    }

    /* Main event loop: all signal work is performed outside handlers. */
    for (;;) {
        pm_process_events();

        if (signal_manager_shutdown_requested())
            break;

        if (signal_manager_status_requested()) {
            print_status_to_console();
            signal_manager_clear_status_request();
        }

        /* SIGCHLD/SIGALRM and user control signals are unblocked atomically
         * while waiting; they are blocked again when sigsuspend returns. */
        if (sigsuspend(&wait_mask) == -1 && errno != EINTR) {
            perror("sigsuspend");
            exit_status = EXIT_FAILURE;
            break;
        }
    }

    printf("Watchdog shutdown requested.\n");
    if (shutdown_children(&wait_mask) == -1) {
        fprintf(stderr, "Not all child processes could be reaped.\n");
        exit_status = EXIT_FAILURE;
    }

    if (sigprocmask(SIG_SETMASK, &previous_mask, NULL) == -1) {
        perror("sigprocmask restore");
        exit_status = EXIT_FAILURE;
    }

    return exit_status;
}
