# AOC
The AURORA Operating Configuration structure defines all high-level client-server configuration for a client connection.
- In previous versions, the AOC was a subset of options in the [AURORA Client Configuration](Research/Checkpoint%20Restart/AURORA%20V0.2.0/AURORA%20User%20Library/AURORA%20Client%20Configuration.md). As of version 0.2.0, the AOC handles all configuration options.
- The AOC can be initialized as a static object, or from loading a TOML configuration.
- Must be allocated as a single block. Use its internal allocation function
	- Can be sent over the network without being packed
	- Use `size_t aoc_size(const opconf_t*)` to get the size of the block

## Configuration Options
*Crossed out options are unimplemented, or still in beta.*
- **Client Rank**: The MPI rank of the client (or 0 for non-MPI programs)
- **Group ID**: A Unique ID that can be used to separate multiple jobs using the same server, defaults to 0
- **Group Size**: The number of ranks within the group. Must be minimum of `1`.
- **Persistent Checkpoint Path**: The path to store persistent checkpoints and metadata in.
- **Checkpoint Checksum**: True/False, embeds checksum data into checkpoint metadata files. *(Planned — not yet implemented in code.)*
- ~~**Persistent Skip**: Set to `0` to save all checkpoints to persistent storage. Higher numbers indicate the number of checkpoints to skip after each persistent flush. Can increase speed and reduce network load at the cost of resiliency. `-1` disables flushes to the PFS, relying entirely on checkpoint-after-failure.~~
- **Watchdog**: Server liveliness checks for clients. Can be omitted for default values.
  - **Interval**: The interval (in seconds) between watchdog checks
  - **Retries**: Number of retries before declaring a client dead
- **Remote Engine**: Connection details of the AURORA Remote Engine (checkpoint back end). Can be omitted for automatic searching of back ends.
	- **Auto Launch**: Attempts to launch the ARE on the backend (Will attempt launch on BlueField if no hostname or IP is supplied).
	- **Auto Discovery**: Automatically discover and connect to the ARE (checkpoint server). Will prioritize connecting to the node's BF if available.
	- **Hostname:** Allows launch/connection to a node via its hostname
	- **IP:** Allows launch/connection to a node via its IPv4 address
	- **Port**: The [[Research/Checkpoint Restart/AURORA V0.2.0/Common Lib/AURORA Discovery Service - ADS#Exchange Service Publication|ADS Exchange Port]]
- **External Loggers**: Configurations for UDP-based external logging clients consisting of an IPv4 address and port.
- **Default Strategies**: Specifies the default strategies AURORA should apply.
	- **Checkpointing**: Defaults to `FULL`, can also be `INCREMENTAL`.
	- **Memory**: Defaults to `ALL`, ~~can also be set to `POOL` to reduce memory usage. ~~
	- **Restore**: Defaults to `LOCAL` for vastly improved performance, can also be set to `REMOTE`.
- **Logging**: Specifies the logging level, and output files.
### TOML Configuration
Most of the configuration options can be specified using the following TOML file format. This allows programs to change the AURORA configuration without recompilation.

```toml
# Persistent checkpointing and fault tolerance
[checkpointing]
persistent_path = "/tmp/checkpoints" # Path for persistent checkpoints and metadata
checksum = false                        # Embed checksum data in checkpoint files (planned key; loader ignores it for now)
persistent_skip = 0                             # 0 = save all; >0 = skip N flushes after each persistent flush; -1 = disable runtime PFS flushes

# AURORA Remote Engine connection (omit or leave empty to auto-discover back ends)
[remote_engine]
auto_launch = false # Attempt to automatically launch the ARE binary
auto_discovery = true # Automatically find, and attempt a connection to the ARE
# Required for auto launch
hostname = "node001bf" # Hostname of specific Remote Engine to use or;
# ip = "127.0.0.1"  # IP of a specific ARE to use.
port = 3032 # Example port shown, does not match < v0.1.0 configuration
watchdog_interval = 10 # Seconds between server liveliness checks on clients
watchdog_retries = 2 # Number of retries performed by the watchdog before declaring a failure

# List of UDP external loggers (IPv4 address and port pairs)
[[external_logger]]
ip = "127.0.0.1"
port = 5140

[[external_logger]]
ip = "192.168.1.50"
port = 5140

[[external_logger]]
hostname = "login01"
port = 3392

# Default AURORA strategies
[strategies]
checkpointing = "FULL"   # "FULL" or "INCREMENTAL"
memory = "ALL"           # Defaults to "ALL"
restore = "LOCAL"        # "LOCAL" or "REMOTE"

# Logging configuration
[logging]
print_level = "WARN"
file_level = "DEBUG"
log_directory = "/tmp"
```

## Initialization
- AOC must be a contiguous block of memory
- Always use one of the AOC initialization functions
- The AOC pointer is guaranteed to return the AOC memory block head.
- The AOC must not be "partially" created. All required data must be known at initialization.
### Initialization from TOML
- Loads a configuration from a TOML configuration file
- Requires:
	- Path of the TOML File
	- The Client's MPI Rank (0 if not using multiple ranks)
	- The Client's Group ID (typically SLURM Job ID, any number works)
	- The Client's Group Size (typically MPI job size or 1)
- Returns: 
	- A configuration struct handle, filled with default values + the persistent path argument 
	- (only free returned memory using [#Deconstruction](#Deconstruction))

```c
aoc_hndl * const aoc_load_instance(char *toml_path, uint64_t rank, uint64_t group_id, uint64_t group_size);
```
### Initialization in Code
- Configuration-in-code option for initializing an AOC object
- Requires:
	- The Client's MPI Rank (0 if not using multiple ranks)
	- The Client's Group ID (typically SLURM Job ID, any number works)
	- The Client's Group Size (typically MPI job size or 1)
	- Watchdog interval (in seconds) (0 disables)
	- Watchdog retries
	- Checkpoint Persistent Path
	- Checkpoint Checksum (embeds checksums into checkpoint metadata) *(planned — not yet implemented)*
- Optional
	- Use Auto Launch to launch the ARE? (Boolean)
	- Use Auto Discovery to connect to the ARE? (Boolean)
	- ARE IP or Hostname (auto discovery set to true if omitted)
	- Log File Path
	- Print Logging Level
	- File Logging Level
	- External Logger IP:Port pairs
	- Default Checkpoint Strategy
	- Default Memory Strategy
	- Default Restore Strategy
- Returns:
	- A configuration struct handle, filled with default values + the persistent path argument 
	- (only free returned memory using [#Deconstruction](#Deconstruction))

```c
aoc_hndl *const aoc_create_instance(
	uint64_t rank, uint64_t group_id, uint64_t group_size,
	 char *persistent_path, 
	 int watchdog_interval, int watchdog_retries
	 bool auto_are_launch, bool auto_are_discover,
	 aoc_connection_t opt_remote_engine_connection,
	 char *log_file_path, bool use_checkpoint_ec, // use_checkpoint_ec: planned, not yet implemented
	 eAOC_log_level print, eAOC_log_level file,
	 aoc_connection_t *log_clients, size_t n_log_clients,
	 eAOC_ckptstrat default_checkpoint_strategy,
	 eAOC_memstrat default_memory_strategy,
	 eAOC_restorestrat default_restore_strategy
);
```

### Get Initialized Size
- Returns the size of an initialized AOC instance
- Can be used for copying the instance or sending it over the network
```c
size_t aoc_instance_size(aoc_hndl *pHndl);
```
## Deconstruction
- Used to free an AOC instance structure
- The AOC contains no external references.

```c
void aoc_destory_instance(aoc_hndl **ppConfig);
```

## Standard Interface
### Get Rank
- Returns the MPI rank of the client (or 0 for non-MPI programs)

```c
uint64_t aoc_get_rank(const aoc_hndl *pConfig);
```

### Get Group ID
- Returns the group ID for this job instance

```c
uint64_t aoc_get_group_id(const aoc_hndl *pConfig);
```

### Get Group Size
- Returns the number of ranks within the group (minimum 1)

```c
uint64_t aoc_get_group_size(const aoc_hndl *pConfig);
```

### Get Persistent Path
- Returns the path to store persistent checkpoints and metadata

```c
const char * aoc_get_persistent_path(const aoc_hndl *pConfig);
```

### Get Watchdog Interval and Retries
#### Watchdog Interval
- Returns the interval (in seconds) for server liveliness checks on clients

```c
int aoc_get_watchdog_interval(const aoc_hndl *pConfig);
```

#### Watchdog Retries
- Returns the number of retries before declaring a client dead

```c
int aoc_get_watchdog_retries(const aoc_hndl *pConfig);
```

### Get ARE Launch/Connection Information
#### Get Auto Launch
- Get the configuration parameter set for auto launching the ARE
- Setting this to true attempts to launch the ARE if it is not already running on the target node.

```c
bool aoc_get_auto_launch(const aoc_hndl *pConfig);
```

#### Get Auto Discovery
- Configuration parameter to use the supplied ARE details or attempt to auto discover the ARE server.

```c
bool aoc_get_auto_discovery(const aoc_hndl *pConfig);
```

#### Get ARE Information
- Requires:
	- An Initialized AOC Handle
- Returns:
	- Read only pointer (DO NOT FREE) to connection information
	- IP, Hostname (if found or supplied), ADS Port
	- May resolve to `NULL` if auto discovery is enabled

```c
const aoc_connection_t *aoc_get_are(const aoc_hndl *pConfig);
```

### Get Logging Clients
- Can be used to retrieve the list of logging clients
- Requires:
	- An Initialized AOC Handle
- Returns:
	- Read only pointer (DO NOT FREE) to a list connection information
	- IP, Hostname (if found or supplied), ADS Port
	- May resolve to `NULL` if auto discovery is enabled
```c
const aoc_connection_t *aoc_get_logging_clients(const aoc_hndl *pConfig);
```
- Use the size function to return the size of the list:
```c
size_t aoc_get_logging_clients_size(const aoc_hndl *pConfig);
```

### Get Strategies
#### Checkpoint Strategy
- Used to get the client's preferred checkpoint strategy.
- Incremental employs the incremental checkpoint engine to only save modified data
- Full saves complete regions during every checkpoint
- Raises `eAOC_WARN_DEFAULT` when returning the default option
- Returns:
	- The default strategy set in the configuration; or
	- the compiled default strategy when `eAOC_CKPTSTRAT_NULL` was set.

```c
eAOC_error aoc_get_checkpoint_strategy(const aoc_hndl *pConfig, 
                                         eAOC_ckptstrat *out_strategy);
```

#### Memory Strategy
- Used to get the default memory strategy (ALL or POOL)
- Pooling uses RDMA based memory pools for incremental checkpoints.
- One-for-one mapping reduces lookup overhead, at the cost of memory usage
- Raises `eAOC_WARN_DEFAULT` when returning the default option
- Returns:
	- The default strategy set in the configuration; or
	- the compiled default strategy when `eAOC_CKPTSTRAT_NULL` was set.
```c
eAOC_error aoc_get_memory_strategy(const aoc_hndl *pConfig, 
                                    eAOC_memstrat *out_strategy);
```
#### Restore Strategy
- Used to get the default restore strategy (LOCAL or REMOTE)
- Remote offloads the restore process to the ARE. Tends to be slower than local except when using bad filesystems and beefy backends.
- Local performs the restore process inside the programs current context.
- Raises `eAOC_WARN_DEFAULT` when returning the default option
- Returns:
	- The default strategy set in the configuration; or
	- the compiled default strategy when `eAOC_CKPTSTRAT_NULL` was set.
```c
eAOC_error aoc_get_restore_strategy(const aoc_hndl *pConfig, 
                                     eAOC_restorestrat *out_strategy);
```

### Get Logging Information
#### Get Logging Level
- Returns the console logging level
```c
eAOC_error aoc_get_print_level(const aoc_hndl *pConfig, 
                                eAOC_log_level *out_level);
```
#### Get File Logging Level
- Returns the file logging level
```c
eAOC_error aoc_get_file_level(const aoc_hndl *pConfig, 
                               eAOC_log_level *out_level);
```
#### Get Logging File Directory
- Returns the path to the log output file (NULL if not configured)
```c
eAOC_error aoc_get_log_file_dir(const aoc_hndl *pConfig, 
                                  char **out_dir);
```

## AOC Connection
- Used to encapsulate the configuration details behind a "connection"
- IP <-> Host name conversion is performed with system lookup to `/etc/hosts`
- Each connection object contains:
	- Hostname (optional)
	- IPv4 Address (required)
	- Port
### Create Connection Object
- Connection objects must be contiguous in memory
- Always use one of the initialization functions
- The pointer is guaranteed to return the memory block head.
- Connection objects must not be "partially" created. The IPv4 address must be known at creation.
#### Create Connection from Hostname
- Attempts to lookup the IPv4 address in `/etc/hosts`
- Returns:
	- A configured connection object; or
	- `NULL` on IPv4 lookup failure, or `malloc` failure
```c
const aoc_connection_t *aoc_connection_create_hostname(char *hostname, uint16_t port);
```
#### Create Connection From IPv4 Address
- Creates a connection object from an IPv4 Address
- Attempts to lookup the node's hostname in `/etc/hosts` (will not fail if unfound)
- Returns:
	- A configured instance on success
	- `NULL` on `malloc` failure
```c
const aoc_connection_t *aoc_connection_create_ip(char *ip, uint16_t port);
```

### Destroy Connection Object
- Free's a connection object pointer
```c
void aoc_connection_destroy(const aoc_connection_t **ppConnection);
```

### Data Retrieval Functions
#### IPV4
- Returns the IPV4 Address of the connection object, or `NULL` if unset/not found.
- Does not return a new pointer. Freed by destroying the connection.
```c
const char *aoc_connection_get_ip(const aoc_connection_t *pConnection);
```

#### Hostname
- Returns the hostname of the connection object, or `NULL` if unset/not found.
- Does not return a new pointer. Freed by destroying the connection.

```c
const char *aoc_connection_get_hostname(const aoc_connection_t *pConnection);
```

#### Port
- Always returns the port assigned to the connection object.
- The port may be 0, signifying the use of no port or a default port. Context is dependent on higher level usage.

```c
uint16_t aoc_connection_get_port(const aoc_connection_t *pConnection);
```
