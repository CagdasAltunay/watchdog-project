
#ifndef LOGGER_H
#define LOGGER_H

int logger_init(const char *filename);

void log_event(const char *format, ...);

void logger_close(void);

#endif
