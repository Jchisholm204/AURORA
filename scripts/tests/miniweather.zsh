#!/usr/bin/env zsh

# miniWeather Test (NO Checkpointing), NX x NX/2 cells for SIM_TIME simulated seconds.
# Output is disabled (negative output frequency) so the run measures the solver.

# All scripts re-source the ENV
source ${AURORA_SCRIPT_DIR}/env.sh

local JOB_NAME=$1
local LOG_DIR="${AURORA_JOB_LOG_DIR:-${AURORA_LOG_DIR}/${JOB_NAME}}"
local TEST_NODES=$2
local N_RUNS=$4
local SIZE=$5
local PROCS=$6
local SIM_TIME=$7

echo "JOB: ${JOB_NAME}"
echo "LOG_DIR: ${LOG_DIR}"
echo "TEST_NODES: ${TEST_NODES}"
echo "N_RUNS: ${N_RUNS}"
echo "SIZE: ${SIZE}"
echo "PROCS: ${PROCS}"
echo "SIM_TIME: ${SIM_TIME}"

local NZ=$(( SIZE / 2 ))
local TMP_DIR=${AURORA_CLUSTER_TMP_DIR}/${JOB_NAME}_${SIZE}_${PROCS}_${N_RUNS}
local BUILD_DIR=${TMP_DIR}/build

function build_test_miniweather(){
    mkdir -p "${BUILD_DIR}"
    ${AURORA_LAUNCH_DIR}/build.zsh \
        ${BUILD_DIR} \
        ${BUILD_DIR}
}

function run_test_miniweather(){
    local ITERATION=$1
    local RUN_DIR="${TMP_DIR}/run_i${ITERATION}"
    mkdir -p "${RUN_DIR}"
    cd "${RUN_DIR}"

    echo "Starting miniWeather Test:"
    echo "ITERATION=$ITERATION"
    ath_launch_test \
        "${JOB_NAME}_p${PROCS}_i${ITERATION}_nx${SIZE}" \
        "${LOG_DIR}" \
        "${BUILD_DIR}/tests/miniWeather ${SIZE} ${NZ} ${SIM_TIME} -1" \
        "${TEST_NODES}" \
        ${PROCS} \
        "" \
        ""

    echo "Test Completed..."
}

echo 'Starting miniWeather Test:'
mkdir -p "${LOG_DIR}"
mkdir -p "${TMP_DIR}"
build_test_miniweather

# Iterate over test conditions
for ((i = 0; i < $N_RUNS; i++)); do
    run_test_miniweather "${i}"
done

echo "miniWeather Test Concluded"
