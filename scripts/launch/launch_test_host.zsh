#!/usr/bin/env zsh

# Test Launcher: Host

# Generic Front/Back-End Local Launch Script
# -> Launches the backend locally on the test node (only when one is given)
# -> Launches the test program with MPI
# -> Wraps the test program with the profiler named by AURORA_PROFILER (optional)

function ath_launch_test_host(){
    local ATH_JOB_NAME=$1
    local ATH_JOB_LOG_DIR=$2 
    local ATH_TEST_EXE=$3
    local ATH_TEST_NODES=$4
    local ATH_TEST_PROCS=$5
    local ATH_BACKEND_EXE=$6
    local ATH_BACKEND_NODES=$7
    local BACKEND_PID=""

    # Grab this here to ensure cluster exports/cc 
    #  does not break it.
    local USER=$(whoami)

    # Cluster Environment (modules, MPI, profilers)
    source $AURORA_CLUSTER_DIR/env.sh 'x86_64'

    # Profiler Setup
    local ATH_PROFILE_CMD=""
    if [[ -n "${AURORA_PROFILER}" ]]; then
        source "${AURORA_SCRIPT_DIR}/profilers/${AURORA_PROFILER}.zsh"
        local ATH_TRACE_DIR="${ATH_JOB_LOG_DIR}/${ATH_JOB_NAME}_${AURORA_PROFILER}"
        ATH_PROFILE_CMD=$(ath_profiler_wrap "${ATH_TRACE_DIR}") || return 1
    fi

    # Backend Launch
    if [[ -n "${ATH_BACKEND_EXE}" ]]; then
        ${=ATH_BACKEND_EXE} \
            > "${ATH_JOB_LOG_DIR}/${ATH_JOB_NAME}_backend.log" 2>&1 &
        BACKEND_PID=$!

        # time to bind
        sleep 2
    fi

    # Test Launch
    mpirun \
        -np ${ATH_TEST_PROCS} \
        --oversubscribe \
        -H "${ATH_TEST_NODES}" \
        -x OPAL_PREFIX=${OPAL_PREFIX} \
        ${=ATH_PROFILE_CMD} \
        ${=ATH_TEST_EXE} \
        > "${ATH_JOB_LOG_DIR}/${ATH_JOB_NAME}_test.log" 2>&1


    # Wait for test to complete

    # Shutdown the server
    if [[ -n "${BACKEND_PID}" ]] && kill -0 $BACKEND_PID 2>/dev/null; then
        kill -TERM $BACKEND_PID
        wait $BACKEND_PID 2>/dev/null

        # Wait for server shutdown
        sleep 2
    fi
}

# RUN

ATH_JOB_NAME=$1
ATH_JOB_LOG_DIR=$2 
ATH_TEST_EXE=$3
ATH_TEST_NODES=$4
ATH_TEST_PROCS=$5
ATH_BACKEND_EXE=$6
ATH_BACKEND_NODES=$7

ath_launch_test_host \
    ${ATH_JOB_NAME} \
    ${ATH_JOB_LOG_DIR} \
    ${ATH_TEST_EXE} \
    ${ATH_TEST_NODES} \
    ${ATH_TEST_PROCS} \
    ${ATH_BACKEND_EXE} \
    ${ATH_BACKEND_NODES} \
