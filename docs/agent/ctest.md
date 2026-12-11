# CTest Correctness Pipeline

Agent-facing guide: how the correctness tests are wired into CMake, and the
rules every new test must follow. For building, see
[`building.md`](./building.md).

## Layout

| Path | Contents |
|---|---|
| `ctests/` | Correctness suites registered with CTest (currently `afv/`) |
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
   it), create it at configure time with `file(MAKE_DIRECTORY ...)` and hand
   it to the test via `ENVIRONMENT`.
4. **Every test sets `LABELS <suite>` and `TIMEOUT`** (60 s is a fine
   default), and exits 0 on pass / non-zero on failure. No `assert`-only
   success paths in release builds — verify with real checks and return codes.
5. **Tests are hermetic**: each gets its own scratch subdirectory, created at
   configure time with `file(MAKE_DIRECTORY ...)` when the library requires
   the directory to exist. Re-runs must be safe — either the test overwrites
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

Correctness suites use CppUTest (submodule `extern/cpputest`), which works
for the current C code and future C++ code (e.g. `aul`). The suite layout:

```
ctests/afv/
  afv_test_main.cpp          shared C++ entry point (CommandLineTestRunner)
  test_afv_<surface>.c       pure-C test bodies (TEST_C / CHECK_C)
  test_afv_<surface>_reg.cpp C++ registration TU for that surface
  CMakeLists.txt             binaries + per-test add_test() registration
```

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
3. **One CTest test per CppUTest test**: `add_test(... COMMAND test_bin -st
   "<group>.<name>")` with exact-match filter, `LABELS "<suite>;<surface>"`,
   `TIMEOUT 60`, per-test scratch via `ENVIRONMENT
   "AURORA_TEST_SCRATCH=..."`. CppUTest itself fails loudly when a `-st`
   filter matches nothing, so a renamed test cannot pass silently.
4. **Keep an inventory guard** (`afv_test_inventory.sh`): the reverse drift —
   a `TEST_C` that exists in the binary but was never registered with
   `add_test()` — is silent, so the script diffs each binary's `-ll` output
   against the CMake registration lists.
5. CppUTest leak detection only tracks allocations made in test TUs (the
   interception is compile-time); it never fails pure-C binaries. Use an
   ASan/LSan build for AFV-internal leaks/UAF — not CppUTest.

## Red tests (AFV bug ledger)

`ctests/afv/` currently carries six RED tests — registered exactly like the
green ones (no exclusion labels, same `add_test()` mechanics) — that fail
until the corresponding AFV bug is fixed. Each one's comment block names the
bug, the mechanism, and the expected contract, so a failing run *is* the bug
report. When an AFV fix lands, the matching red test turning green is its
acceptance check; do not delete or skip red tests to make CI pass.

## Coverage (AFV only)

`-DAURORA_COVERAGE=ON` (root `CMakeLists.txt`) instruments
`common/src/afv/*.c` with gcov; the option also appends `--coverage` to the
global exe/shared linker flags so every binary linking the instrumented
`aroc` resolves `__gcov_*`. Estimate line coverage:

```zsh
scripts/afv-coverage.sh <build-dir>   # build needs -DBUILD_TESTING=ON -DAURORA_COVERAGE=ON
```

The script wipes stale `.gcda` files, runs `ctest -L afv` (the red
bug-ledger tests fail by design — tolerated; they exit normally, so their
coverage counts), and prints per-file plus total line coverage for
`common/src/afv`. Branch coverage is deliberately not parsed — basic
estimate only.

## Reference implementation

`ctests/afv/` — four CppUTest binaries (instance, metadata, persist,
checkpoint), 41 tests registered one-per-`add_test()` (35 green + 6 red) plus
an `afv.inventory` drift guard, per-test scratch subdirectories, labels, and
timeouts. `cmake/testing.cmake` holds the one configurable knob
(`AURORA_CTEST_DIR`).