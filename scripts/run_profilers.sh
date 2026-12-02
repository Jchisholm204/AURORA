#!/usr/bin/env zsh

source "${0:A:h}/env.sh"
source "${AURORA_SCRIPT_DIR}/submit.zsh"

# -- Profiler Selection --
# Toy-size profiled runs. Each family runs with AURORA_PROFILER set, so the
# launchers wrap the test processes. The rank count comes from the profiler
# module: DynamoRIO profiles one rank because its instrumentation is slow, while
# LIKWID and mpiP need several ranks to say anything about cores and collectives.
#
# Each family has a normal and an AURORA entry; AURORA entries run both the
# checkpoint and restore passes.
RUN_PROFILE_DYNAMORIO=true
RUN_PROFILE_LIKWID=true
RUN_PROFILE_MPIP=true

RUN_PROFILE_HEATDIS=true
RUN_PROFILE_LULESH=true
RUN_PROFILE_AMG=true
RUN_PROFILE_MINIVITE=true

# -- Profile Parameters --
# Number of trial iterations to run for every profiled test
PROFILE_N_RUNS=1
# Default MPI processes per profiled run; a profiler module may declare its own
PROFILE_PROCS='1'
# AURORA backend worker threads for the profiles
PROFILE_BACKEND_THREADS='16'

# Toy problem sizes (see the sizing notes in each test script)
PROFILE_HEATDIS_MEM='1'
PROFILE_LULESH_SIZE='16'
PROFILE_LULESH_ITERS='40'
PROFILE_AMG_SIZE='10'
PROFILE_MINIVITE_VERTICES='10000'

# -- Profiler Contract --
# A profiler module is sourced before its runs. It may fill
#   AURORA_PROFILER_CONFIGS   configurations to run, one profiled run each
#                             (LIKWID: hardware groups; empty: a single run)
#   AURORA_PROFILER_PROCS     MPI processes per run (default: PROFILE_PROCS)
# and reads AURORA_PROFILER_CONFIG, which names the configuration of the run in
# progress. The launchers call ath_profiler_wrap to start the tool.

function _ath_submit_heatdis(){
    if [[ $RUN_PROFILE_HEATDIS != "true" ]]; then
        return 0
    fi
    submit_test 'heat_distribution_aurora.zsh' '08:00:00' \
        "heatdis_aurora_${AURORA_PROFILER}" \
        '1' \
        "${PROFILE_N_RUNS}" \
        "${PROFILE_HEATDIS_MEM}" \
        "${AURORA_PROFILER_PROCS}" \
        "${PROFILE_BACKEND_THREADS}"
    submit_test 'heat_distribution.zsh' '08:00:00' \
        "heatdis_orig_${AURORA_PROFILER}" \
        '1' \
        "${PROFILE_N_RUNS}" \
        "${PROFILE_HEATDIS_MEM}" \
        "${AURORA_PROFILER_PROCS}"
}

function _ath_submit_lulesh(){
    if [[ $RUN_PROFILE_LULESH != "true" ]]; then
        return 0
    fi
    # LULESH only accepts a cubic process count (1, 8, 27, ...)
    local PROCS=${AURORA_PROFILER_PROCS}
    if (( PROCS > 1 )); then
        local CUBE=2
        while (( CUBE * CUBE * CUBE < PROCS )); do
            (( CUBE++ ))
        done
        PROCS=$(( CUBE * CUBE * CUBE ))
    fi
    submit_test 'lulesh_aurora.zsh' '08:00:00' \
        "lulesh_aurora_${AURORA_PROFILER}" \
        '1' \
        "${PROFILE_N_RUNS}" \
        "${PROFILE_LULESH_SIZE}" \
        "${PROCS}" \
        "${PROFILE_BACKEND_THREADS}" \
        "${PROFILE_LULESH_ITERS}"
    submit_test 'lulesh.zsh' '08:00:00' \
        "lulesh_orig_${AURORA_PROFILER}" \
        '1' \
        "${PROFILE_N_RUNS}" \
        "${PROFILE_LULESH_SIZE}" \
        "${PROCS}" \
        "${PROFILE_LULESH_ITERS}"
}

function _ath_submit_amg(){
    if [[ $RUN_PROFILE_AMG != "true" ]]; then
        return 0
    fi
    submit_test 'amg_aurora.zsh' '08:00:00' \
        "amg_aurora_${AURORA_PROFILER}" \
        '1' \
        "${PROFILE_N_RUNS}" \
        "${PROFILE_AMG_SIZE}" \
        "${AURORA_PROFILER_PROCS}" \
        "${PROFILE_BACKEND_THREADS}"
    submit_test 'amg.zsh' '08:00:00' \
        "amg_orig_${AURORA_PROFILER}" \
        '1' \
        "${PROFILE_N_RUNS}" \
        "${PROFILE_AMG_SIZE}" \
        "${AURORA_PROFILER_PROCS}"
}

function _ath_submit_minivite(){
    if [[ $RUN_PROFILE_MINIVITE != "true" ]]; then
        return 0
    fi
    submit_test 'minivite_aurora.zsh' '08:00:00' \
        "minivite_aurora_${AURORA_PROFILER}" \
        '1' \
        "${PROFILE_N_RUNS}" \
        "${PROFILE_MINIVITE_VERTICES}" \
        "${AURORA_PROFILER_PROCS}" \
        "${PROFILE_BACKEND_THREADS}"
    submit_test 'minivite.zsh' '08:00:00' \
        "minivite_orig_${AURORA_PROFILER}" \
        '1' \
        "${PROFILE_N_RUNS}" \
        "${PROFILE_MINIVITE_VERTICES}" \
        "${AURORA_PROFILER_PROCS}"
}

# -- Profile Runs --
# One job per benchmark and variant; every profiler configuration is a separate
# run inside that job, distinguished by AURORA_PROFILER_CONFIG.

local -a PROFILERS
if [[ $RUN_PROFILE_DYNAMORIO == "true" ]]; then
    PROFILERS+=(dynamorio)
fi
if [[ $RUN_PROFILE_LIKWID == "true" ]]; then
    PROFILERS+=(likwid)
fi
if [[ $RUN_PROFILE_MPIP == "true" ]]; then
    PROFILERS+=(mpip)
fi

local PROFILER CONFIG
for PROFILER in "${PROFILERS[@]}"; do
    export AURORA_PROFILER="${PROFILER}"
    AURORA_PROFILER_CONFIGS=()
    AURORA_PROFILER_PROCS=""
    source "${AURORA_SCRIPT_DIR}/profilers/${PROFILER}.zsh"
    # A profiler with no configurations runs once, untagged
    if (( ${#AURORA_PROFILER_CONFIGS} == 0 )); then
        AURORA_PROFILER_CONFIGS=("")
    fi
    # A profiler that does not declare a rank count uses the default
    : ${AURORA_PROFILER_PROCS:=$PROFILE_PROCS}

    for CONFIG in "${AURORA_PROFILER_CONFIGS[@]}"; do
        export AURORA_PROFILER_CONFIG="${CONFIG}"
        _ath_submit_heatdis
        _ath_submit_lulesh
        _ath_submit_amg
        _ath_submit_minivite
    done
done

unset AURORA_PROFILER AURORA_PROFILER_CONFIG AURORA_PROFILER_CONFIGS AURORA_PROFILER_PROCS
