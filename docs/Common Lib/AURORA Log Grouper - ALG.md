# ALG
Groups [[AURORA External Logger - AEL]] messages by group IDs for simplistic progress checking on a job group.
- Depends on [[AURORA External Logger - AEL]]
- Provides "group" based completion tracking and access mechanisms
## Initialization
- Sets up an ALG instance
- Requires:
	- Nothing, internal data structures are set and zeroed
- Returns:
	- An Initialized ALG counter

```c
alg_hndl *alg_create_instance(void);
```

## Deconstruction
- Can be called at any point to destroy an ALG instance object

```c
void alg_destroy_instance(alg_hndl **ppHndl);
```

## Group Completion Tracking
- Returns group completion events based off of received message counters
- Groups are indexed by id and origin
### Get Groups
- Returns:
	- The total number of individual groups currently tracked
	- `0` if the passed handle was `NULL`

```c
size_t alg_n_groups(alg_hndl *pHndl);
```
### Get Group Size
- Requires:
	- The ALG instance handle
	- The group origin to target (ARE, AUL, PMI, Host, SmartNIC, ...)
- Returns:
	- The number of ranks within a group
	- `0` if the passed handle was `NULL` or the group does not exist

```c
size_t alg_group_size(alg_hndl *pHndl,  eAEL_origin, uint64_t group_id);
```
### Get Group All Completion
- Checks if all members of a group have completed an event
- Internally uses [[#Get Group Completion]] to check if the number of completed ranks equals all ranks
- Requires:
	- The ALG instance handle
	- The group origin to target (ARE, AUL, PMI, Host, SmartNIC, ...)
	- The event type to check completion of
	- The expected [[AURORA External Logger - AEL#Initialize Event (Message) Payload|AEL Payload ID]] (region id, checkpoint version, ...) or a negative number for the latest recorded payload ID (assuming larger numbers are more recent)
- Returns:
	- True if all of the ranks within the group have completed the event
	- `0` if the passed handle was `NULL` or the group does not exist

```c
bool alg_completed_all(alg_hndl *pHndl,  eAEL_origin, uint64_t group_id, eAEL_event event_type, int64_t payload_id);
```
### Get Group Any Completion
- Checks if any members of a group have completed an event
- Internally uses [[#Get Group Completion]] to check if the number of completed ranks $\gt 0$
- Requires:
	- The ALG instance handle
	- The group origin to target (ARE, AUL, PMI, Host, SmartNIC, ...)
	- The event type to check completion of
	- The expected [[AURORA External Logger - AEL#Initialize Event (Message) Payload|AEL Payload ID]] (region id, checkpoint version, ...) or a negative number for the latest recorded payload ID (assuming larger numbers are more recent)
- Returns:
	- True if any of the ranks within the group have completed the event
	- `0` if the passed handle was `NULL` or the group does not exist

```c
bool alg_completed_any(alg_hndl *pHndl,  eAEL_origin, uint64_t group_id, eAEL_event event_type, int64_t payload_id);
```

### Get Group Completion
- Retrieves all ranks that have completed an event
- Requires:
	- The ALG instance handle
	- The group origin to target (ARE, AUL, PMI, Host, SmartNIC, ...)
	- The event type to check completion of
	- The expected [[AURORA External Logger - AEL#Initialize Event (Message) Payload|AEL Payload ID]] (region id, checkpoint version, ...) or a negative number for the latest recorded payload ID (assuming larger numbers are more recent)
- Returns:
	- The number of ranks within a group that have completed the event
	- `0` if the passed handle was `NULL` or the group does not exist

```c
size_t alg_completed(alg_hndl *pHndl,  eAEL_origin, uint64_t group_id, eAEL_event event_type, int64_t payload_id);
```

### Get Group Member
- Checks whether a specific member already completed a group event, using the same member identity the counters use (rank plus sending endpoint)
- Requires:
	- The ALG instance handle
	- The group origin to target (ARE, AUL, PMI, Host, SmartNIC, ...)
	- The event type to check completion of
	- The expected [[AURORA External Logger - AEL#Initialize Event (Message) Payload|AEL Payload ID]] (region id, checkpoint version, ...) or a negative number for the latest recorded payload ID (assuming larger numbers are more recent)
	- The member rank and its sending connection (`aoc_connection_t`)
- Returns:
	- True if the member is recorded for the event
	- False if the passed handle or member connection was `NULL`, the group does not exist, or the event has no members (a run reset clears the previous run's members)

```c
bool alg_has_member(alg_hndl *pHndl, eAEL_origin origin, uint64_t group_id, eAEL_event event_type, int64_t payload_id, uint64_t rank, const aoc_connection_t *pMember);
```

## Event Processing
- Processes [[AURORA External Logger - AEL]] events, updating internal group tracking counters
### Automatic Event Processing
- Automatically processes all pending [[AURORA External Logger - AEL]] messages, updating the internal counts based on received messages
- Does not return until all pending events have been processed
- Handles all event processing with [[#Event Message Processing]]
- Requires:
	- The AEL handle to process message events from
- Returns:
	- The number of packets that were processed
	- `-eAEL_error` upon an AEL error

```c
ssize_t alg_process_all(alg_hndl *pHndl,  ael_hndl *pAEL);
```
### Event Message Processing
- Processes a single event message 
- Requires:
	- The message received from the AEL
- Returns:
	- `eAEL_OK` on success
	- `eAEL_error` upon an AEL error

```c
eAEL_error alg_process_msg(alg_hndl *pHndl,  ael_message_t *pMessage);
```