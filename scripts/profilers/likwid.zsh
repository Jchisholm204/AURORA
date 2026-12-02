#!/usr/bin/env zsh

# Profiler: LIKWID
# Sourced by run_profilers.sh: fills AURORA_PROFILER_CONFIGS with the hardware groups
# Sourced by launchers: ath_profiler_wrap
# Run directly as the per-rank shim: zsh likwid.zsh --rank-shim <trace_dir> -- <app> <args>
#
# Counts one hardware performance group over time for each rank. LIKWID writes the
# timeline rows to stderr (mixed with application output) and the column header to
# stdout, so the shim records the header separately and captures the rows into
# timeline_<group>.txt in the rank directory.

# Hardware performance groups to count, one profiled run each
if [[ -z "${AURORA_LIKWID_GROUPS[*]}" ]]; then
    AURORA_LIKWID_GROUPS=(MEM FLOPS_DP CACHE TLB CPI BRANCH)
fi
AURORA_PROFILER_CONFIGS=("${AURORA_LIKWID_GROUPS[@]}")

# Hardware performance group, cores to count on, and timeline interval
: ${AURORA_LIKWID_GROUP:=${AURORA_PROFILER_CONFIG:-MEM}}
: ${AURORA_LIKWID_CORES:=0-3}
: ${AURORA_LIKWID_INTERVAL:=200ms}

function _ath_likwid_core_count(){
    # Number of CPUs in a LIKWID core list such as "0", "0-3" or "0-3,8-11"
    local spec=$1 part first last count=0
    for part in ${(s:,:)spec}; do
        if [[ $part == *-* ]]; then
            first=${part%-*}
            last=${part#*-}
            count=$(( count + last - first + 1 ))
        else
            count=$(( count + 1 ))
        fi
    done
    print $count
}

# Threads for OpenMP applications (miniVite); defaults to the counted core count
: ${AURORA_LIKWID_THREADS:=$(_ath_likwid_core_count ${AURORA_LIKWID_CORES})}

function ath_profiler_wrap(){
    # Prints the command prefix placed before the test executable
    # $1 - Trace directory for this job
    local ATH_TRACE_DIR=$1
    if ! command -v likwid-perfctr >/dev/null 2>&1; then
        printf "Error: likwid-perfctr not found (load the likwid module)\n" >&2
        return 1
    fi
    mkdir -p "${ATH_TRACE_DIR}" || return 1
    printf "zsh %s/profilers/likwid.zsh --rank-shim %s --" "${AURORA_SCRIPT_DIR}" "${ATH_TRACE_DIR}"
}

function ath_profiler_rank_shim(){
    # Counts one MPI rank with likwid-perfctr, recording its timeline
    # $1 - Trace directory for this job, then "--", then the application and its args
    local ATH_TRACE_DIR=$1
    shift
    if [[ "$1" == "--" ]]; then
        shift
    fi
    export OMP_NUM_THREADS="${AURORA_LIKWID_THREADS}"
    local ATH_RANK=${OMPI_COMM_WORLD_RANK:-${PMI_RANK:-0}}
    local ATH_RANK_DIR="${ATH_TRACE_DIR}/rank${ATH_RANK}"
    mkdir -p "${ATH_RANK_DIR}" || return 1
    # LIKWID prints the column header to stdout, so record it from a trivial run
    likwid-perfctr -C "${AURORA_LIKWID_CORES}" -g "${AURORA_LIKWID_GROUP}" \
        -t "${AURORA_LIKWID_INTERVAL}" -- /bin/true 2>&1 \
        | grep '^# GID' > "${ATH_RANK_DIR}/timeline_${AURORA_LIKWID_GROUP}.header"
    # Timeline rows repeat each metric per counted CPU, in this order
    print -r -- "${AURORA_LIKWID_CORES}" \
        > "${ATH_RANK_DIR}/timeline_${AURORA_LIKWID_GROUP}.cores"
    exec 2>"${ATH_RANK_DIR}/timeline_${AURORA_LIKWID_GROUP}.txt"
    exec likwid-perfctr -C "${AURORA_LIKWID_CORES}" \
        -g "${AURORA_LIKWID_GROUP}" \
        -t "${AURORA_LIKWID_INTERVAL}" \
        -- "$@"
}

if [[ $ZSH_EVAL_CONTEXT == toplevel ]]; then
    shift
    ath_profiler_rank_shim "$@"
fi
