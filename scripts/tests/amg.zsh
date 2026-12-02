#!/usr/bin/env zsh

# AMG Test (NO Checkpointing), problem 2: time-stepped AMG-GMRES

# All scripts re-source the ENV
source ${AURORA_SCRIPT_DIR}/env.sh

local JOB_NAME=$1
local LOG_DIR="${AURORA_JOB_LOG_DIR:-${AURORA_LOG_DIR}/${JOB_NAME}}"
local TEST_NODES=$2
local N_RUNS=$4
local SIZE=$5
local PROCS=$6

echo "JOB: ${JOB_NAME}"
echo "LOG_DIR: ${LOG_DIR}"
echo "TEST_NODES: ${TEST_NODES}"
echo "N_RUNS: ${N_RUNS}"
echo "SIZE: ${SIZE}"
echo "PROCS: ${PROCS}"

local TMP_DIR=${AURORA_CLUSTER_TMP_DIR}/${JOB_NAME}_${SIZE}_${PROCS}_${N_RUNS}
local BUILD_DIR=${TMP_DIR}/build

function build_test_amg(){
    mkdir -p "${BUILD_DIR}"
    ${AURORA_LAUNCH_DIR}/build.zsh \
        ${BUILD_DIR} \
        ${BUILD_DIR}
}

function run_test_amg(){
    local ITERATION=$1

    echo "Starting AMG Test:"
    echo "ITERATION=$ITERATION"
    ath_launch_test \
        "${JOB_NAME}_p${PROCS}_i${ITERATION}_n${SIZE}" \
        "${LOG_DIR}" \
        "${BUILD_DIR}/tests/amg -problem 2 -n ${SIZE} ${SIZE} ${SIZE}" \
        "${TEST_NODES}" \
        ${PROCS} \
        "" \
        ""

    echo "Test Completed..."
}

echo 'Starting AMG Test:'
mkdir -p "${LOG_DIR}"
mkdir -p "${TMP_DIR}"
build_test_amg

# Iterate over test conditions
for ((i = 0; i < $N_RUNS; i++)); do
    run_test_amg "${i}"
done

echo "AMG Test Concluded"
