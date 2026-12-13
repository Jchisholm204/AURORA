# Jacob Chisholm

.PHONY: all build clean format test coverage

BUILD_DIR := build
BUILD_TYPE ?= Debug
# ASAN=ON builds with AddressSanitizer/LeakSanitizer; ctest then fails any
# test that leaks or corrupts the heap (docs/agent/ctest.md).
ASAN ?= OFF

PROJ_NAME = $(shell grep "CMAKE_PROJECT_NAME:STATIC=" ${BUILD_DIR}/CMakeCache.txt 2>/dev/null | cut -d'=' -f2)

all: build

gen_cmake_host:
	cmake \
		-DCMAKE_TOOLCHAIN_FILE=cmake/host-linux-gnu-toolchain.cmake \
		-B${BUILD_DIR} \
		-DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
		-DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
		-DBUILD_TESTING=ON \
		-DAURORA_COVERAGE=ON \
		-DAURORA_ASAN=${ASAN} \
		-G "Unix Makefiles" 

gen_cmake_bf:
	cmake \
		-DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-linux-gnu-toolchain.cmake \
		-B${BUILD_DIR}_BF \
		-DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
		-DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
		-DBUILD_TESTING=OFF \
		-G "Unix Makefiles" 

build: gen_cmake_host
	$(MAKE) -C ${BUILD_DIR} --no-print-directory -j$(nproc)

build_bf: gen_cmake_bf
	$(MAKE) -C ${BUILD_DIR}_BF --no-print-directory -j$(nproc)

# Run the whole CTest suite. Wipes stale .gcda first so any later coverage
# report reflects only this run (no-op on non-instrumented builds). The
# LSAN_OPTIONS prefix suppresses CppUTest's own failure-record leaks (known
# upstream issue, cpputest#1270) — inert without ASan; program leaks still
# fail the run (see ctests/lsan_suppressions.txt).
test: build
	find $(BUILD_DIR) -name '*.gcda' -delete
	LSAN_OPTIONS=suppressions=$(CURDIR)/ctests/lsan_suppressions.txt ctest --test-dir $(BUILD_DIR) --output-on-failure

# Aggregate coverage over the test run above. The '-' prefix tolerates the
# red bug-ledger tests (they fail by design until the fix PR) so the report
# still prints.
coverage:
	-$(MAKE) test
	cmake --build $(BUILD_DIR) --target coverage

SRCS := $(shell find . -name '*.[ch]' -or -name '*.[ch]pp')
%.format: %
	clang-format -i $<
format: $(addsuffix .format, ${SRCS})

install:
	cmake \
		-S . \
		-DCMAKE_TOOLCHAIN_FILE=cmake/host-linux-gnu-toolchain.cmake \
		-B${BUILD_DIR} \
		-DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
		-DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
		-DBUILD_TESTING=ON \
		-DCMAKE_INSTALL_PREFIX=/tmp/aurora_install \
		-G "Unix Makefiles"
	cmake --build ${BUILD_DIR}
	cmake --install ${BUILD_DIR}

clean:
	rm -rf $(BUILD_DIR)
	rm -rf $(BUILD_DIR)_BF
