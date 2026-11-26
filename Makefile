
CC = gcc

CFLAGS = -Wall -Wextra -std=c11 -D_POSIX_C_SOURCE=200809L -Iinclude

WATCHDOG = watchdog
WORKER = worker

WATCHDOG_SOURCES = src/main.c \
                   src/signal_manager.c \
                   src/process_manager.c \
                   src/logger.c

WATCHDOG_OBJECTS = $(WATCHDOG_SOURCES:.c=.o)

all: $(WATCHDOG) $(WORKER)

$(WATCHDOG): $(WATCHDOG_OBJECTS)
	$(CC) $(CFLAGS) -o $@ $^

$(WORKER): workers/worker.c
	$(CC) $(CFLAGS) -o $@ $<

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(WATCHDOG) $(WORKER) $(WATCHDOG_OBJECTS)

.PHONY: all clean
