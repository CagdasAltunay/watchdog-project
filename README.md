
# POSIX Signal-Based Process Monitoring and Management System

## 1. Project Description

This project implements a process supervision system in the C programming language using POSIX system calls.

The main application, called watchdog, creates and monitors child processes. It detects process termination, distinguishes normal and unexpected exits, performs bounded automatic restarts, handles user signals, and records significant events in a timestamped log file.

The system consists of one watchdog process and three supervised worker processes.

## 2. Features

- Child process creation using fork() and exec().
- Child process monitoring using SIGCHLD and waitpid().
- Detection of normal and unexpected process termination.
- Automatic restart of unexpectedly terminated workers, limited to three attempts.
- Periodic process health checks using SIGALRM and setitimer().
- Status reporting triggered by SIGUSR1.
- Graceful shutdown using SIGINT and SIGTERM.
- SIGKILL escalation when a child does not terminate within the shutdown timeout.
- Timestamped event logging.
- Automated test scenarios.

## 3. Requirements

The following tools and environment are required:

- Linux operating system
- GCC compiler
- GNU Make
- Bash shell
- POSIX-compliant system interfaces

## 4. Project Structure

```text
watchdog-project/
├── Makefile
├── README.md
├── include/
│   ├── logger.h
│   ├── process_manager.h
│   └── signal_manager.h
├── src/
│   ├── logger.c
│   ├── main.c
│   ├── process_manager.c
│   └── signal_manager.c
├── workers/
│   └── worker.c
├── tests/
│   ├── test_logger.c
│   └── test_scenarios.sh
└── docs/
    ├── TEST_PLAN.md
    └── sample_watchdog.log
```

## 5. Compilation

Open a terminal in the project directory and run:

```bash
make
```

The Makefile compiles the project and produces two executables:

- watchdog: Main process supervision application.
- worker: Child process executable.

To remove generated executables and object files:

```bash
make clean
```

## 6. Execution

Start the watchdog application:

```bash
./watchdog
```

The application starts and monitors its configured child processes.

Worker information, including process IDs and execution modes, is displayed in the terminal.

The watchdog remains active until a shutdown signal is received.

## 7. Signal Usage

The application supports the following signals:

| Signal | Description |
|---|---|
| SIGUSR1 | Requests a status report of running child processes. |
| SIGINT | Initiates graceful shutdown (Ctrl+C). |
| SIGTERM | Initiates graceful shutdown. |
| SIGCHLD | Notifies the watchdog about child process termination. |
| SIGALRM | Triggers periodic process monitoring. |

Example commands:

```bash
# Request a status report
kill -SIGUSR1 <WATCHDOG_PID>

# Request graceful shutdown
kill -SIGTERM <WATCHDOG_PID>
```

Pressing Ctrl+C in the watchdog terminal also initiates graceful shutdown.

## 8. Logging

Significant process events are recorded in:

```text
watchdog.log
```

Each log record contains a timestamp.

Recorded events include:

- Watchdog initialization
- Child process creation
- Normal process termination
- Unexpected process termination
- Automatic restart attempts
- Restart limit reached
- Process status reports
- Shutdown operations
- Forced child termination

An example execution log is provided in:

```text
docs/sample_watchdog.log
```

## 9. Testing

The project includes automated and manual test scenarios.

### Automated Tests

First compile the project:

```bash
make
```

Run the automated test script:

```bash
./tests/test_scenarios.sh
```

The automated test script checks:

- Normal operation
- Normal process termination
- Unexpected process termination
- Automatic restart mechanism
- Restart limit
- SIGUSR1 status reporting
- Log events and timestamps
- Graceful shutdown using SIGTERM
- Graceful shutdown using SIGINT

### Test Documentation

The test scenarios and their execution results are documented in:

```text
docs/TEST_PLAN.md
```

An additional manual test verifies SIGKILL escalation when a worker ignores SIGTERM.

## 10. Group Responsibilities

The project is developed by a group of three students.

| Student | Responsibility |
|---|---|
| Student 1 | Signal Management and Main Program |
| Student 2 | Child Process Management |
| Student 3 | Logging and Test Infrastructure |

Each student is responsible for their assigned module and commits their own contributions under their GitHub account.

## 11. Repository

Public GitHub repository:

https://github.com/CagdasAltunay/watchdog-project
