
#include "signal_manager.h"
#include <stddef.h>

static volatile sig_atomic_t shutdown_requested = 0;
static volatile sig_atomic_t status_requested = 0;

static void handle_shutdown_signal(int signal_number)
{
    (void)signal_number;
    shutdown_requested = 1;
}

static void handle_status_signal(int signal_number)
{
    (void)signal_number;
    status_requested = 1;
}

int signal_manager_init(void)
{
    struct sigaction action = {0};

    shutdown_requested = 0;
    status_requested = 0;

    action.sa_flags = 0;

    if (sigemptyset(&action.sa_mask) == -1) {
        return -1;
    }

    action.sa_handler = handle_shutdown_signal;

    if (sigaction(SIGINT, &action, NULL) == -1) {
        return -1;
    }

    if (sigaction(SIGTERM, &action, NULL) == -1) {
        return -1;
    }

    action.sa_handler = handle_status_signal;

    if (sigaction(SIGUSR1, &action, NULL) == -1) {
        return -1;
    }

    return 0;
}

int signal_manager_shutdown_requested(void)
{
    return shutdown_requested;
}

int signal_manager_status_requested(void)
{
    return status_requested;
}

void signal_manager_clear_status_request(void)
{
    status_requested = 0;
}
