#!/usr/bin/env zsh

# HPCG Test (NO Checkpointing), local grid SIZE^3 per rank, timed for SECONDS (default 30)

# All scripts re-source the ENV
source ${AURORA_SCRIPT_DIR}/env.sh

local JOB_NAME=$1
local LOG_DIR="${AURORA_JOB_LOG_DIR:-${AURORA_LOG_DIR}/${JOB_NAME}}"
local TEST_NODES=$2
local N_RUNS=$4
local SIZE=$5
local PROCS=$6
# Timed run length per phase (seconds), read from hpcg.dat
local HPCG_SECONDS=${7:-30}

echo "JOB: ${JOB_NAME}"
echo "LOG_DIR: ${LOG_DIR}"
echo "TEST_NODES: ${TEST_NODES}"
echo "N_RUNS: ${N_RUNS}"
echo "SIZE: ${SIZE}"
echo "PROCS: ${PROCS}"
echo "HPCG_SECONDS: ${HPCG_SECONDS}"

local TMP_DIR=${AURORA_CLUSTER_TMP_DIR}/${JOB_NAME}_${SIZE}_${PROCS}_${N_RUNS}
local BUILD_DIR=${TMP_DIR}/build

function build_test_hpcg(){
    mkdir -p "${BUILD_DIR}"
    ${AURORA_LAUNCH_DIR}/build.zsh \
        ${BUILD_DIR} \
        ${BUILD_DIR}
}

function write_hpcg_dat(){
    # HPCG reads hpcg.dat from its working directory: local dimensions, then run time
    cat > hpcg.dat <<HPCGDAT
HPCG benchmark input file
AURORA ${JOB_NAME}
${SIZE} ${SIZE} ${SIZE}
${HPCG_SECONDS}
HPCGDAT
}

function run_test_hpcg(){
    local ITERATION=$1
    local RUN_DIR="${TMP_DIR}/run_i${ITERATION}"
    mkdir -p "${RUN_DIR}"
    cd "${RUN_DIR}"
    write_hpcg_dat

    echo "Starting HPCG Test:"
    echo "ITERATION=$ITERATION"
    ath_launch_test \
        "${JOB_NAME}_p${PROCS}_i${ITERATION}_n${SIZE}" \
        "${LOG_DIR}" \
        "${BUILD_DIR}/tests/hpcg" \
        "${TEST_NODES}" \
        ${PROCS} \
        "" \
        ""

    echo "Test Completed..."
}

echo 'Starting HPCG Test:'
mkdir -p "${LOG_DIR}"
mkdir -p "${TMP_DIR}"
build_test_hpcg

# Iterate over test conditions
for ((i = 0; i < $N_RUNS; i++)); do
    run_test_hpcg "${i}"
done

echo "HPCG Test Concluded"
