#!/usr/bin/env zsh

source "${0:A:h}/env.sh"

# -- Test Selection --
# Toggle each test family on/off with true/false.
#
# AURORA heat distribution sweep: AURORA checkpoint/restart at several memory
# sizes and MPI process counts (64 and 128 procs).
RUN_HEATDIS_AURORA=false
#
# VeloC heat distribution sweep: VeloC checkpoint/restart benchmark run through
# the client-only launcher at the same memory sizes (64 and 128 procs).
RUN_HEATDIS_VELOC=false
#
# Original heat distribution benchmark: the unmodified heatdis program, used as
# a baseline against the AURORA and VeloC variants (64 procs).
RUN_HEATDIS_ORIGINAL=false
#
# AURORA blocking read/write heatmap: block_test_aurora at 16 GB per process
# with 128 MPI procs, sweeping the backend worker count (8, 16, 32).
RUN_BLOCK_AURORA=true
#
# AURORA blocking read/write heatmap with DPU-offloaded restore: same test as
# above, compiled with AUL_DEFAULT_RESTART_REMOTE so restores run on the DPU.
RUN_BLOCK_AURORA_OFFLOAD=false

# -- Test Parameters --
# Number of trial iterations to run for every test
TEST_N_RUNS=2
# Heat distribution sweep memory range in MB, doubled each step
HEATDIS_MEM_MIN=64
HEATDIS_MEM_MAX=1024
# Block test heatmap memory (MB) and MPI process count
HEATMAP_MEM='16'
HEATMAP_PROCS='4'

if [[ $DEBUG ]]; then
	echo ${AURORA_CLUSTER_NODES_STR}
	echo ${AURORA_LOG_DIR}
	echo "EXPORTS:"
	for EXPORT in ${AURORA_EXPORT_LIST}; do
		echo "    ${EXPORT}: ${(P)EXPORT}"
	done
fi

source "${AURORA_SCRIPT_DIR}/submit.zsh"

# submit_test 'test script name.zsh' 'hh:mm:ss' \
#     'test name' \
#     1 \ # N_NODES (node pairs used by this job)
#     10 \ # trial iterations
#     '256' \ # extra parameters -> heatdis mem
#     '16' \ # extra parameters -> heatdis mpi procs
#     '8' # extra parameters -> headis server threads

for ((i = $HEATDIS_MEM_MIN; i <= $HEATDIS_MEM_MAX; i = i * 2)); do
	echo "$i"
	# Run AURORA Tests
	if [[ $RUN_HEATDIS_AURORA == "true" ]]; then
		submit_test 'heat_distribution_aurora.zsh' '08:00:00' \
			'heatdis_aurora' \
			'1' \
			"${TEST_N_RUNS}" \
			"$i" \
			'64' \
			'16'

		submit_test 'heat_distribution_aurora.zsh' '08:00:00' \
			'heatdis_aurora' \
			'1' \
			"${TEST_N_RUNS}" \
			"$i" \
			'128' \
			'16'
	fi

	# Run VeloC Tests
	if [[ $RUN_HEATDIS_VELOC == "true" ]]; then
		submit_test 'heat_distribution_veloc.zsh' '08:00:00' \
			'heatdis_veloc' \
			'1' \
			"${TEST_N_RUNS}" \
			"$i" \
			'64'

		submit_test 'heat_distribution_veloc.zsh' '08:00:00' \
			'heatdis_veloc' \
			'1' \
			"${TEST_N_RUNS}" \
			"$i" \
			'128'
	fi

	# Run Original (unmodified) heatdis benchmark
	if [[ $RUN_HEATDIS_ORIGINAL == "true" ]]; then
		submit_test 'heat_distribution.zsh' '08:00:00' \
			'heatdis_orig' \
			'1' \
			"${TEST_N_RUNS}" \
			"$i" \
			'64'

		submit_test 'heat_distribution.zsh' '08:00:00' \
			'heatdis_orig' \
			'1' \
			"${TEST_N_RUNS}" \
			"$i" \
			'128'
	fi
done

# Heatmap Tests
if [[ $RUN_BLOCK_AURORA == "true" ]]; then
	submit_test 'block_test_aurora.zsh' '4:00:00' \
		'block_test_aurora_heatmap' \
		'1' \
		"${TEST_N_RUNS}" \
		"${HEATMAP_MEM}" \
		"${HEATMAP_PROCS}" \
		'8'

	# submit_test 'block_test_aurora.zsh' '4:00:00' \
	# 	'block_test_aurora_heatmap' \
	# 	'1' \
	# 	"${TEST_N_RUNS}" \
	# 	"${HEATMAP_MEM}" \
	# 	"${HEATMAP_PROCS}" \
	# 	'16'
	#
	# submit_test 'block_test_aurora.zsh' '4:00:00' \
	# 	'block_test_aurora_heatmap' \
	# 	'1' \
	# 	"${TEST_N_RUNS}" \
	# 	"${HEATMAP_MEM}" \
	# 	"${HEATMAP_PROCS}" \
	# 	'32'
fi

# DPU-offloaded restart heatmap tests
if [[ $RUN_BLOCK_AURORA_OFFLOAD == "true" ]]; then
	submit_test 'block_test_aurora_offload.zsh' '4:00:00' \
		'block_test_aurora_offload_heatmap' \
		'1' \
		"${TEST_N_RUNS}" \
		"${HEATMAP_MEM}" \
		"${HEATMAP_PROCS}" \
		'8'
fi
