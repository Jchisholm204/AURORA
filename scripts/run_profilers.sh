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
RUN_PROFILE_HPCCG=true
RUN_PROFILE_GRAPH500=true
RUN_PROFILE_MINIWEATHER=true
RUN_PROFILE_HPL=true
RUN_PROFILE_HPCG=true
RUN_PROFILE_LAMMPS=true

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

# New benchmark sizes. Each parameter has a _DYNAMORIO variant that DynamoRIO uses
# instead (one rank, smallest problem). The others run on the profiler's ranks
# (LIKWID and mpiP: four), sized for roughly equal work per run and under 12 GB in total.
# HPCCG and HPCG: local cube side per rank. Graph500: SCALE (2^SCALE vertices).
# miniWeather: NX cells in x (NX/2 in z) for SIM_TIME simulated seconds.
# HPL: matrix order N. LAMMPS: fcc unit cells per side (4 atoms each) and timesteps.
PROFILE_HPCCG_SIZE='128'
PROFILE_HPCCG_SIZE_DYNAMORIO='8'
PROFILE_GRAPH500_SIZE='20'
PROFILE_GRAPH500_SIZE_DYNAMORIO='8'
PROFILE_MINIWEATHER_SIZE='1000'
PROFILE_MINIWEATHER_SIZE_DYNAMORIO='16'
PROFILE_MINIWEATHER_SIM_TIME='10'
PROFILE_MINIWEATHER_SIM_TIME_DYNAMORIO='0.5'
PROFILE_HPL_SIZE='16000'
PROFILE_HPL_SIZE_DYNAMORIO='64'
PROFILE_HPCG_SIZE='96'
PROFILE_HPCG_SIZE_DYNAMORIO='16'
PROFILE_HPCG_SECONDS='30'
PROFILE_HPCG_SECONDS_DYNAMORIO='1'
PROFILE_LAMMPS_SIZE='60'
PROFILE_LAMMPS_SIZE_DYNAMORIO='4'
PROFILE_LAMMPS_STEPS='100'
PROFILE_LAMMPS_STEPS_DYNAMORIO='10'

# -- Profiler Contract --
# A profiler module is sourced before its runs. It may fill
#   AURORA_PROFILER_CONFIGS   configurations to run, one profiled run each
#                             (LIKWID: hardware groups; empty: a single run)
#   AURORA_PROFILER_PROCS     MPI processes per run (default: PROFILE_PROCS)
# and reads AURORA_PROFILER_CONFIG, which names the configuration of the run in
# progress. The launchers call ath_profiler_wrap to start the tool.

function _ath_profile_param(){
    # Prints a benchmark parameter for the profiler in progress
    # $1 - parameter name without the PROFILE_ prefix (e.g. HPL_SIZE)
    local ATH_PARAM="PROFILE_${1}"
    if [[ "${AURORA_PROFILER}" == "dynamorio" ]]; then
        ATH_PARAM="${ATH_PARAM}_DYNAMORIO"
    fi
    printf "%s" "${(P)ATH_PARAM}"
}

function _ath_profile_job(){
    # Submits one profiled job, unless its results folder is already present
    # $1 - job script, $2 - time limit, $3 - job name (the results folder), then the job arguments
    local ATH_JOB_NAME=$3
    local ATH_JOB_DIR="${AURORA_LOG_DIR}/${ATH_JOB_NAME}"
    # LIKWID runs every hardware group in one job folder, so a group is present
    # when its own run log exists there
    if [[ -n "${AURORA_PROFILER_CONFIG}" ]]; then
        local -a ATH_DONE=( "${ATH_JOB_DIR}"/*_${AURORA_PROFILER_CONFIG}.log(N) )
        if (( ${#ATH_DONE} > 0 )); then
            printf "Skipping %s %s: results already present\n" "${ATH_JOB_NAME}" "${AURORA_PROFILER_CONFIG}"
            return 0
        fi
    elif [[ -d "${ATH_JOB_DIR}" ]]; then
        printf "Skipping %s: results already present\n" "${ATH_JOB_NAME}"
        return 0
    fi
    submit_test "$@"
}

function _ath_submit_heatdis(){
    if [[ $RUN_PROFILE_HEATDIS != "true" ]]; then
        return 0
    fi
    _ath_profile_job 'heat_distribution_aurora.zsh' '08:00:00' \
        "heatdis_aurora_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "${PROFILE_HEATDIS_MEM}" \
        "${AURORA_PROFILER_PROCS}" \
        "${PROFILE_BACKEND_THREADS}"
    _ath_profile_job 'heat_distribution.zsh' '08:00:00' \
        "heatdis_orig_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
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
    _ath_profile_job 'lulesh_aurora.zsh' '08:00:00' \
        "lulesh_aurora_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "${PROFILE_LULESH_SIZE}" \
        "${PROCS}" \
        "${PROFILE_BACKEND_THREADS}" \
        "${PROFILE_LULESH_ITERS}"
    _ath_profile_job 'lulesh.zsh' '08:00:00' \
        "lulesh_orig_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "${PROFILE_LULESH_SIZE}" \
        "${PROCS}" \
        "${PROFILE_LULESH_ITERS}"
}

function _ath_submit_amg(){
    if [[ $RUN_PROFILE_AMG != "true" ]]; then
        return 0
    fi
    _ath_profile_job 'amg_aurora.zsh' '08:00:00' \
        "amg_aurora_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "${PROFILE_AMG_SIZE}" \
        "${AURORA_PROFILER_PROCS}" \
        "${PROFILE_BACKEND_THREADS}"
    _ath_profile_job 'amg.zsh' '08:00:00' \
        "amg_orig_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "${PROFILE_AMG_SIZE}" \
        "${AURORA_PROFILER_PROCS}"
}

function _ath_submit_minivite(){
    if [[ $RUN_PROFILE_MINIVITE != "true" ]]; then
        return 0
    fi
    _ath_profile_job 'minivite_aurora.zsh' '08:00:00' \
        "minivite_aurora_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "${PROFILE_MINIVITE_VERTICES}" \
        "${AURORA_PROFILER_PROCS}" \
        "${PROFILE_BACKEND_THREADS}"
    _ath_profile_job 'minivite.zsh' '08:00:00' \
        "minivite_orig_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "${PROFILE_MINIVITE_VERTICES}" \
        "${AURORA_PROFILER_PROCS}"
}

function _ath_submit_hpccg(){
    if [[ $RUN_PROFILE_HPCCG != "true" ]]; then
        return 0
    fi
    local SIZE=$(_ath_profile_param HPCCG_SIZE)
    # hpccg_aurora is excluded for now: its checkpoint/restore run fails (AFV Error 2)
    _ath_profile_job 'hpccg.zsh' '08:00:00' \
        "hpccg_orig_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "${SIZE}" \
        "${AURORA_PROFILER_PROCS}"
}

# The new benchmarks without checkpoint/restart run the baseline variant only
function _ath_submit_graph500(){
    if [[ $RUN_PROFILE_GRAPH500 != "true" ]]; then
        return 0
    fi
    _ath_profile_job 'graph500.zsh' '08:00:00' \
        "graph500_orig_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "$(_ath_profile_param GRAPH500_SIZE)" \
        "${AURORA_PROFILER_PROCS}"
}

function _ath_submit_miniweather(){
    if [[ $RUN_PROFILE_MINIWEATHER != "true" ]]; then
        return 0
    fi
    _ath_profile_job 'miniweather.zsh' '08:00:00' \
        "miniweather_orig_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "$(_ath_profile_param MINIWEATHER_SIZE)" \
        "${AURORA_PROFILER_PROCS}" \
        "$(_ath_profile_param MINIWEATHER_SIM_TIME)"
}

function _ath_submit_hpl(){
    if [[ $RUN_PROFILE_HPL != "true" ]]; then
        return 0
    fi
    _ath_profile_job 'hpl.zsh' '08:00:00' \
        "hpl_orig_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "$(_ath_profile_param HPL_SIZE)" \
        "${AURORA_PROFILER_PROCS}"
}

function _ath_submit_hpcg(){
    if [[ $RUN_PROFILE_HPCG != "true" ]]; then
        return 0
    fi
    _ath_profile_job 'hpcg.zsh' '08:00:00' \
        "hpcg_orig_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "$(_ath_profile_param HPCG_SIZE)" \
        "${AURORA_PROFILER_PROCS}" \
        "$(_ath_profile_param HPCG_SECONDS)"
}

function _ath_submit_lammps(){
    if [[ $RUN_PROFILE_LAMMPS != "true" ]]; then
        return 0
    fi
    _ath_profile_job 'lammps.zsh' '08:00:00' \
        "lammps_orig_${AURORA_PROFILER}" \
        '1' \
        "${AURORA_PROFILER_RUNS}" \
        "$(_ath_profile_param LAMMPS_SIZE)" \
        "${AURORA_PROFILER_PROCS}" \
        "$(_ath_profile_param LAMMPS_STEPS)"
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
    AURORA_PROFILER_RUNS=""
    source "${AURORA_SCRIPT_DIR}/profilers/${PROFILER}.zsh"
    # A profiler with no configurations runs once, untagged
    if (( ${#AURORA_PROFILER_CONFIGS} == 0 )); then
        AURORA_PROFILER_CONFIGS=("")
    fi
    # A profiler that does not declare a rank count uses the default
    : ${AURORA_PROFILER_PROCS:=$PROFILE_PROCS}
    # A profiler that does not declare a run count repeats each job once
    : ${AURORA_PROFILER_RUNS:=$PROFILE_N_RUNS}

    for CONFIG in "${AURORA_PROFILER_CONFIGS[@]}"; do
        export AURORA_PROFILER_CONFIG="${CONFIG}"
        _ath_submit_heatdis
        _ath_submit_lulesh
        _ath_submit_amg
        _ath_submit_minivite
        _ath_submit_hpccg
        _ath_submit_graph500
        _ath_submit_miniweather
        _ath_submit_hpl
        _ath_submit_hpcg
        _ath_submit_lammps
    done
done

unset AURORA_PROFILER AURORA_PROFILER_CONFIG AURORA_PROFILER_CONFIGS AURORA_PROFILER_PROCS AURORA_PROFILER_RUNS
