#!/usr/bin/env zsh

source "${0:A:h}/env.sh"
source "${AURORA_SCRIPT_DIR}/submit.zsh"

# -- Profiler Selection --
# Toy-size profiled runs of the heat distribution tests. Each family runs
# with AURORA_PROFILER set, so the launchers wrap the test processes.
#
# DynamoRIO: AURORA heatdis (checkpoint and restore passes) and the unmodified heatdis
RUN_PROFILE_HEATDIS=true

# -- Profile Parameters --
# Number of trial iterations to run for every profiled test
PROFILE_N_RUNS=1
# Toy heatdis memory (MB per process) and MPI process count
PROFILE_HEATDIS_MEM='1'
PROFILE_HEATDIS_PROCS='1'
# AURORA backend worker threads for the heatdis profile
PROFILE_HEATDIS_BACKEND_THREADS='16'

# DynamoRIO heatdis profiles
if [[ $RUN_PROFILE_HEATDIS == "true" ]]; then
	export AURORA_PROFILER='dynamorio'

	submit_test 'heat_distribution_aurora.zsh' '08:00:00' \
		'heatdis_aurora_dr' \
		'1' \
		"${PROFILE_N_RUNS}" \
		"${PROFILE_HEATDIS_MEM}" \
		"${PROFILE_HEATDIS_PROCS}" \
		"${PROFILE_HEATDIS_BACKEND_THREADS}"

	submit_test 'heat_distribution.zsh' '08:00:00' \
		'heatdis_orig_dr' \
		'1' \
		"${PROFILE_N_RUNS}" \
		"${PROFILE_HEATDIS_MEM}" \
		"${PROFILE_HEATDIS_PROCS}"

	unset AURORA_PROFILER
fi
