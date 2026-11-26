/*
 * worker.c - Test worker started by the watchdog via fork() + exec().
 *
 * Usage: ./worker <name> <mode> <seconds>
 *
 * Modes:
 *   normal   - works for <seconds> seconds, then exits with status 0
 *              (normal termination: the watchdog must NOT restart it)
 *   crash    - works for <seconds> seconds, then exits with status 1
 *              (unexpected termination: the watchdog restarts it, bounded)
 *   forever  - works until it receives SIGTERM (<seconds> is ignored)
 *   stubborn - ignores SIGTERM and works until SIGKILL; used to test the
 *              SIGKILL escalation of the graceful shutdown
 *
 * Signals:
 *   SIGINT  is ignored, so Ctrl+C in the terminal reaches only the watchdog,
 *           which then shuts the workers down in a controlled way.
 *   SIGTERM sets a flag; the worker prints a message, restores the default
 *           action and re-raises SIGTERM, so the watchdog sees through
 *           waitpid() that the worker was terminated by a signal.
 */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef enum {
    MODE_NORMAL,
    MODE_CRASH,
    MODE_FOREVER,
    MODE_STUBBORN
} worker_mode_t;

static volatile sig_atomic_t g_term_requested = 0;

static void on_sigterm(int sig)
{
    (void)sig;
    g_term_requested = 1; /* async-signal-safe: only set a flag */
}

static int parse_mode(const char *s, worker_mode_t *out)
{
    if (strcmp(s, "normal") == 0)   { *out = MODE_NORMAL;   return 0; }
    if (strcmp(s, "crash") == 0)    { *out = MODE_CRASH;    return 0; }
    if (strcmp(s, "forever") == 0)  { *out = MODE_FOREVER;  return 0; }
    if (strcmp(s, "stubborn") == 0) { *out = MODE_STUBBORN; return 0; }
    return -1;
}

static int parse_seconds(const char *s, long *out)
{
    char *end = NULL;
    long v;

    errno = 0;
    v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < 0)
        return -1;
    *out = v;
    return 0;
}

static int install_signals(worker_mode_t mode)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sigemptyset(&sa.sa_mask);

    /* Ctrl+C is handled by the watchdog only. */
    sa.sa_handler = SIG_IGN;
    if (sigaction(SIGINT, &sa, NULL) == -1)
        return -1;

    /* A stubborn worker ignores SIGTERM; the others catch it. */
    sa.sa_handler = (mode == MODE_STUBBORN) ? SIG_IGN : on_sigterm;
    if (sigaction(SIGTERM, &sa, NULL) == -1)
        return -1;

    return 0;
}

/* Sleeps for about one second; returns early if a signal interrupts it. */
static void tick(void)
{
    struct timespec ts = { 1, 0 };
    nanosleep(&ts, NULL);
}

int main(int argc, char *argv[])
{
    worker_mode_t mode;
    long seconds;
    long elapsed = 0;
    const char *name;

    if (argc != 4 || parse_mode(argv[2], &mode) == -1 ||
        parse_seconds(argv[3], &seconds) == -1) {
        fprintf(stderr,
                "usage: %s <name> <normal|crash|forever|stubborn> <seconds>\n",
                argv[0]);
        return EXIT_FAILURE;
    }
    name = argv[1];

    if (install_signals(mode) == -1) {
        perror("worker: sigaction");
        return EXIT_FAILURE;
    }

    printf("[%s pid=%ld] started (mode=%s, seconds=%ld)\n",
           name, (long)getpid(), argv[2], seconds);
    fflush(stdout);

    while (!g_term_requested) {
        if ((mode == MODE_NORMAL || mode == MODE_CRASH) && elapsed >= seconds)
            break;
        tick();
        elapsed++;
    }

    if (g_term_requested) {
        printf("[%s pid=%ld] received SIGTERM, terminating\n",
               name, (long)getpid());
        fflush(stdout);
        /* Die by the signal itself so the parent's waitpid() reports it. */
        signal(SIGTERM, SIG_DFL);
        raise(SIGTERM);
        return EXIT_FAILURE; /* not reached */
    }

    if (mode == MODE_CRASH) {
        printf("[%s pid=%ld] simulating a failure, exit status 1\n",
               name, (long)getpid());
        fflush(stdout);
        return EXIT_FAILURE;
    }

    printf("[%s pid=%ld] finished normally, exit status 0\n",
           name, (long)getpid());
    fflush(stdout);
    return EXIT_SUCCESS;
}
