
# AEL
The AURORA External Logger broadcasts "events" over UDP to any number of receivers.
- Connection-less, state-less UDP-based logging. 
- Broadcasts CLI connection events, failure events, checkpoint/restart start/end events, and region add/remove events
- Event messages are tagged with the event "origin" (sending process) to differentiate multiple loggers transmitting to a single receiver
- Events are fixed size datagrams without ACK, retry, or ordering guarantees
- Call structure between [[AURORA User Library]]/[[AURORA Remote Engine]] is mostly identical, both act as transmitters
- Depends on:
	- [[Research/Checkpoint Restart/AURORA V0.2.0/Common Lib/AURORA Operating Configuration - AOC|AURORA Operating Configuration - AOC]] `aoc_connection_t`

## Initialization
- Creates an AEL instance, should be one per [[AURORA User Library]]
- Must [[#Adding Recipients]] before attempting to send messages
- Requires:
	- Message Origin Type (program type of caller)
	- Rank Identifier (typically MPI rank, server ID, or 0)
	- Group Identifier
	- Group Size (typically number of MPI ranks, or 0 to disregard)
	- Local UDP port to use for send/recv (0 selects random port for send only implementations)
	- Maximum number of configurable recipients (to send to)
- Returns:
	- An AEL instance, destroy with [[#Deconstruction]]

```c
ael_hndl *ael_create_instance(eAEL_origin origin, uint64_t rank,
                        uint64_t group_id, uint64_t group_size,
                        uint16_t local_port,
                        size_t max_recipients);
```

## Deconstruction
- Can be called at any point to destroy an AEL instance
```c
void ael_destroy_instance(ael_hndl **ppHndl);
```

## Adding Recipients
- Logging message recipients cannot be removed, only added during runtime
- Duplicates are not checked, existence of server/connection to is not checked
- Requires:
	- AEL handle to add the recipient to
	- IP of the recipient (from [[Research/Checkpoint Restart/AURORA V0.2.0/Common Lib/AURORA Operating Configuration - AOC#AOC Connection|AOC Connection]])
	- UDP port used by the recipient to receive messages (from [[Research/Checkpoint Restart/AURORA V0.2.0/Common Lib/AURORA Operating Configuration - AOC#AOC Connection|AOC Connection]])
- Returns:
	- `eAEL_OK` or error upon hitting the recipient count limit

```c
eAEL_error ael_add_recipient(ael_hndl *pHndl, const aoc_connection_t *pConnection);
```

## AEL Events
- Message type used externally, Packet type used internally
- All "events" contain:
	- Origin Details
		- Rank
		- Group ID
		- Origin Type
		- Origin IP
		- Origin Port
	- Event Details
		- Timestamp
		- Event Type
		- Message String
	- Event Payload, dependent on message type
		- Object ID (region ID, checkpoint version, ...)
		- Object Size (region size, checkpoint size, ...)
		- Object name (fixed length)
- Event Types:
	- Client - Connect, Failure, Disconnect
	- Checkpoint - Start, End
	- Restore - Start, End
	- Region - Add, Remove
- Event Origins:
	- [[AURORA Remote Engine]] (ARE)
	- [[AURORA User Library]] (AUL)
	- SmartNIC - For events originating directly from the SmartNIC
	- Host - For events originating directly from the Host
	- PMI - For events originating from the Power Management Interface
	- SKED - For events originating from the Scheduler or runtime orchestrator
	- FAIL - For events originating from a failure injection node
### Create Event (Message) Object
- Create's a message object (with no payload)
- Allocates heap memory, then calls [[#Initialize Event (Message) Object]]
- Finalize packet creation with [[#Finalize Event (Message) Object]] before sending
- Requires:
	- Packet Event ID
	- Packet Origin Type
	- Origin ID
	- Origin Group ID

```c
ael_message_t* ael_message_create(eAEL_origin origin, uint64_t rank,  uint64_t group_id, const char *event_message);
```
#### Initialize Event (Message) Object
- Fills out event message origin details
- Requires:
	- The Message Object's memory (stack or heap allocated)
	- Packet Origin Type
	- Origin ID
	- Origin Group ID

```c
eAEL_error ael_message_init(ael_message_t* pMsg, eAEL_origin origin, uint64_t rank,  uint64_t group_id, const char *event_message);
```
#### Initialize Event (Message) Payload
- Fills out event message payload details
- Function selection is dependent on the payload type
- All functions organize data into a generalized "pack event" function
##### Initialize CLI Event (Message) Payload
- Supports connection and disconnection event types
- Both events carry the message's group ID (version field) and the group size (size field)
- Requires:
	- The Message Object's memory (stack or heap allocated)
	- The event type: `eAEL_EVENT_CLI_CONNECT` or `eAEL_EVENT_CLI_DISCONNECT`
	- The Group Size (must be at least 1)

```c
eAEL_error ael_message_init_cli(ael_message_t* pMsg, eAEL_event event, uint64_t group_size);
```
##### Initialize Failure Event (Message) Payload
- Always sends failure type events
- Requires:
	- The Message Object's memory (stack or heap allocated)
	- The failure exit code
	- The failure reason (short string describing the failure)
	- The number of ranks within the failing group (current group)

```c
eAEL_error ael_message_init_failure(ael_message_t* pMsg, int64_t exit_code, const char *reason, int64_t group_size);
```
##### Initialize Checkpoint Event (Message) Payload
- Requires:
	- The Message Object's memory (stack or heap allocated)
	- The payload identifier - Checkpoint Version
	- The payload size - Number of Regions in the checkpoint
	- The payload name - Checkpoint Name

```c
eAEL_error ael_message_init_checkpoint(ael_message_t* pMsg, eAEL_event event, int64_t version, size_t n_regions, const char *name);
```
##### Initialize Region Event (Message) Payload
- Requires:
	- The Message Object's memory (stack or heap allocated)
	- The payload identifier - Region ID
	- The payload size - Region Size
	- The payload name - Region Name

```c
eAEL_error ael_message_init_region(ael_message_t* pMsg, eAEL_event event, int64_t id, size_t size, const char *name);
```
#### Finalize Event (Message) Object
- Computes and adds CRC information to the message packet
- Requires:
	- The Message Object's memory (stack or heap allocated)
- Returns:
	- CRC application and verification failure
	- Will fail if the packet is not correctly formed

```c
eAEL_error ael_message_finalize(ael_message_t* pMsg);
```

### Unpack Event (Message)
#### Unpack Event (Message) Header
- Unpacks event message origin details
- Any return parameter can be passed as NULL to avoid attempting to return it
- Requires:
	- The Message Object's memory (stack or heap allocated)
- Returns:
	- Packet Origin Type
	- Packet Metadata Event Type
	- Origin ID
	- Origin Group ID
	- Send Timestamp (nanoseconds since the Unix epoch)
	- `eAEL_error` unpack status

```c
eAEL_error ael_message_unpack(ael_message_t* pMsg, eAEL_origin *origin, eAEL_event *event_type, uint64_t *rank,  uint64_t *group_id, uint64_t *pTimestamp);
```
#### Unpack Event (Message) Message
- Unpacks the event message "message string"
- Requires:
	- The Message Object's memory (stack or heap allocated)
- Returns:
	- A read only pointer to the event string (do not free)
	- `NULL` if the message was `NULL`

```c
const char *ael_message_unpack_string(ael_message_t* pMsg);
```
#### Unpack Event (Message) Origin
- Unpacks the datagram source of a received message (only set by the receive path)
- An unset or loopback source yields a "localhost" connection
- The connection is heap allocated; release it with [[Research/Checkpoint Restart/AURORA V0.2.0/Common Lib/AURORA Operating Configuration - AOC#Deconstruction|aoc_connection_destroy]]
- Requires:
	- The Message Object's memory (stack or heap allocated)
	- Pointer storage for the connection (stack or heap allocated); set to `NULL` on any failure
- Returns:
	- `ppConnection`: [[Research/Checkpoint Restart/AURORA V0.2.0/Common Lib/AURORA Operating Configuration - AOC|AOC]] Connection details of the transmitting AEL
	- `eAEL_error` unpack status

```c
eAEL_error ael_message_unpack_origin(ael_message_t* pMsg, const aoc_connection_t **ppConnection);
```
#### Unpack CLI Event (Message) Payload
- Supports connection and disconnection event types
- Any return parameter can be passed as NULL to avoid attempting to return it
- Requires:
	- The Message Object's memory (stack or heap allocated)
- Returns:
	- The event type: `eAEL_EVENT_CLI_CONNECT` or `eAEL_EVENT_CLI_DISCONNECT`
	- The Group Size (must be at least 1)

```c
eAEL_error ael_message_unpack_cli(ael_message_t* pMsg, eAEL_event *event, uint64_t *group_size);
```
##### Unpack Failure Event (Message) Payload
- Only use for failure type events
- Any return parameter can be passed as NULL to avoid attempting to return it
- Requires:
	- The Message Object's memory (stack or heap allocated)
- Returns:
	- The failure exit code
	- The failure reason (short string describing the failure) - do not free
	- The number of ranks within the failing group (current group)

```c
eAEL_error ael_message_unpack_failure(ael_message_t* pMsg, int64_t *exit_code, const char **reason, int64_t *group_size);
```
##### Unpack Checkpoint Event (Message) Payload
- Requires:
	- The Message Object's memory (stack or heap allocated)
- Returns:
	- The payload identifier - Checkpoint Version
	- The payload size - Number of Regions in the checkpoint
	- The payload name - Checkpoint Name - do not free

```c
eAEL_error ael_message_unpack_checkpoint(ael_message_t* pMsg, eAEL_event *event, int64_t *version, size_t *n_regions, const char **name);
```
##### Unpack Region Event (Message) Payload
- Requires:
	- The Message Object's memory (stack or heap allocated)
- Returns:
	- The payload identifier - Region ID
	- The payload size - Region Size
	- The payload name - Region Name - do not free

```c
eAEL_error ael_message_unpack_region(ael_message_t* pMsg, eAEL_event *event, int64_t *id, size_t *size, const char **name);
```
## Sending Events
- Sent events are transmitted to all configured AEL recipients
- Arbitrary messages can be sent using [[#Initialize Event (Message) Object]] or by using the message specific send function, which operates entirely within the stack
- Sent messages contain identifying information from the AEL (configured during [[#Initialization]])
### Sending Arbitrary Events
- Sends a caller built message object to all configured recipients
- The message is finalized (CRC applied) before transmission
- Requires:
	- AEL handle
	- Message object (stack or heap allocated), built with [[#Create Event (Message) Object]] and a payload initializer
- Returns:
	- `eAEL_OK` or error upon transmission failure
```c
eAEL_error ael_send_message(ael_hndl *pHndl, ael_message_t *pMsg);
```
### Sending Client/Connection Events
- Supports connect and disconnect event types
- The payload carries the group ID and group size from the [[#Initialization]]
- Requires:
	- AEL handle
	- Optional message string copied into the packet
- Returns:
	- `eAEL_OK` or error upon transmission failure
```c
eAEL_error ael_send_connect(ael_hndl *pHndl, const char *event_message);
```
```c
eAEL_error ael_send_disconnect(ael_hndl *pHndl, const char *event_message);
```
### Sending Failure Events
- Always sends the failure event type
- Requires:
	- AEL handle
	- The failure exit code
	- The failure reason (short string describing the failure)
	- Optional message string copied into the packet
- Returns:
	- `eAEL_OK` or error upon transmission failure
```c
eAEL_error ael_send_failure(ael_hndl *pHndl, int64_t exit_code, const char *reason, const char *event_message);
```
### Sending Checkpoint Events
- Supports checkpoint and restore start/end event types
- Requires:
	- AEL handle
	- The event type: one of `eAEL_EVENT_CHECKPOINT_START`, `eAEL_EVENT_CHECKPOINT_END`, `eAEL_EVENT_RESTORE_START`, or `eAEL_EVENT_RESTORE_END`
	- The payload identifier - Checkpoint Version
	- The payload size - Number of Regions in the checkpoint
	- The payload name - Checkpoint Name
	- Optional message string copied into the packet
- Returns:
	- `eAEL_OK` or error upon transmission failure
```c
eAEL_error ael_send_checkpoint(ael_hndl *pHndl, eAEL_event id, int64_t version, uint64_t n_regions, const char *name, const char *event_message);
```
### Sending Region Events
- Supports region add and remove event types
- Requires:
	- AEL handle
	- The event type: `eAEL_EVENT_REGION_ADD` or `eAEL_EVENT_REGION_REMOVE`
	- The payload identifier - Region ID
	- The payload size - Region Size
	- The payload name - Region Name
	- Optional message string copied into the packet
- Returns:
	- `eAEL_OK` or error upon transmission failure
```c
eAEL_error ael_send_region(ael_hndl *pHndl, eAEL_event id, int64_t region_id, uint64_t size, const char *name, const char *event_message);
```


## Receiving Events
- Nonblocking call checks for the number of messages with [[#Checking for Messages]], then "receives" them
- Blocking behavior is `ael_wait_message` with a negative timeout followed by `ael_recv_message`

### Checking for Messages
- Non blocking check for pending datagrams
- Requires:
	- AEL handle
- Returns:
	- `eAEL_OK` unless the passed handle was null or the socket crashed
    - `pAvailable_msgs` the number of pending messages, calculated from the size of the os's UDP recv buffer
```c
eAEL_error ael_recv_size(ael_hndl *pHndl, size_t *pAvailable_msgs);
```
### Waiting for Messages
- Blocks until a datagram arrives, the timeout expires, or a socket error occurs
- Requires:
	- AEL handle
	- Timeout in milliseconds: negative blocks indefinitely, zero returns immediately, positive waits up to the given time
- Returns:
	- `eAEL_OK` when a datagram is pending, `eAEL_ERR_TIMEOUT` when the timeout expires first, or an error upon failure
```c
eAEL_error ael_recv_wait(ael_hndl *pHndl, int timeout_ms);
```
### Receiving Messages
- Receives and decodes one pending message, validating datagram size, CRC, and event code
- `pMsg` is only written when `eAEL_OK` is returned; on any other return it is left untouched
- Requires:
	- AEL handle
	- Message storage (stack or heap allocated)
- Returns:
	- `eAEL_OK`, `eAEL_ERR_TIMEOUT` if no datagram is pending, or an error upon failure
```c
eAEL_error ael_recv_message(ael_hndl *pHndl, ael_message_t *pMsg);
```
