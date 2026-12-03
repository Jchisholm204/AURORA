#!/usr/bin/env zsh

# LAMMPS Test (NO Checkpointing), Lennard-Jones melt of 4 * CELLS^3 atoms for STEPS timesteps

# All scripts re-source the ENV
source ${AURORA_SCRIPT_DIR}/env.sh

local JOB_NAME=$1
local LOG_DIR="${AURORA_JOB_LOG_DIR:-${AURORA_LOG_DIR}/${JOB_NAME}}"
local TEST_NODES=$2
local N_RUNS=$4
local SIZE=$5
local PROCS=$6
local STEPS=$7

echo "JOB: ${JOB_NAME}"
echo "LOG_DIR: ${LOG_DIR}"
echo "TEST_NODES: ${TEST_NODES}"
echo "N_RUNS: ${N_RUNS}"
echo "SIZE: ${SIZE}"
echo "PROCS: ${PROCS}"
echo "STEPS: ${STEPS}"

local TMP_DIR=${AURORA_CLUSTER_TMP_DIR}/${JOB_NAME}_${SIZE}_${PROCS}_${N_RUNS}
local BUILD_DIR=${TMP_DIR}/build
local INPUT=${AURORA_TESTS_DIR}/inputs/lammps_lj.in

function build_test_lammps(){
    mkdir -p "${BUILD_DIR}"
    ${AURORA_LAUNCH_DIR}/build.zsh \
        ${BUILD_DIR} \
        ${BUILD_DIR}
}

function run_test_lammps(){
    local ITERATION=$1
    local RUN_DIR="${TMP_DIR}/run_i${ITERATION}"
    mkdir -p "${RUN_DIR}"
    cd "${RUN_DIR}"

    echo "Starting LAMMPS Test:"
    echo "ITERATION=$ITERATION"
    ath_launch_test \
        "${JOB_NAME}_p${PROCS}_i${ITERATION}_c${SIZE}" \
        "${LOG_DIR}" \
        "${BUILD_DIR}/tests/lammps -in ${INPUT} -var cells ${SIZE} -var steps ${STEPS} -log none" \
        "${TEST_NODES}" \
        ${PROCS} \
        "" \
        ""

    echo "Test Completed..."
}

echo 'Starting LAMMPS Test:'
mkdir -p "${LOG_DIR}"
mkdir -p "${TMP_DIR}"
build_test_lammps

# Iterate over test conditions
for ((i = 0; i < $N_RUNS; i++)); do
    run_test_lammps "${i}"
done

echo "LAMMPS Test Concluded"
