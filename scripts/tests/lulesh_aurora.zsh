#!/usr/bin/env zsh

# LULESH AURORA Test (checkpoint pass, then restore pass)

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
local ITERS=$8
# Checkpoint every this many cycles (LULESH checkpoints only when -cp is set)
local CKPT_INTERVAL=10

echo "JOB: ${JOB_NAME}"
echo "LOG_DIR: ${LOG_DIR}"
echo "TEST_NODES: ${TEST_NODES}"
echo "BACKEND_NODES: ${BACKEND_NODES}"
echo "N_RUNS: ${N_RUNS}"
echo "SIZE: ${SIZE}"
echo "PROCS: ${PROCS}"
echo "BACKEND_PROCS: ${BACKEND_PROCS}"
echo "ITERS: ${ITERS}"

local CHECKPOINT_DIR="${AURORA_CLUSTER_CHECKPOINT_DIR}/${JOB_NAME}_${SIZE}_${PROCS}_${N_RUNS}"
local TMP_DIR="${AURORA_CLUSTER_TMP_DIR}/${JOB_NAME}_${SIZE}_${PROCS}_${N_RUNS}"
local BUILD_DIR="${AURORA_CLUSTER_TMP_DIR}/${JOB_NAME}/build"
local TEST_BUILD_DIR="${BUILD_DIR}_test"
local BACKEND_BUILD_DIR="${BUILD_DIR}_backend"

function build_test_lulesh(){
    mkdir -p "${TEST_BUILD_DIR}"
    mkdir -p "${BACKEND_BUILD_DIR}"
    ${AURORA_LAUNCH_DIR}/build.zsh \
        ${TEST_BUILD_DIR} \
        ${BACKEND_BUILD_DIR} \
        ${BACKEND_PROCS}
}

function setup_test_lulesh(){
    mkdir -p $CHECKPOINT_DIR
    mkdir -p $TMP_DIR/checkpoints
}

function cleanup_test_lulesh(){
    rm -rf $CHECKPOINT_DIR
    rm -rf $TMP_DIR/checkpoints
}

function run_test_lulesh(){
    local ITERATION=$1
    setup_test_lulesh

    echo "Starting LULESH AURORA Test:"
    echo "ITERATION=$ITERATION"
    ath_launch_test \
        "${JOB_NAME}_p${PROCS}_i${ITERATION}_s${SIZE}_b${BACKEND_PROCS}" \
        "${LOG_DIR}" \
        "${TEST_BUILD_DIR}/tests/lulesh_aurora -s ${SIZE} -i ${ITERS} -cp ${CKPT_INTERVAL} -ckpt ${CHECKPOINT_DIR}" \
        "${TEST_NODES}" \
        ${PROCS} \
        "${BACKEND_BUILD_DIR}/server/aurora_remote_engine" \
        "${BACKEND_NODES}"

    echo "Test Completed... Starting Restore.."

    ath_launch_test \
        "${JOB_NAME}_p${PROCS}_i${ITERATION}_s${SIZE}_b${BACKEND_PROCS}_restore" \
        "${LOG_DIR}" \
        "${TEST_BUILD_DIR}/tests/lulesh_aurora -s ${SIZE} -i ${ITERS} -cp ${CKPT_INTERVAL} -ckpt ${CHECKPOINT_DIR}" \
        "${TEST_NODES}" \
        ${PROCS} \
        "${BACKEND_BUILD_DIR}/server/aurora_remote_engine" \
        "${BACKEND_NODES}"

    echo "Test Completed... Cleaning Environment.."
    cleanup_test_lulesh
}

echo 'Starting LULESH AURORA Test:'
mkdir -p "${LOG_DIR}"
mkdir -p "${TMP_DIR}"
build_test_lulesh

# Iterate over test conditions
for ((i = 0; i < $N_RUNS; i++)); do
    run_test_lulesh "${i}"
done

echo "LULESH AURORA Test Concluded"
