
#include "logger.h"

#include <stdio.h>
#include <unistd.h>

int main(void)
{
    if (logger_init("test_watchdog.log") != 0) {
        perror("Logger initialization failed");
        return 1;
    }

    log_event("LOGGER TEST started. PID: %ld", (long)getpid());

    log_event("Testing formatted logging: number=%d, name=%s",
              42, "worker-A");

    logger_close();

    printf("Logger test completed successfully.\n");

    return 0;
}
