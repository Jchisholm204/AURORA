# Failure Injection Wrappers
Wraps common failure tools inside targeted injectors.
- Depends on the [[AURORA External Logger - AEL]], [[Research/Checkpoint Restart/AURORA V0.2.0/Common Lib/Common Lib|Common Lib]]
- Depends on the [[AURORA Log Grouper - ALG]], [[Research/Checkpoint Restart/AURORA V0.2.0/Common Lib/Common Lib|Common Lib]]
- Failure Injection Utilities:
	- `sysrq`
	- [mce-inject](https://github.com/andikleen/mce-inject)
- All injection wrappers share the following common code:
	- Command line input parsing
	- Blocking Wait for AEL signal with:
		- event reception 
		- group tracking
		- failure message notifications

## Launch
- All failure injection scripts use the same launch pattern
- Optional:
	- The AEL listen port to use (default `8821`)
	- Default: Crash after all ranks complete the event. With `--instant`; after the first rank completes the event
	- Timeout to wait for the event before exiting without executing a failure defaults to infinity (-1)
	- The AEL event polling interval (defaults 100ms)
	- The AEL target ip:port to broadcast failure events to; repeat the flag for multiple targets (defaults to none)
- Requires:
	- The PID of the program to inject faults into (or launch it with the program launcher below, which starts the program itself)
	- The AEL origin group to watch for events (AUL, ARE)
	- The numeric group id of the watched group, used for the ALG completion check (--group)
	- The AEL event type to crash on (checkpoint start/end, region add/remove)
	- The AEL event payload id to crash on (checkpoint version, region id)

```sh
./build/utilities/fiw/crash_this_node_${TOOL} --port=${PORT} --origin={ORIGIN} --event=${EVENT} --id=${PYLD_ID} --group=${GROUP_ID} --instant --crashpid=${APP_PID} --timeout=-1 --poll=100 --ael="${AEL_IP}:${AEL_PORT}"
```

The launcher variant runs the program itself, mpirun style: fiw options first, then `--`, then the program and its arguments. The program is held until the watched event fires; it is launched only then and runs normally, and the wrapper exits with the program's exit status. It takes no `--crashpid`:

```sh
./build/utilities/fiw/crash_this_node --port=${PORT} --origin={ORIGIN} --event=${EVENT} --id=${PYLD_ID} --group=${GROUP_ID} --instant --timeout=-1 --poll=100 --ael="${AEL_IP}:${AEL_PORT}" -- ${PROGRAM} ${PROGRAM_ARGS}
```
## Failure Wrapper Types
### Program Launcher
- mpirun style: takes fiw options, then `--`, then the program to run and its arguments
- Holds the program until the configured event arrives, then launches it as a child process; the program runs normally and the wrapper exits with its exit status, so `--crashpid` is not needed
- The event cannot come from the launched program itself (it starts after the event); watch a group with an already-running workload or peer
- If the event never arrives, nothing is launched and the wrapper exits without launching
- heatdis sends its events to `127.0.0.1:8334` (hard-coded in the test app), so watching a heatdis workload needs `--port=8334`; the wrapper's default port 8821 receives nothing from it
- Run with `crash_this_node`
### Nofail
- Executes nothing, simply prints "Code should fail NOW!"
- Used to test the fault injection timing and failure wrappers
### Stop Signal
- Interrupts the program with `sigstop`
- Run with `crash_this_node_sigstop`
### SYS-RQ Trigger
- Linux Kernel utility for testing kernel faults by injecting a kernel level segmentation fault
- Executes: `echo c > /proc/sysrq-trigger` (from root)
- Run with `crash_this_node_sysrq`
### HW Poison Inject
- Linux Kernel utility for testing kernel faults through PFN level memory failures
	- Picks a random virtual address within the targeted program's stack
	- Converts the virtual stack address into a PFN
	- Writes the PFN into `/sys/kernel/debug/hwpoison/corrupt-pfn`
- Run with `crash_this_node_hwpoison`
### MCE
- Injects a Fatal machine check error into the Linux kernel, triggering crash routines
- Run with `crash_this_node_mce_fatalpanic`
- Executes the following example from the [MCE Test Repository](https://github.com/andikleen/mce-test/blob/master/cases/coverage/soft-inj/panic/data/fatal)
```
# WARNING
# this will panic your machine!
# don't try casually
CPU 0 BANK 4
MCGSTATUS MCIP
STATUS FATAL S
RIP 12343434
MISC 11
```

## Failure Wrapper Common
- Depends on the [[AURORA External Logger - AEL]], [[Research/Checkpoint Restart/AURORA V0.2.0/Common Lib/Common Lib|Common Lib]]
- Depends on the [[AURORA Log Grouper - ALG]], [[Research/Checkpoint Restart/AURORA V0.2.0/Common Lib/Common Lib|Common Lib]]
- Provides common abstractions for the failure injection scripts
### Parse Command Line
- Parses universal command line options for all failure injection scripts
- Prints the launch arguments on failure
- Missing arguments are substituted with defaults where applicable
- Returns:
	- Read only configuration structure
	- Free with [[#Free Command Line Arguments]]
	- Returns `NULL` if required arguments could not be found
	
```c
fiw_config_t *fiw_config_create(int *argc, char**argv);
```
### Free Command Line Arguments
- Free's parsed command line arguments
```c
void fiw_config_destroy(fiw_config_t **ppConfig);
```

### Wait for Injection
- Universal function for all injection wrappers that cleans up its own state data
- Uses supplied configuration to wait for the specified event
- Internal Logic:
	1. Creates an AEL
	2. Sends AEL connection message from with the FAIL origin
	3. Polls on the [[AURORA Log Grouper - ALG#Event Processing]] to receive message updates
	4. Returns once the configured event conditions have been met
- If returning within the timeout:
	- Sends failure message to the configured AEL
	- Returns true
- If returning because the event was not received during the timeout:
	- Sends a disconnection message to the configured AEL
	- Returns false
```c
bool fiw_injection_wait(fiw_config_t *pConfig);
```

### Check Conditions
- Universal function for all injection wrappers that cleans up its own state data
- Checks if the program was run with root permissions and can crash the node
- Warns that the program will crash the system
- Requires:
	- A Boolean flag if it should ignore `sudo` checking (for user level fault injection)
- Returns:
	- True if the conditions are met, false with print logs for why the condition check failed
```c
bool fiw_check_conditions(bool requires_sudo);
```