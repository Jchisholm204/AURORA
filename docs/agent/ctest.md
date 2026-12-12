# CTest Correctness Pipeline

Agent-facing guide: how the correctness tests are wired into CMake, and the
rules every new test must follow. For building, see
[`building.md`](./building.md).

## Layout

| Path | Contents |
|---|---|
| `ctests/` | Correctness suites registered with CTest (currently `afv/`); `cpputest_main.cpp` + `cpputest_discover.cmake` are shared by all suites |
| `tests/` | Runtime and benchmark suites (heatdis, block_test, ael, ...) — compiled with `BUILD_TESTING`, not run by CTest |
| `cmake/testing.cmake` | Central CTest configuration: `AURORA_CTEST_DIR`, the scratch root |
| `scripts/` | Cluster/runtime test drivers (zsh) — heavy benchmarks live here, not in CTest |

## How the wiring works

Root `CMakeLists.txt`, inside `if(BUILD_TESTING)`:

1. `include(cmake/testing.cmake)` — defines `AURORA_CTEST_DIR` (cache `PATH`,
   default `/tmp/aurora-ctest`; override per machine with
   `-DAURORA_CTEST_DIR=...`)
2. `enable_testing()` — makes CTest generate its test files in the build tree
3. `add_subdirectory(tests)` and `add_subdirectory(ctests)`

Correctness suites are proper CMake subprojects: `ctests/CMakeLists.txt` does
`add_subdirectory(<suite>)`, and each suite's own `CMakeLists.txt` declares its
binaries and registers them with `add_test()`. (`tests/` still uses the older
`include(<suite>/build.cmake)` pattern; don't copy it into `ctests/`.)

Running the correctness pipeline:

```zsh
ctest --test-dir <build-dir> --output-on-failure   # everything
ctest --test-dir <build-dir> -L afv                # one suite (label)
```

## Rules for writing tests

**All future test additions must use proper CTest integration.** A suite that
is only compiled but never registered with `add_test()` is not a correctness
test.

1. **Register every correctness binary with `add_test()`** in its suite's
   `CMakeLists.txt`, added via `add_subdirectory()` from `ctests/CMakeLists.txt`.
2. **Correctness suites live in `ctests/`**; runtime/benchmark suites stay in
   `tests/`. If a test verifies code behavior and can run on a single node,
   it belongs in `ctests/`.
3. **Scratch data goes under `${AURORA_CTEST_DIR}/<suite>` only** — never in
   the source or build trees. If the library requires its test directory to
   exist up front (AFV fails fatally on a missing directory and never creates
   it), the suite's CMake creates it at build time (AFV: the discovery helper
   pre-creates each test's dir) and hands it to the test via `ENVIRONMENT`.
4. **Every test sets `LABELS <suite>` and `TIMEOUT`** (60 s is a fine
   default), and exits 0 on pass / non-zero on failure. No `assert`-only
   success paths in release builds — verify with real checks and return codes.
5. **Tests are hermetic**: each gets its own scratch subdirectory, pre-created
   at build time when the library requires the directory to exist (AFV: by
   the discovery helper). Re-runs must be safe — either the test overwrites
   its state in place (idempotent) or resets the scratch dir in the test
   command. Independent tests must not share scratch state.
6. **Ordering is explicit**: use `DEPENDS` when one test consumes another's
   output (a later test reading files an earlier test wrote).
7. **Peer-based tests** (server/client, UDP) get a small wrapper script that
   starts the peer, runs the client, kills the peer, and propagates the exit
   code. Add `RUN_SERIAL` to any test that binds a fixed port.
8. **Keep CTest tests fast** — seconds, not minutes. Sweeps, multi-node runs,
   and anything needing a cluster or RDMA belong in `scripts/`, not CTest.

## CppUTest pattern (correctness suites)

Correctness suites use CppUTest (submodule `ctests/cpputest` — after a fresh
clone run `git submodule update --init --recursive` first, or configuring
with `-DBUILD_TESTING=ON` fails on the missing CppUTest sources), which
works for the current C code and future C++ code (e.g. `aul`). The pin is
master commit `42feb87` (2026-11-03), not the newest tag `v4.0`
(2020-05-27): v4.0 declares a `cmake_minimum_required` below 3.5, which
CMake 4 refuses to configure, and it is 819 commits older than the pin the
suite was verified against. The suite layout:

```
ctests/
  cpputest_main.cpp          shared C++ entry point (CommandLineTestRunner)
  cpputest_discover.cmake    shared discovery helper: binary -ll listing -> CTest include file
  afv/
    CMakeLists.txt           binaries + POST_BUILD discovery wiring (template for new suites)
    afv_test_common.h        shared helpers (scratch dir, memory patterns, file names)
    test_afv_<surface>.c     pure-C test bodies (TEST_C / CHECK_C)
    test_afv_<surface>_reg.cpp C++ registration TU for that surface
```

`ctests/cpputest/` itself is the framework submodule — not a suite, and not
subject to the suite rules above.

Non-obvious mechanics — all learned the hard way, don't re-derive them:

1. **`TEST_C` in a `.c` file only defines a wrapper function.** The actual
   registration happens in a C++ TU via `TEST_C_WRAPPER(group, name)`
   (and `TEST_GROUP_C_WRAPPER` / `..._SETUP_WRAPPER` /
   `..._TEARDOWN_WRAPPER` for groups with C-side setup/teardown). Without
   the `_reg.cpp` file the binary links but its test registry is empty.
   `TestHarness_c.h` does not pull in `TestHarness.h` — include both.
2. **Define `CPPUTEST_USE_MALLOC_MACROS` on every test target.** CppUTest
   force-includes its malloc-interception macros (PUBLIC compile option) into
   anything linking it, but `aroc` is built plain. An intercepted `free()` of
   an aroc-allocated pointer fails the test ("Deallocating non-allocated
   memory") *and* skips the free. The define opts the test TUs out so test
   and library share one allocator.
3. **One CTest test per CppUTest test**: each is registered as
   `add_test(... COMMAND test_bin -st "<group>.<name>")` with exact-match
   filter, `LABELS "<suite>;<surface>"`, `TIMEOUT 60`, per-test scratch via
   `ENVIRONMENT "AURORA_TEST_SCRATCH=..."` (the registration lines are
   generated by the discovery helper in mechanic 4, not hand-written).
   `afv_test_scratch()` fails loudly if `AURORA_TEST_SCRATCH` is unset, so a
   manual binary run must set it or go through ctest.
4. **Discovery is build-time, from the binary** (the standard
   discover-tests pattern, like `gtest_discover_tests`): a POST_BUILD step
   runs `afv_test_<surface> -ll`, and the shared `ctests/cpputest_discover.cmake`
   writes the
   listing out as one `add_test()` per test into a CTest include file that
   the directory's `TEST_INCLUDE_FILES` property makes ctest read. The
   binary is the single source of truth — no list can drift, and adding or
   renaming tests takes effect on the next build alone, no reconfigure. The
   surfaces are the `test_afv_*.c` files: adding a body (plus its
   `_reg.cpp`) is all it takes. Two verified gotchas: include files are
   parsed old-style (`add_test(name cmd args)` — `NAME`/`COMMAND` keywords
   would produce a test literally named "NAME"), and script mode needs the
   `-D` flags before `-P`. **Known gap, accepted**: a `TEST_C` body whose
   `TEST_C_WRAPPER` is missing from the `_reg.cpp` is not in the binary, so
   it is silently not registered — review body and reg file together.
   `ctest -N` lists everything registered (after the first build).
5. CppUTest leak detection only tracks allocations made in test TUs (the
   interception is compile-time); it never fails pure-C binaries. The real
   memory gate is the ASan/LSan build mode below, which force-disables
   CppUTest's detector (the two conflict) — see "Sanitizers (optional)".

## Red tests (AFV bug ledger)

`ctests/afv/` currently carries six RED tests — registered exactly like the
green ones (no exclusion labels, same `add_test()` mechanics) — that fail
until the corresponding AFV bug is fixed. Each one's comment block names the
bug, the mechanism, and the expected contract, so a failing run *is* the bug
report. When an AFV fix lands, the matching red test turning green is its
acceptance check; do not delete or skip red tests to make CI pass.

### Known untested bug: untrusted `metadata_size`

`afv_read_metadata` (`common/src/afv/afv.c`) mallocs the size claimed by the
file itself — `metadata_size`, the first 8 bytes of the `.afvmeta` file, via
`afv_metadata_ptr_size` — then `afv_metadata_ptr_init` builds the region
pointers from the file's untrusted `n_regions`, both *before*
`afv_metadata_verify` runs. The verify size check (`afv_metadata.c`) is too
late: a shrunken claimed size already produced an out-of-bounds read inside
the library.

There is deliberately no red test: in a plain build the bug is
nondeterministic. Zeroing the size makes `malloc(0)` land on heap slack, the
fread of 0 bytes "succeeds", verification then fails, and the caller gets a
clean `NULL` (verified — the repro below prints "Metadata Key Verification
Failure" and "Metadata Size Verification Failure", then NULL). Under ASan it
is a deterministic `heap-buffer-overflow` (READ of size 8 past the 0-byte
allocation), so the red test would be flaky-green in normal CI runs and only
meaningful under sanitizers.

Exact repro (mirrors `persist.corrupt_metadata`, corrupting bytes 0..7
instead of 8..15): write valid 2-region metadata with an
`afv_create_instance(0, 0, 1, dir, false)` handle, then

```c
uint64_t zero = 0;                       /* corrupt the claimed size */
(void) fseek(f, 0, SEEK_SET);
(void) fwrite(&zero, 1, sizeof(zero), f); /* f opened "r+" on the file */
const afv_metadata_t *bad = afv_read_metadata(h, 1, "sz"); /* OOB here */
```

Build it with `clang -fsanitize=address -g -O0` against
`common/src/afv/afv.c`, `common/src/afv/afv_metadata.c`, and
`common/log.c/src/log.c` (`-Icommon/include -Icommon/log.c/src`); clang
bundles its ASan runtime, while the system gcc needs the separate `libasan`
package (see Sanitizers section). Plain build: clean NULL. ASan build:
heap-buffer-overflow. Fix direction: validate `metadata_size` against
`afv_metadata_size(n_regions)` before the malloc and `ptr_init`, not after.

## Coverage (optional)

`-DAURORA_COVERAGE=ON` (root `CMakeLists.txt`) appends `--coverage` (and
`-O0`, so gcov attributes lines honestly — normal builds keep `-O2`) to
`GENERIC_COMPILE_OPTIONS`, the list every first-party target consumes
(`aroc`, `aul`, `aurora_remote_engine`, `ael_listener`), so no per-target
flags are needed. It also appends `--coverage` to the global exe/shared
linker flags so every binary linking the instrumented code resolves
`__gcov_*`. The report is the `coverage` build target, which needs
[gcovr](https://gcovr.org) (`pip install gcovr`; if absent, CMake warns at
configure time and the target is not added):

```zsh
ctest --test-dir <build-dir> -L afv           # once, from a fresh dir: writes .gcda
cmake --build <build-dir> --target coverage   # aggregate-only: gcovr, no rerun
```

The target is aggregate-only — it reads the `.gcda` a prior test run left
behind and never reruns tests, so a CI job runs `ctest` once and then
aggregates. The red ledger tests fail by design but exit normally, so their
coverage still counts. Counters merge across runs within one build dir, so
measure from a fresh dir (or wiped `.gcda`). The report is filtered to
first-party sources (`common/src`, `lib/src`, `server/src`): vendored
`common/log.c` (instrumented inside `aroc`), cpputest, and test TUs are
excluded. Only AFV has a suite today, so `aul`/server read ~0% until their
suites land — a threshold gate needs per-component scopes, or report-only
until then.

## Sanitizers (optional) — the leak gate

`-DAURORA_ASAN=ON` (root `CMakeLists.txt`) appends
`-fsanitize=address -fno-omit-frame-pointer` to `GENERIC_COMPILE_OPTIONS`
(same ride as coverage: `aroc`, `aul`, `aurora_remote_engine`,
`ael_listener` are instrumented, no per-target flags) and appends
`-fsanitize=address` to the global exe/shared linker flags so every binary
links the ASan runtime. In this mode a single `ctest` run is the automatic
memory gate: LeakSanitizer fails any test still holding a definite leak at
exit, AddressSanitizer fails on heap errors (overflow, use-after-free,
double-free), and the sanitizer report appears in the ctest output.

```zsh
make ASAN=ON test                        # Makefile passthrough
# or manually: configure with -DAURORA_ASAN=ON -DBUILD_TESTING=ON,
# build, then ctest --test-dir <dir> --output-on-failure
```

- **Cost**: ~1.3× the ctest suite wall time, measured (1.9 s → 2.5 s over
  the 41 afv tests; valgrind is ~35× per test). Fedora quirk: GCC's ASan
  runtime ships as a separate `libasan` package matching the gcc version —
  if linking fails with `cannot find /usr/lib64/libasan.so.*`, run
  `sudo dnf install libasan` (clang bundles its own runtime).
- **CppUTest's own leak detector is force-disabled in this mode**
  (`ctests/CMakeLists.txt`): its malloc interception conflicts with ASan's
  and makes every test fail with bogus leaks. Normal builds keep it.
- **Test TUs stay uninstrumented** (coverage precedent): memory-access errors
  are caught inside first-party code only, but LSan's allocator interception
  is process-wide, so leaks and bad frees anywhere — including inside UCX —
  still fail the test.
- **CppUTest failure-record leaks are suppressed** via
  `ctests/lsan_suppressions.txt` (pattern `leak:TestMemoryAllocator`), wired
  by the Makefile's `LSAN_OPTIONS` prefix on the ctest line — inert in normal
  builds. A failed `CHECK` builds a failure record whose `SimpleString`
  buffers the test-abort longjmp never frees (upstream cpputest#1270:
  "really really really hard to fix"). AURORA never allocates through CppUTest's
  test allocator, so the pattern hides framework noise only; real program
  leaks still fail the run.
- **The red ledger stays red**: the six known-failing tests still fail — four
  on their assertions plus genuine `afv_*` leak reports,
  `persist.read_latest_dashed_name` on its assertion alone (its only leak was
  suppressed framework noise), and `negative_group_id_roundtrip` (the `%v`
  bug) crashes with an ASan SEGV report. Green tests must stay green — a leak
  failure there is a real regression, not noise.
- Valgrind remains the manual debugging tool for plain builds; ASan/LSan is
  the automated gate.

## Reference implementation

`ctests/afv/` — four CppUTest binaries (instance, metadata, persist,
checkpoint), 41 tests registered one-per-`add_test()` by build-time
discovery (35 green + 6 red), per-test scratch subdirectories, labels, and
timeouts. `ctests/cpputest_main.cpp` and `ctests/cpputest_discover.cmake`
are shared by every suite — never copy them per suite; copying the suite's
`CMakeLists.txt` and renaming is the whole new-suite procedure.
`cmake/testing.cmake` holds the one configurable knob (`AURORA_CTEST_DIR`).