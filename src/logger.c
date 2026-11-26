
#define _POSIX_C_SOURCE 200809L

#include "logger.h"

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

static FILE *log_file = NULL;

int logger_init(const char *filename)
{
    if (filename == NULL || filename[0] == '\0')
        return -1;

    if (log_file != NULL)
        return -1;

    log_file = fopen(filename, "a");

    if (log_file == NULL)
        return -1;

    return 0;
}

void log_event(const char *format, ...)
{
    time_t current_time;
    struct tm time_info;
    char timestamp[32];

    va_list args;

    if (log_file == NULL || format == NULL)
        return;

    current_time = time(NULL);

    if (current_time != (time_t)-1 &&
        localtime_r(&current_time, &time_info) != NULL &&
        strftime(timestamp, sizeof(timestamp),
                 "%Y-%m-%d %H:%M:%S", &time_info) != 0) {
        fprintf(log_file, "[%s] ", timestamp);
    } else {
        fprintf(log_file, "[unknown-time] ");
    }

    va_start(args, format);
    vfprintf(log_file, format, args);
    va_end(args);

    fputc('\n', log_file);

    fflush(log_file);
}

void logger_close(void)
{
    if (log_file != NULL) {
        fclose(log_file);
        log_file = NULL;
    }
}
