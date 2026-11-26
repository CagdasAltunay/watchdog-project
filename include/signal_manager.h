
#ifndef SIGNAL_MANAGER_H
#define SIGNAL_MANAGER_H

#include <signal.h>

/* Initialize signal handlers */
int signal_manager_init(void);

/* Check whether shutdown was requested */
int signal_manager_shutdown_requested(void);

/* Check whether status reporting was requested */
int signal_manager_status_requested(void);

/* Clear the status reporting request */
void signal_manager_clear_status_request(void);

#endif /* SIGNAL_MANAGER_H */
