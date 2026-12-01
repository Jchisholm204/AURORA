#!/usr/bin/env zsh

source "${0:A:h}/env.sh"
source "${AURORA_SCRIPT_DIR}/submit.zsh"

# -- Profiler Selection --
# Toy-size profiled runs. Each family runs with AURORA_PROFILER set, so the
# launchers wrap the test processes. Single rank: the references per rank are
# the access pattern, and extra ranks mostly repeat it.
#
# Each family has a normal and an AURORA entry; AURORA entries run both the
# checkpoint and restore passes.
RUN_PROFILE_DYNAMORIO=true
RUN_PROFILE_LIKWID=true

RUN_PROFILE_HEATDIS=true
RUN_PROFILE_LULESH=true
RUN_PROFILE_AMG=true
RUN_PROFILE_MINIVITE=true

# LIKWID hardware groups, one per run (see profilers/likwid.zsh)
PROFILE_LIKWID_GROUPS=(MEM FLOPS_DP CACHE TLB CPI BRANCH)

# -- Profile Parameters --
# Number of trial iterations to run for every profiled test
PROFILE_N_RUNS=1
# Single MPI process per profiled run
PROFILE_PROCS='1'
# AURORA backend worker threads for the profiles
PROFILE_BACKEND_THREADS='16'

# Toy problem sizes (see the sizing notes in each test script)
PROFILE_HEATDIS_MEM='1'
PROFILE_LULESH_SIZE='16'
PROFILE_LULESH_ITERS='40'
PROFILE_AMG_SIZE='10'
PROFILE_MINIVITE_VERTICES='10000'

# DynamoRIO profiles
if [[ $RUN_PROFILE_DYNAMORIO == "true" ]]; then
	export AURORA_PROFILER='dynamorio'

	if [[ $RUN_PROFILE_HEATDIS == "true" ]]; then
		submit_test 'heat_distribution_aurora.zsh' '08:00:00' \
			'heatdis_aurora_dr' \
			'1' \
			"${PROFILE_N_RUNS}" \
			"${PROFILE_HEATDIS_MEM}" \
			"${PROFILE_PROCS}" \
			"${PROFILE_BACKEND_THREADS}"

		submit_test 'heat_distribution.zsh' '08:00:00' \
			'heatdis_orig_dr' \
			'1' \
			"${PROFILE_N_RUNS}" \
			"${PROFILE_HEATDIS_MEM}" \
			"${PROFILE_PROCS}"
	fi

	if [[ $RUN_PROFILE_LULESH == "true" ]]; then
		submit_test 'lulesh_aurora.zsh' '08:00:00' \
			'lulesh_aurora_dr' \
			'1' \
			"${PROFILE_N_RUNS}" \
			"${PROFILE_LULESH_SIZE}" \
			"${PROFILE_PROCS}" \
			"${PROFILE_BACKEND_THREADS}" \
			"${PROFILE_LULESH_ITERS}"

		submit_test 'lulesh.zsh' '08:00:00' \
			'lulesh_orig_dr' \
			'1' \
			"${PROFILE_N_RUNS}" \
			"${PROFILE_LULESH_SIZE}" \
			"${PROFILE_PROCS}" \
			"${PROFILE_LULESH_ITERS}"
	fi

	if [[ $RUN_PROFILE_AMG == "true" ]]; then
		submit_test 'amg_aurora.zsh' '08:00:00' \
			'amg_aurora_dr' \
			'1' \
			"${PROFILE_N_RUNS}" \
			"${PROFILE_AMG_SIZE}" \
			"${PROFILE_PROCS}" \
			"${PROFILE_BACKEND_THREADS}"

		submit_test 'amg.zsh' '08:00:00' \
			'amg_orig_dr' \
			'1' \
			"${PROFILE_N_RUNS}" \
			"${PROFILE_AMG_SIZE}" \
			"${PROFILE_PROCS}"
	fi

	if [[ $RUN_PROFILE_MINIVITE == "true" ]]; then
		submit_test 'minivite_aurora.zsh' '08:00:00' \
			'minivite_aurora_dr' \
			'1' \
			"${PROFILE_N_RUNS}" \
			"${PROFILE_MINIVITE_VERTICES}" \
			"${PROFILE_PROCS}" \
			"${PROFILE_BACKEND_THREADS}"

		submit_test 'minivite.zsh' '08:00:00' \
			'minivite_orig_dr' \
			'1' \
			"${PROFILE_N_RUNS}" \
			"${PROFILE_MINIVITE_VERTICES}" \
			"${PROFILE_PROCS}"
	fi
fi

# LIKWID counter profiles: one hardware group per run, same sizes as above
if [[ $RUN_PROFILE_LIKWID == "true" ]]; then
	export AURORA_PROFILER='likwid'
	for GROUP in "${PROFILE_LIKWID_GROUPS[@]}"; do
		export AURORA_LIKWID_GROUP="${GROUP}"

		if [[ $RUN_PROFILE_HEATDIS == "true" ]]; then
			submit_test 'heat_distribution_aurora.zsh' '08:00:00' \
				"heatdis_aurora_likwid_${GROUP}" \
				'1' \
				"${PROFILE_N_RUNS}" \
				"${PROFILE_HEATDIS_MEM}" \
				"${PROFILE_PROCS}" \
				"${PROFILE_BACKEND_THREADS}"

			submit_test 'heat_distribution.zsh' '08:00:00' \
				"heatdis_orig_likwid_${GROUP}" \
				'1' \
				"${PROFILE_N_RUNS}" \
				"${PROFILE_HEATDIS_MEM}" \
				"${PROFILE_PROCS}"
		fi

		if [[ $RUN_PROFILE_LULESH == "true" ]]; then
			submit_test 'lulesh_aurora.zsh' '08:00:00' \
				"lulesh_aurora_likwid_${GROUP}" \
				'1' \
				"${PROFILE_N_RUNS}" \
				"${PROFILE_LULESH_SIZE}" \
				"${PROFILE_PROCS}" \
				"${PROFILE_BACKEND_THREADS}" \
				"${PROFILE_LULESH_ITERS}"

			submit_test 'lulesh.zsh' '08:00:00' \
				"lulesh_orig_likwid_${GROUP}" \
				'1' \
				"${PROFILE_N_RUNS}" \
				"${PROFILE_LULESH_SIZE}" \
				"${PROFILE_PROCS}" \
				"${PROFILE_LULESH_ITERS}"
		fi

		if [[ $RUN_PROFILE_AMG == "true" ]]; then
			submit_test 'amg_aurora.zsh' '08:00:00' \
				"amg_aurora_likwid_${GROUP}" \
				'1' \
				"${PROFILE_N_RUNS}" \
				"${PROFILE_AMG_SIZE}" \
				"${PROFILE_PROCS}" \
				"${PROFILE_BACKEND_THREADS}"

			submit_test 'amg.zsh' '08:00:00' \
				"amg_orig_likwid_${GROUP}" \
				'1' \
				"${PROFILE_N_RUNS}" \
				"${PROFILE_AMG_SIZE}" \
				"${PROFILE_PROCS}"
		fi

		if [[ $RUN_PROFILE_MINIVITE == "true" ]]; then
			submit_test 'minivite_aurora.zsh' '08:00:00' \
				"minivite_aurora_likwid_${GROUP}" \
				'1' \
				"${PROFILE_N_RUNS}" \
				"${PROFILE_MINIVITE_VERTICES}" \
				"${PROFILE_PROCS}" \
				"${PROFILE_BACKEND_THREADS}"

			submit_test 'minivite.zsh' '08:00:00' \
				"minivite_orig_likwid_${GROUP}" \
				'1' \
				"${PROFILE_N_RUNS}" \
				"${PROFILE_MINIVITE_VERTICES}" \
				"${PROFILE_PROCS}"
		fi
	done
	unset AURORA_LIKWID_GROUP
fi

unset AURORA_PROFILER
