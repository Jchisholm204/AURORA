# AEL Spec Update — Worker Specification

Working document for two parallel workers implementing the updated AEL
specification (`docs/Common Lib/AURORA External Logger - AEL.md`). This file
freezes the contract. **Signatures are frozen**: if you spot a contract
problem, report it — do not edit signatures or the other worker's paths.

## Stack

- Language: C11 (GNU extensions allowed, as the codebase uses)
- Implementation: C, compiled into the shared `common` static library
  (`libaroc.a`, target `aroc`)
- Tests: CppUTest C harness (`TEST_C` / `CHECK_C`) registered with CTest,
  following the `ctests/aoc` suite template
- Build: CMake >= 3.24, Unix Makefiles

## Repo root

`/home/jacob/.local/share/opencode/worktree/be6aa5/ael-spec-update`

## Ownership (strict)

| Worker | Owns | Never touches |
|---|---|---|
| function-implementer | `common/src/ael/**` | everything else |
| test-implementer | `ctests/ael/test_ael_*.c`, `ctests/ael/test_ael_*_reg.cpp` | everything else |
| main agent (orchestrator) | headers (frozen), `ctests/ael/CMakeLists.txt`, `ctests/CMakeLists.txt`, all callers (`lib/`, `server/`, `utilities/`, `tests/`) | — |

The public headers `common/include/ael/ael.h` and
`common/include/ael/ael_packet.h` are **frozen contract**. They are already
written and compile. Implement the `.c` side against them; do not edit them.

## Build environments

Both workers configure with this exact environment (MPI lives off-PATH on
this box):

```sh
export MPI_HOME=/usr/lib64/openmpi
export MPI_INCLUDE=/usr/include/openmpi-x86_64
```

### function-implementer

- Build dir: `/tmp/opencode/ael-build-impl` (never `build/`)
- Configure (BUILD_TESTING=OFF keeps the build to library targets; the
  callers in `lib/`, `server/`, `utilities/` are mid-migration by the main
  agent and MUST NOT be built or fixed by you):

```sh
cd /home/jacob/.local/share/opencode/worktree/be6aa5/ael-spec-update
cmake -DCMAKE_TOOLCHAIN_FILE=cmake/host-linux-gnu-toolchain.cmake \
  -B/tmp/opencode/ael-build-impl -DCMAKE_BUILD_TYPE=Debug \
  -DBUILD_TESTING=OFF -G "Unix Makefiles"
cmake --build /tmp/opencode/ael-build-impl --target aroc -j"$(nproc)"
```

- Your build is green when target `aroc` compiles cleanly. `common/CMakeLists.txt`
  globs `src/**/*.c`, so new/reorganized files under `common/src/ael/` need
  no CMake edits.

### test-implementer

- Build dir: `/tmp/opencode/ael-build-test` (never `build/`)
- Configure and build ONLY your suite targets:

```sh
cd /home/jacob/.local/share/opencode/worktree/be6aa5/ael-spec-update
cmake -DCMAKE_TOOLCHAIN_FILE=cmake/host-linux-gnu-toolchain.cmake \
  -B/tmp/opencode/ael-build-test -DCMAKE_BUILD_TYPE=Debug \
  -DBUILD_TESTING=ON -G "Unix Makefiles"
cmake --build /tmp/opencode/ael-build-test --target ael_test_message \
  ael_test_wire ael_test_validation -j"$(nproc)"
ctest --test-dir /tmp/opencode/ael-build-test -R '^ael\.' --output-on-failure
```

- **Parallel-work caveat**: the implementation worker is editing
  `common/src/ael/` concurrently. If your build fails inside
  `common/src/ael/**` (not your test files), that is expected mid-flight:
  verify your test TUs compile standalone instead
  (`gcc -std=gnu11 -fsyntax-only -Icommon/include <file>`) and report
  "authored, link pending reconciliation". Do NOT edit `common/**` to make
  your build pass. The main agent runs the full build+ctest afterwards.
- Test binaries link `AURORA::aroc` and `CppUTest::CppUTest`; the suite
  CMakeLists (`ctests/ael/CMakeLists.txt`, main-owned) already handles
  discovery and links. Surfaces are fixed: `message`, `wire`, `validation`
  (files `test_ael_message.c`, `test_ael_wire.c`, `test_ael_validation.c`
  plus matching `_reg.cpp` files).

## Frozen API (source of truth: the two headers)

Lifecycle:

```c
ael_hndl *ael_create_instance(eAEL_origin origin, uint64_t rank,
                              uint64_t group_id, uint64_t group_size,
                              uint16_t local_port, size_t max_recipients);
void ael_destroy_instance(ael_hndl **ppHndl);
eAEL_error ael_add_recipient(ael_hndl *pHndl, const aoc_connection_t *pConnection);
```

Message object (public `ael_message_t`; see header for layout):

```c
ael_message_t *ael_message_create(eAEL_origin origin, uint64_t rank,
                                  uint64_t group_id, const char *event_message);
eAEL_error ael_message_init(ael_message_t *pMsg, eAEL_origin origin,
                            uint64_t rank, uint64_t group_id,
                            const char *event_message);
eAEL_error ael_message_init_cli(ael_message_t *pMsg, eAEL_event event,
                                uint64_t group_size);
eAEL_error ael_message_init_failure(ael_message_t *pMsg, int64_t exit_code,
                                    const char *reason, int64_t group_size);
eAEL_error ael_message_init_checkpoint(ael_message_t *pMsg, eAEL_event event,
                                       int64_t version, size_t n_regions,
                                       const char *name);
eAEL_error ael_message_init_region(ael_message_t *pMsg, eAEL_event event,
                                   int64_t id, size_t size, const char *name);
eAEL_error ael_message_finalize(ael_message_t *pMsg);
```

Unpack (all output params except `pMsg` may be NULL):

```c
eAEL_error ael_message_unpack(ael_message_t *pMsg, eAEL_origin *origin,
                              eAEL_event *event_type, uint64_t *rank,
                              uint64_t *group_id);
const char *ael_message_unpack_string(ael_message_t *pMsg);
eAEL_error ael_message_unpack_cli(ael_message_t *pMsg, eAEL_event *event,
                                  uint64_t *group_size);
eAEL_error ael_message_unpack_failure(ael_message_t *pMsg, int64_t *exit_code,
                                      const char **reason,
                                      int64_t *group_size);
eAEL_error ael_message_unpack_checkpoint(ael_message_t *pMsg,
                                         eAEL_event *event, int64_t *version,
                                         size_t *n_regions,
                                         const char **name);
eAEL_error ael_message_unpack_region(ael_message_t *pMsg, eAEL_event *event,
                                     int64_t *id, size_t *size,
                                     const char **name);
```

Send:

```c
eAEL_error ael_send_message(ael_hndl *pHndl, ael_message_t *pMsg);
eAEL_error ael_send_connect(ael_hndl *pHndl, const char *event_message);
eAEL_error ael_send_disconnect(ael_hndl *pHndl, const char *event_message);
eAEL_error ael_send_failure(ael_hndl *pHndl, int64_t exit_code,
                            const char *reason, const char *event_message);
eAEL_error ael_send_checkpoint(ael_hndl *pHndl, eAEL_event id,
                               int64_t version, uint64_t n_regions,
                               const char *name, const char *event_message);
eAEL_error ael_send_region(ael_hndl *pHndl, eAEL_event id, int64_t region_id,
                           uint64_t size, const char *name,
                           const char *event_message);
```

Receive — check / wait / recv:

```c
eAEL_error ael_recv_size(ael_hndl *pHndl, size_t *pAvailable_msgs);
eAEL_error ael_recv_wait(ael_hndl *pHndl, int timeout_ms);
eAEL_error ael_recv_message(ael_hndl *pHndl, ael_message_t *pMsg);
```

## Wire-format invariants (must not change)

- One datagram = 128 bytes = `ael_packet_t` = the first 128 bytes of
  `ael_message_t` (identical field order; asserted via `_Static_assert` in
  both headers — keep them passing).
- `crc` at offset 28; CRC-32/ISO-HDLC over `[0, 28)` and `[32, 128)`.
- `payload` at offset 32 (`id_version` int64, `size` uint64, `name[16]`);
  `event_message` at offset 64 (`char[64]`).
- Event/origin enums are `uint16_t`-backed. Origin values: ARE=0, AUL=1,
  SMARTNIC=2, HOST=3, PMI=4, SKED=5, FAIL=6. **Wire compatibility**: `AUL`
  replaces `MPI` at value 1; the three new origins are appended.
- Recv validation order (existing behavior): datagram size == 128 → CRC →
  event < `eAEL_N_EVENT` → origin < `eAEL_N_ORIGIN` → decode.

## Behavioral contract (decisions frozen here)

### Message object

- `ael_message_create`: `calloc(1, sizeof(ael_message_t))`; NULL →
  `log_error("Bad Alloc??")` + return NULL. Then `ael_message_init`; if init
  fails, `free` and return NULL. Heap messages are freed by the caller with
  `free()`.
- `ael_message_init`: NULL `pMsg` → `eAEL_ERR_NULL | eAEL_ERR_FATAL`
  (log `"NULL Parameter"`). `origin >= eAEL_N_ORIGIN` →
  `eAEL_ERR_ORIGIN | eAEL_ERR_FATAL` (log). Otherwise: memset the message,
  fill rank/group_id/origin, `timestamp_ns` = CLOCK_REALTIME nanoseconds
  (same as current `_ael_packet_init`), `event_message` copied (strncpy-style,
  NUL-terminated, NULL → empty string). Event code and payload are NOT set
  here — the payload initializers set them.
- `ael_message_init_cli`: `event` must be `eAEL_EVENT_CLI_CONNECT` or
  `eAEL_EVENT_CLI_DISCONNECT`, else `eAEL_ERR_EVENT | eAEL_ERR_FATAL`.
  CONNECT: `payload.id_version = pMsg->group_id`, `payload.size = group_size`.
  DISCONNECT: payload zeroed (matches current wire bytes). `group_size` is
  NOT range-checked (handles with `group_size == 0`, e.g. the remote engine,
  must keep working exactly as before).
- `ael_message_init_failure`: sets `event = eAEL_EVENT_CLI_FAILURE`;
  `payload.id_version = exit_code`, `payload.size = (uint64_t) group_size`,
  `payload.name = reason` (NUL-terminated, NULL → empty).
- `ael_message_init_checkpoint`: `event` must be one of the four
  checkpoint/restore codes, else `eAEL_ERR_EVENT | eAEL_ERR_FATAL`;
  `payload.id_version = version`, `payload.size = n_regions`,
  `payload.name = name`.
- `ael_message_init_region`: `event` must be `eAEL_EVENT_REGION_ADD` or
  `eAEL_EVENT_REGION_REMOVE`, else `eAEL_ERR_EVENT | eAEL_ERR_FATAL`;
  `payload.id_version = id`, `payload.size = size`, `payload.name = name`.
- All payload initializers: NULL `pMsg` → `eAEL_ERR_NULL | eAEL_ERR_FATAL`.
- `ael_message_finalize`: NULL → `eAEL_ERR_NULL | eAEL_ERR_FATAL`. Validate
  `event < eAEL_N_EVENT` (else `eAEL_ERR_EVENT | eAEL_ERR_FATAL`) and
  `origin < eAEL_N_ORIGIN` (else `eAEL_ERR_ORIGIN | eAEL_ERR_FATAL`).
  Compute the wire CRC over the message's first 128 bytes (same ranges as
  `_ael_packet_crc`) and store in `pMsg->crc`. Idempotent — safe to call
  twice.

### Send

- `ael_send_message`: NULL handle or message → `eAEL_ERR_NULL | eAEL_ERR_FATAL`.
  Calls `ael_message_finalize` internally (idempotent), then transmits the
  first 128 bytes to every recipient with the existing per-peer `sendto`
  loop and error aggregation (keep current semantics: first failure wins as
  `eAEL_ERR_SEND` / `eAEL_ERR_SIZE`; no recipients →
  `eAEL_ERR_SEND | eAEL_ERR_FATAL`; closed socket →
  `eAEL_ERR_SOCKET | eAEL_ERR_FATAL`). Implementation may convert
  message → internal `ael_packet_t` (layouts are identical) and reuse the
  existing `_ael_send`; your choice, wire bytes must be unchanged.
- The five wrappers (`ael_send_connect/disconnect/failure/checkpoint/region`)
  keep their exact current signatures, validation (invalid event code →
  `eAEL_ERR_EVENT | eAEL_ERR_FATAL`), and wire output. Reimplement them as
  stack-level uses of the message API: `ael_message_init` + the matching
  `ael_message_init_*` + `ael_send_message`. Payload mapping must equal the
  old `_ael_packet_set_payload` calls exactly (see git history / current
  `ael_send.c` for the mapping).

### Recv

- `ael_recv_size`: NULL handle or NULL out-param → `eAEL_ERR_NULL |
  eAEL_ERR_FATAL`. `*pAvailable_msgs = 0` first. Closed socket →
  `eAEL_ERR_SOCKET | eAEL_ERR_FATAL`. Use `ioctl(fd, FIONREAD, &bytes)`;
  `bytes <= 0` → `eAEL_OK` with 0. `bytes > 0` → count = `bytes / 128`,
  clamped to minimum 1 (Linux reports only the head datagram — verified
  empirically; the clamp makes "≥1 pending, 0 when empty" true on Linux and
  exact on platforms that report the total). ioctl failure → `log_warn` +
  `eAEL_ERR_RECV` (transient, count stays 0).
- `ael_recv_wait`: NULL → `eAEL_ERR_NULL | eAEL_ERR_FATAL`; closed socket →
  `eAEL_ERR_SOCKET | eAEL_ERR_FATAL`. `poll` with the given timeout:
  timeout → `eAEL_ERR_TIMEOUT`; EINTR → `eAEL_ERR_INTR`; other poll error or
  POLLERR/POLLHUP/POLLNVAL → `eAEL_ERR_RECV | eAEL_ERR_FATAL`; POLLIN →
  `eAEL_OK`. (Same semantics as the current timeout path of
  `ael_recv_message`.)
- `ael_recv_message`: 2-arg. NULL → `eAEL_ERR_NULL | eAEL_ERR_FATAL`; closed
  socket → `eAEL_ERR_SOCKET | eAEL_ERR_FATAL`. Non-blocking poll (timeout 0):
  nothing pending → `eAEL_ERR_TIMEOUT`. Then `recvfrom` with `MSG_TRUNC`,
  validate (size → CRC → event → origin, in that order), and decode into
  `pMsg` only on success. Decode fills every public field including `crc`
  (copy from the wire), plus receive-only `from_ip` (host order) and
  `from_port`, and force-terminates `payload.name` and `event_message`.
  On any non-OK return `pMsg` is untouched (validate before writing).

### Unpack

- NULL `pMsg` → `eAEL_ERR_NULL | eAEL_ERR_FATAL` for all unpack functions
  except `ael_message_unpack_string`, which returns NULL.
- `ael_message_unpack`: copies origin/event/rank/group_id into the non-NULL
  out-params; returns `eAEL_OK`.
- `ael_message_unpack_string`: returns `pMsg->event_message`.
- Payload unpacks validate the event code first (wrong family →
  `eAEL_ERR_EVENT`, no FATAL bit — the caller used the wrong unpacker):
  - `unpack_cli`: event ∈ {CONNECT, DISCONNECT}; `*group_size = payload.size`.
  - `unpack_failure`: event == CLI_FAILURE; `*exit_code = payload.id_version`,
    `*reason = payload.name`, `*group_size = (int64_t) payload.size`.
  - `unpack_checkpoint`: event ∈ four ckpt/restore codes;
    `*version = payload.id_version`, `*n_regions = payload.size`,
    `*name = payload.name`.
  - `unpack_region`: event ∈ {REGION_ADD, REGION_REMOVE};
    `*id = payload.id_version`, `*size = payload.size`,
    `*name = payload.name`.
- Out-params are written only when non-NULL; returned strings point into the
  message (do not free).

### Recipients

- `ael_add_recipient(pHndl, pConnection)`: NULL handle or NULL connection →
  `eAEL_ERR_NULL | eAEL_ERR_FATAL`. Port 0 (via
  `aoc_connection_get_port`) → `eAEL_ERR_IP | eAEL_ERR_FATAL`. NULL/empty IP
  (via `aoc_connection_get_ip`) → `eAEL_ERR_IP | eAEL_ERR_FATAL`. Count
  limit → `eAEL_ERR_COUNT | eAEL_ERR_FATAL` (existing). Then
  `inet_pton` the IP exactly as today. The old `(ip, port)` string form is
  gone; nothing in the repo may call it afterwards (main agent handles
  callers).

### Error/logging style

Follow `docs/agent/error-handling.md`: check every fallible return, log every
error return with the project log library in the existing message style
(`"NULL Parameter"`, `"Bad Alloc??"`, ...), translate at boundaries, no
`abort()`/`exit()`, one failure label where cleanup is needed.

## Call definitions (expected behavior)

### 1. Loopback roundtrip — wrapper send, recv decode

```c
ael_hndl *rx = ael_create_instance(eAEL_ORIGIN_ARE, 0, 0, 0, 18334, 4);
ael_hndl *tx = ael_create_instance(eAEL_ORIGIN_AUL, 3, 7, 8, 0, 4);
const aoc_connection_t *conn = aoc_connection_create_ip("127.0.0.1", 18334);
ael_add_recipient(tx, conn);                       // eAEL_OK
ael_send_connect(tx, "hello");                     // eAEL_OK
ael_recv_wait(rx, 1000);                           // eAEL_OK
ael_message_t m;
ael_recv_message(rx, &m);                          // eAEL_OK
// m.event == eAEL_EVENT_CLI_CONNECT
// m.origin == eAEL_ORIGIN_AUL, m.rank == 3, m.group_id == 7
// m.payload.id_version == 7, m.payload.size == 8
// m.from_ip == INADDR_LOOPBACK (host order), m.from_port != 0
// strcmp(m.event_message, "hello") == 0
aoc_connection_destroy(&conn);
ael_destroy_instance(&tx); ael_destroy_instance(&rx);
```

### 2. Arbitrary message via the public API

```c
ael_message_t *m = ael_message_create(eAEL_ORIGIN_HOST, 0, 0, "boot"); // non-NULL
ael_message_init_region(m, eAEL_EVENT_REGION_ADD, 42, 4096, "heap");   // eAEL_OK
ael_send_message(tx, m);   // eAEL_OK — finalize happens inside send
free(m);
// receiver: ael_recv_message -> eAEL_OK
// ael_message_unpack_region(&m, &ev, &id, &size, &name) -> eAEL_OK
//   ev == eAEL_EVENT_REGION_ADD, id == 42, size == 4096, name == "heap"
// ael_message_unpack_string(&m) == "boot"
```

### 3. Error cases (all must hold)

| Call | Expected |
|---|---|
| `ael_add_recipient(NULL, conn)` | `eAEL_ERR_NULL \| eAEL_ERR_FATAL` |
| `ael_add_recipient(h, conn_with_port_0)` | `eAEL_ERR_IP \| eAEL_ERR_FATAL` |
| `ael_add_recipient(h, NULL)` | `eAEL_ERR_NULL \| eAEL_ERR_FATAL` |
| recipient count exhausted | `eAEL_ERR_COUNT \| eAEL_ERR_FATAL` |
| `ael_message_create(eAEL_ORIGIN_PMI + 100, ...)` (bad origin) | NULL |
| `ael_message_init(NULL, ...)` | `eAEL_ERR_NULL \| eAEL_ERR_FATAL` |
| `ael_message_init_cli(&m, eAEL_EVENT_REGION_ADD, 4)` | `eAEL_ERR_EVENT \| eAEL_ERR_FATAL` |
| `ael_message_finalize(&m)` with `m.event >= eAEL_N_EVENT` | `eAEL_ERR_EVENT \| eAEL_ERR_FATAL` |
| `ael_send_message(h_with_no_recipients, &m)` | `eAEL_ERR_SEND \| eAEL_ERR_FATAL` |
| `ael_recv_message(h, &m)` with nothing queued | `eAEL_ERR_TIMEOUT`, `m` untouched |
| `ael_recv_wait(h, 0)` with nothing queued | `eAEL_ERR_TIMEOUT` |
| `ael_recv_size(h, &n)` with nothing queued | `eAEL_OK`, `n == 0` |
| datagram with wrong size (e.g. 64 bytes) | recv → `eAEL_ERR_SIZE` |
| datagram with corrupted CRC | recv → `eAEL_ERR_CRC`, `pMsg` untouched |
| datagram with event code >= `eAEL_N_EVENT` | recv → `eAEL_ERR_EVENT` |
| datagram with origin code >= `eAEL_N_ORIGIN` | recv → `eAEL_ERR_ORIGIN` |
| `ael_message_unpack_failure` on a connect message | `eAEL_ERR_EVENT` |
| `ael_message_create` with bad origin | NULL (no leak) |

### 4. Wire compatibility

A message built by the new API and sent must produce byte-identical datagrams
to the old implementation for the same logical event (same field values,
same CRC algorithm). The existing hostile-datagram tests in `tests/ael/`
(main agent updates them) rely on the internal `_ael_packet_*` helpers — keep
those helpers working exactly as they are.

## Test surfaces for the test-implementer (design from the spec only)

Model: `ctests/aoc/` (body `.c` with `TEST_C`, hand-written `_reg.cpp` with
`TEST_C_WRAPPER` lines, `ael_test_common.h` if useful). Suite name `ael`;
CTest names come out as `ael.<surface>.<test>`. Use loopback ports 18334
(message), 18335 (wire), 18336 (validation) — never 8334 (used by
`tests/ael/`). Every test must destroy handles/connections it creates (ASan
gate). No sleeps longer than ~100 ms; prefer `ael_recv_wait(h, 200)`.

- **`message` surface** — public message API without sockets where possible:
  create/init field fills, all four payload initializers (field mapping per
  spec), finalize idempotence + CRC correctness (recompute over bytes and
  compare), heap create + `free`, NULL/bad-origin/bad-event error rows from
  table 3, unpack roundtrips for all four payload families (build a message,
  finalize, "send" is irrelevant — call unpack directly on the built
  message), unpack NULL out-params allowed, unpack wrong-family →
  `eAEL_ERR_EVENT`, `ael_message_unpack_string`.
- **`wire` surface** — real sockets, loopback: full check/wait/recv pattern
  (`recv_size` 0 → `recv_wait(200)` TIMEOUT → send → `recv_wait` OK →
  `recv_message` OK); roundtrip of every event family via both the wrappers
  and `ael_send_message` with `ael_message_create`; payload mapping visible
  on the receiver (connect carries group id/size; failure carries exit code
  and reason; checkpoint carries version/n_regions/name; region carries
  id/size/name); `from_ip`/`from_port` filled; multiple datagrams queued →
  `recv_size` ≥ 1 (Linux saturates at 1 — assert `>= 1` while pending and
  `== 0` when empty, drain via `recv_message` until `eAEL_ERR_TIMEOUT`);
  `recv_wait` with timeout 50 on empty socket returns `eAEL_ERR_TIMEOUT`
  after roughly that long (assert status, not timing precision);
  `ael_add_recipient` with a real `aoc_connection_create_ip("127.0.0.1",
  port)`.
- **`validation` surface** — hostile datagrams on loopback (reuse the
  approach of `tests/ael/test_ael_recv_bad.c`: build raw 128-byte packets
  with the internal `_ael_packet_*` helpers — define `AEL_INTERNAL` before
  including the headers, as that test does — then corrupt size/CRC/event/
  origin): each rejected with the exact error code, `pMsg` left untouched
  (pre-fill with a sentinel and verify), socket still usable afterwards
  (a valid datagram sent after a bad one still receives OK).

## Resolved ambiguities (from spec review — do not relitigate)

1. `ael_message_create`/`ael_message_init` signatures have no event
   parameter (the doc's "Requires: Packet Event ID" prose is stale); the
   event code is set by the payload initializers. Follow the signatures.
2. `ael_message_init_cli` does not enforce `group_size >= 1` — the remote
   engine sends connect with `group_size == 0` today and wire behavior must
   not change.
3. `ael_send_message` finalizes internally; `ael_message_finalize` is
   idempotent, so callers may also finalize explicitly.
4. DISCONNECT payload stays zeroed (old wire bytes).
5. `ael_recv_size` count is clamped to ≥1 while pending on Linux (FIONREAD
   reports only the head datagram — verified empirically on this kernel).
6. Heap messages are freed with plain `free()` (no destroy function in the
   spec; the struct is public).
7. `ael_recv_message` drops the old `timeout_ms` parameter; blocking
   behavior = `ael_recv_wait(negative)` + `ael_recv_message`.