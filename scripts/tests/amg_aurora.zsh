#!/usr/bin/env zsh

# AMG AURORA Test (checkpoint pass, then restore pass), problem 2: time-stepped AMG-GMRES

# All scripts re-source the ENV
source ${AURORA_SCRIPT_DIR}/env.sh

local JOB_NAME=$1
local LOG_DIR="${AURORA_JOB_LOG_DIR:-${AURORA_LOG_DIR}/${JOB_NAME}}"
local TEST_NODES=$2
local BACKEND_NODES=$3
local N_RUNS=$4
local SIZE=$5
local PROCS=$6
local BACKEND_PROCS=$7

echo "JOB: ${JOB_NAME}"
echo "LOG_DIR: ${LOG_DIR}"
echo "TEST_NODES: ${TEST_NODES}"
echo "BACKEND_NODES: ${BACKEND_NODES}"
echo "N_RUNS: ${N_RUNS}"
echo "SIZE: ${SIZE}"
echo "PROCS: ${PROCS}"
echo "BACKEND_PROCS: ${BACKEND_PROCS}"

local CHECKPOINT_DIR="${AURORA_CLUSTER_CHECKPOINT_DIR}/${JOB_NAME}_${SIZE}_${PROCS}_${N_RUNS}"
local TMP_DIR="${AURORA_CLUSTER_TMP_DIR}/${JOB_NAME}_${SIZE}_${PROCS}_${N_RUNS}"
local BUILD_DIR="${AURORA_CLUSTER_TMP_DIR}/${JOB_NAME}/build"
local TEST_BUILD_DIR="${BUILD_DIR}_test"
local BACKEND_BUILD_DIR="${BUILD_DIR}_backend"

function build_test_amg(){
    mkdir -p "${TEST_BUILD_DIR}"
    mkdir -p "${BACKEND_BUILD_DIR}"
    ${AURORA_LAUNCH_DIR}/build.zsh \
        ${TEST_BUILD_DIR} \
        ${BACKEND_BUILD_DIR} \
        ${BACKEND_PROCS}
}

function setup_test_amg(){
    mkdir -p $CHECKPOINT_DIR
    mkdir -p $TMP_DIR/checkpoints
}

function cleanup_test_amg(){
    rm -rf $CHECKPOINT_DIR
    rm -rf $TMP_DIR/checkpoints
}

function run_test_amg(){
    local ITERATION=$1
    setup_test_amg

    echo "Starting AMG AURORA Test:"
    echo "ITERATION=$ITERATION"
    ath_launch_test \
        "${JOB_NAME}_p${PROCS}_i${ITERATION}_n${SIZE}_b${BACKEND_PROCS}" \
        "${LOG_DIR}" \
        "${TEST_BUILD_DIR}/tests/amg_aurora -problem 2 -n ${SIZE} ${SIZE} ${SIZE} -cp 1 -ckpt ${CHECKPOINT_DIR}" \
        "${TEST_NODES}" \
        ${PROCS} \
        "${BACKEND_BUILD_DIR}/server/aurora_remote_engine" \
        "${BACKEND_NODES}"

    echo "Test Completed... Starting Restore.."

    ath_launch_test \
        "${JOB_NAME}_p${PROCS}_i${ITERATION}_n${SIZE}_b${BACKEND_PROCS}_restore" \
        "${LOG_DIR}" \
        "${TEST_BUILD_DIR}/tests/amg_aurora -problem 2 -n ${SIZE} ${SIZE} ${SIZE} -cp 1 -ckpt ${CHECKPOINT_DIR}" \
        "${TEST_NODES}" \
        ${PROCS} \
        "${BACKEND_BUILD_DIR}/server/aurora_remote_engine" \
        "${BACKEND_NODES}"

    echo "Test Completed... Cleaning Environment.."
    cleanup_test_amg
}

echo 'Starting AMG AURORA Test:'
mkdir -p "${LOG_DIR}"
mkdir -p "${TMP_DIR}"
build_test_amg

# Iterate over test conditions
for ((i = 0; i < $N_RUNS; i++)); do
    run_test_amg "${i}"
done

echo "AMG AURORA Test Concluded"
