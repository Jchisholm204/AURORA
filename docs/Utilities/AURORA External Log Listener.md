# AEL Listener
A utility to collect and aggregate AURORA logs in real time using the [[AURORA External Logger - AEL]]
- Depends on the [[AURORA External Logger - AEL]]
- Depends on the [[AURORA Log Grouper - ALG]]
### Launch
- `PORT` Port to recv message on
- `LEVEL` The print logging level {none, group-light, group-all, light, all} (does not affect csv)
- `CSV_LOCATION` Path to write out (default appends) a CSV containing all recved messages. 
```zsh
ael_listener ${PORT} ${LEVEL} ${CSV_LOCATION}
```

### Logging Levels
#### None
The listener only logs internal events, no client messages.

#### Group (Light and All)
Group level events are logged. Individual ranks are tracked, but not logged to stdout. `group-light` only logs connection and disconnection events. `group-all` logs all events at a group level. Group level events are logged on the first and last event of the group. 

#### Light
Logs the connection, disconnection, and failure events for all ranks. Does not log checkpoints. Includes `group-all` logging.

#### All
Logs all events for all ranks, including `group-all`.


### CSV Format
| Column | Type | Description | Example |
|--------|------|-------------|---------|
| origin | string (ARE, MPI, SmartNIC, or Host) | Origin/source identifier from the origin struct | `ARE` |
| event_id | string (from eael_event enum) | Event code: cli_connect, checkpoint_end, region_add, etc. | `region_add` |
| gid | integer | Group ID for categorization | `5` |
| timestamp | string (ISO 8601) | UTC timestamp when the event occurred | `2026-11-04T15:30:45.123Z` |
| id_version | integer | Identifier/version from payload (int64_t) | `1001` |
| size | integer | Payload size in bytes from payload (uint64_t) | `256` |
| name | string | Name/label from payload (up to 16 chars) | `checkpoint_data_v1` |
| from_ip | string (IP) | Source IP address as dotted-decimal | `192.168.1.100` |
| from_port | integer | Source port number | `54321` |
| event_message | string | The actual log/event message content (up to 64 chars) | `Region manager started successfully` |



#### Example CSV
| origin | event_id | gid | timestamp | id_version | size | name | from_ip | from_port | event_message |
|--------|----------|------|-----------|------------|------|------|---------|-----------|---------------|
| ARE | region_add | 5 | 2026-11-04T15:30:45.123Z | 1001 | 256 | checkpoint_data_v1 | 192.168.1.100 | 54321 | Region manager started successfully |
| MPI | checkpoint_end | 3 | 2026-11-04T15:30:46.456Z | 1002 | 512 | region_update_sync | 10.0.0.50 | 8080 | ARM added new region boundary |
| SmartNIC | region_remove | 7 | 2026-11-04T15:30:47.789Z | 1003 | 128 | event_trigger_notify | 172.16.0.25 | 443 | Checkpoint completed successfully |
| Host | cli_connect | 1 | 2026-11-04T15:30:48.012Z | 1004 | 384 | fault_detection_log | 192.168.2.200 | 9090 | Network timeout detected in aci layer |
| ARE | checkpoint_start | 2 | 2026-11-04T15:30:49.345Z | 1005 | 64 | status_health_check | 10.1.1.75 | 3306 | Instance manager health check passed |

*Note*: Exact strings sent by the ARE and AUL may not match exactly what is above. The CSV program can not care and just writes it out directly anyways. 