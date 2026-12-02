#!/usr/bin/env zsh

# Job submission shared by run_tests.sh and run_profilers.sh
# Requires env.sh to be sourced first

export AURORA_EXPORT_LIST
function submit_test() {
	local JOB_SCRIPT=$1
	local JOB_TIME=$2
	local JOB_NAME=$3
	local N_NODES=$4
	shift 4
	local -a TEST_ARGS=("$@")

	# Use the first N_NODES configured pairs, clamped to what is available
	local N_AVAILABLE=${#AURORA_CLUSTER_NODES}
	local N_NODES=${N_NODES:-1}
	if [[ $N_NODES -lt 1 ]]; then
		local N_NODES=1
	fi
	if [[ $N_NODES -gt $N_AVAILABLE ]]; then
		local N_NODES=$N_AVAILABLE
	fi

	local -a NODE_PAIRS=(${AURORA_CLUSTER_NODES[1,$N_NODES]})
	local -a TEST_NODE_ARR BACKEND_NODE_ARR
	local NODE_ENTRY
	for NODE_ENTRY in $NODE_PAIRS; do
		local -a NODE_PAIR=(${(s:,:)NODE_ENTRY})
		TEST_NODE_ARR+=("${NODE_PAIR[1]}")
		BACKEND_NODE_ARR+=("${NODE_PAIR[2]:-${NODE_PAIR[1]}}")
	done
	local TEST_NODES="${(j:,:)TEST_NODE_ARR}"
	local BACKEND_NODES="${(j:,:)BACKEND_NODE_ARR}"

	# Job names are not suffixed with node names; multi-node jobs share one
	# name because they are launched as one aggregated job.
	if [[ $N_NODES -eq 1 ]]; then
		local JOB_FULL_NAME="${JOB_NAME}"
	else
		local JOB_FULL_NAME="${JOB_NAME}_multi"
	fi
	# Every job logs into a directory named after itself. A profiler that runs
	# the same job several times (LIKWID hardware groups) tags the run names,
	# not the directory.
	local LOG_DIR="${AURORA_LOG_DIR}/${JOB_FULL_NAME}"
	mkdir -p "$LOG_DIR"

	echo "Running JOB:"
	echo " NAME: ${JOB_FULL_NAME}"
	echo " TIME: ${JOB_TIME}"
	echo " SCRIPT: ${JOB_SCRIPT}"
	echo " N_NODES: ${N_NODES}"
	echo " TEST_NODES: ${TEST_NODES}"
	echo " BACKEND_NODES: ${BACKEND_NODES}"

	if [[ $AURORA_LAUNCH_PLATFORM == (slurm|ssh) ]]; then
		# One aggregated job: multiple client nodes, one server per backend
		if [[ $AURORA_LAUNCH_PLATFORM == "slurm" ]]; then
			# Allocate the unique union of client and backend nodes
			local -a USED_NODES=(${(u)TEST_NODE_ARR})
			USED_NODES+=(${(u)BACKEND_NODE_ARR})
			USED_NODES=(${(u)USED_NODES})
			local ALLOC_NODES=${#USED_NODES}
			local NODELIST="${(j:,:)USED_NODES}"

			local -a JOB_EXPORT_LIST=(${AURORA_EXPORT_LIST} AURORA_JOB_LOG_DIR)
			AURORA_JOB_LOG_DIR="${LOG_DIR}" \
			sbatch --export=${(j:,:)JOB_EXPORT_LIST} \
				--output="${LOG_DIR}/slurm-%j.log" \
				--job-name="${JOB_FULL_NAME}" \
				--nodes="${ALLOC_NODES}" \
				--nodelist="${NODELIST}" \
				--partition="${SBATCH_PARTITION}" \
				--time="${JOB_TIME}" \
				${AURORA_TESTS_DIR}/${JOB_SCRIPT} \
				"${JOB_FULL_NAME}" \
				"${TEST_NODES}" \
				"${BACKEND_NODES}" \
				"${TEST_ARGS[@]}"
		else
			# SSH: server launch is handled by the launcher
			AURORA_JOB_LOG_DIR="${LOG_DIR}" \
			${AURORA_TESTS_DIR}/${JOB_SCRIPT} \
				"${JOB_FULL_NAME}" \
				"${TEST_NODES}" \
				"${BACKEND_NODES}" \
				"${TEST_ARGS[@]}"
		fi
	else
		# host/none: each pair is an independent local run
		local PAIR
		for PAIR in $NODE_PAIRS; do
			local -a NODE_PAIR=(${(s:,:)PAIR})
			local TEST_NODE=${NODE_PAIR[1]}
			local BACKEND_NODE=${NODE_PAIR[2]:-${NODE_PAIR[1]}}
			local PAIR_JOB_NAME="${JOB_NAME}"
			echo "Running JOB:"
			echo " NAME: ${PAIR_JOB_NAME}"
			echo " TEST_NODE: ${TEST_NODE}"
			echo " BACKEND_NODE: ${BACKEND_NODE}"
			AURORA_JOB_LOG_DIR="${LOG_DIR}" \
			${AURORA_TESTS_DIR}/${JOB_SCRIPT} \
				"${PAIR_JOB_NAME}" \
				"${TEST_NODE}" \
				"${BACKEND_NODE}" \
				"${TEST_ARGS[@]}"
		done
	fi
}
