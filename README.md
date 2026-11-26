
# POSIX Signal-Based Process Monitoring and Management System

## 1. Project Description

This project implements a process supervision system in C using POSIX system calls.

The main program, called watchdog, creates and monitors child processes. It detects process termination, performs bounded automatic restarts, handles user signals, and records important events in a log file.

## 2. Requirements

- Linux operating system
- GCC compiler
- GNU Make
- POSIX-compliant system calls

## 3. Project Structure

```text
watchdog-project/
├── Makefile
├── README.md
├── include/
├── src/
├── workers/
├── tests/
└── docs/
```

## 4. Compilation

To compile the project, run:

```bash
make
```

The compilation process must produce an executable named watchdog.

## 5. Execution

Start the application using:

```bash
./watchdog
```

## 6. Signal Usage

The application supports the following signals:

- SIGUSR1: Requests a status report.
- SIGINT: Initiates graceful shutdown (Ctrl+C).
- SIGTERM: Initiates graceful shutdown.

Example:

```bash
kill -SIGUSR1 <WATCHDOG_PID>
kill -SIGTERM <WATCHDOG_PID>
```

## 7. Logging

Important process events are recorded in a log file with timestamps.

These events include process creation, termination, restart, status reporting, and application shutdown.

## 8. Testing

The project is verified using the test scenarios specified in the project assignment.

Test scenarios and their results will be documented in the tests directory.

## 9. Group Responsibilities

- Student 1: Signal Management and Main Program
- Student 2: Child Process Management
- Student 3: Logging and Test Infrastructure
