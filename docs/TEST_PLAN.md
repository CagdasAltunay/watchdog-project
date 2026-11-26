
# Watchdog Project - Test Plan

## 1. Purpose

This document describes the test scenarios used to verify the Watchdog Process Monitoring and Management System.

The tests are based on Section 7 of the project assignment.

## 2. Test Scenarios

### Test 1: Normal Operation

- Start the watchdog application.
- Verify that at least two child processes are created.
- Check the PID information of the child processes.
- Verify that the processes are monitored.

Expected Result:
The watchdog starts and monitors at least two child processes.

Status: PASS

### Test 2: Normal Termination

- Start the watchdog application.
- Allow a worker to finish its execution normally.
- Check whether the watchdog detects its termination.

Expected Result:
The normal termination is detected and the worker is not restarted.

Status: PASS

### Test 3: Unexpected Termination

- Start the watchdog application.
- Identify a running worker PID.
- Terminate the worker using SIGKILL.
- Check whether the watchdog detects the unexpected termination.
- Verify that the worker is restarted.

Expected Result:
The watchdog detects the unexpected termination and activates the restart mechanism.

Status: PASS

### Test 4: Restart Limit

- Allow a worker to terminate unexpectedly repeatedly.
- Monitor the number of restart attempts.
- Verify that no more than three restart attempts are made.

Expected Result:
The worker is not restarted after the maximum restart limit is reached.

Status: PASS

### Test 5: Status Reporting

- Start the watchdog application.
- Send SIGUSR1 to the watchdog process.
- Inspect the log file.

Expected Result:
The PID and current state of each running child process are written to the log file.

Status: PASS

### Test 6: Graceful Shutdown

- Start the watchdog application.
- Test shutdown using Ctrl+C.
- Start the application again.
- Test shutdown using SIGTERM.
- Check whether all child processes terminate and are reaped.

Expected Result:
The watchdog performs a controlled shutdown and prevents child processes from remaining active.

Status: PASS

### Test 7: Log Verification

- Inspect the generated log file.
- Check process creation records.
- Check termination records.
- Check restart records.
- Check shutdown records.
- Verify timestamps.

Expected Result:
All significant events are recorded with appropriate timestamps.

Status: PASS

## 3. Test Results

All seven required test scenarios were executed successfully
after integrating the three project modules.

An additional SIGKILL shutdown timeout test was also
performed successfully.

The results above reflect the observed test executions.

### Additional Test: SIGKILL Shutdown Timeout

- Worker A was configured in stubborn mode.
- Watchdog received a shutdown request.
- Worker A ignored SIGTERM.
- Watchdog waited for the configured 5-second timeout.
- Watchdog sent SIGKILL to the remaining worker.
- The worker was successfully reaped.

Expected Result:
The unresponsive child process is terminated using SIGKILL after the shutdown timeout.

Status: PASS
