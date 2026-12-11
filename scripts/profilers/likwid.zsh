#!/usr/bin/env zsh

# Profiler: LIKWID
# Sourced by run_profilers.sh: fills AURORA_PROFILER_CONFIGS with the hardware groups
# Sourced by launchers: ath_profiler_wrap
# Run directly as the per-rank shim: zsh likwid.zsh --rank-shim <trace_dir> -- <app> <args>
#
# Counts one hardware performance group over the whole run for each rank, on
# that rank's slice of the core pool. LIKWID writes its CSV report to a file
# per group (raw events and derived metrics, one column per hardware thread):
#   <trace_dir>/rank<N>/<GROUP>.csv

# Hardware performance groups to count, one profiled run each
#   FLOPS_DP / FLOPS_SP  double and single precision floating point
#   BRANCH               branch instructions and mispredictions
#   DATA                 loads and stores (load to store ratio)
#   MEM, CACHE, TLB, CPI memory traffic, cache, TLB and cycle breakdowns
#   BANDWIDTH            DRAM channel events sampled over time (mean, median, peak bandwidth)
if [[ -z "${AURORA_LIKWID_GROUPS[*]}" ]]; then
    AURORA_LIKWID_GROUPS=(MEM FLOPS_DP FLOPS_SP CACHE TLB CPI BRANCH DATA BANDWIDTH)
fi
AURORA_PROFILER_CONFIGS=("${AURORA_LIKWID_GROUPS[@]}")

# Hardware performance group to count, and the core pool to split between ranks
: ${AURORA_LIKWID_GROUP:=${AURORA_PROFILER_CONFIG:-MEM}}
# Core pool, split between the ranks by the shim; must hold at least one core
# per rank (LULESH runs 8 ranks, the other benchmarks run 4)
: ${AURORA_LIKWID_CORES:=0-7}

# One process per counted core, split out of the core pool by the rank shim
: ${AURORA_PROFILER_PROCS:=4}
# Repeated runs per hardware group; likwid_collect.py averages them
: ${AURORA_LIKWID_RUNS:=3}
AURORA_PROFILER_RUNS=${AURORA_LIKWID_RUNS}

function _ath_likwid_core_list(){
    # Expands a LIKWID core list such as "0-3,8-11" into one core per line
    local spec=$1 part first last core
    for part in ${(s:,:)spec}; do
        if [[ $part == *-* ]]; then
            first=${part%-*}
            last=${part#*-}
            for ((core = first; core <= last; core++)); do
                print -r -- "${core}"
            done
        else
            print -r -- "${part}"
        fi
    done
}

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
    # Counts one MPI rank with likwid-perfctr, writing its CSV report
    # $1 - Trace directory for this job, then "--", then the application and its args
    local ATH_TRACE_DIR=$1
    shift
    if [[ "$1" == "--" ]]; then
        shift
    fi
    local ATH_RANK=${OMPI_COMM_WORLD_RANK:-${PMI_RANK:-0}}
    local ATH_NRANKS=${OMPI_COMM_WORLD_SIZE:-${PMI_SIZE:-1}}
    # DRAM channel counters are per socket and can be held by one process only.
    # Rank 0 counts them for the whole socket; the other ranks run unmeasured.
    if [[ "${AURORA_LIKWID_GROUP}" == (MEM|BANDWIDTH) && "${ATH_RANK}" != "0" ]]; then
        exec "$@"
    fi
    local -a ATH_CORE_POOL=(${(f)"$(_ath_likwid_core_list ${AURORA_LIKWID_CORES})"})
    local ATH_POOL=${#ATH_CORE_POOL}
    if (( ATH_NRANKS > ATH_POOL )); then
        printf "Error: LIKWID needs one core per rank (ranks=%d cores=%d); widen AURORA_LIKWID_CORES\n" \
            "${ATH_NRANKS}" "${ATH_POOL}" >&2
        return 1
    fi
    # Each rank counts its own slice of the pool, so no two ranks open the same
    # counters. With one rank this is the whole pool.
    local ATH_BASE=$(( ATH_POOL / ATH_NRANKS ))
    local ATH_REM=$(( ATH_POOL % ATH_NRANKS ))
    local ATH_COUNT=$(( ATH_BASE + (ATH_RANK < ATH_REM ? 1 : 0) ))
    local ATH_START=$(( ATH_RANK * ATH_BASE + (ATH_RANK < ATH_REM ? ATH_RANK : ATH_REM) ))
    local ATH_CORES=${(j:,:)ATH_CORE_POOL[$((ATH_START + 1)),$((ATH_START + ATH_COUNT))]}

    # Threads for OpenMP applications (miniVite); defaults to this rank's cores
    export OMP_NUM_THREADS="${AURORA_LIKWID_THREADS:-${ATH_COUNT}}"
    local ATH_RANK_DIR="${ATH_TRACE_DIR}/rank${ATH_RANK}"
    mkdir -p "${ATH_RANK_DIR}" || return 1
    if [[ "${AURORA_LIKWID_GROUP}" == "BANDWIDTH" ]]; then
        # Timeline mode writes rows to stderr and cannot write a file. The DRAM
        # channel events are counted per interval; the collector keeps only the rows
        # that match the recorded header.
        # LIKWID prints the column header to stdout, which the application owns,
        # so the header is recorded from a trivial run with the same events and cores.
        likwid-perfctr -f -C "${ATH_CORES}" \
            -g "DRAM_CHANNEL_0:DFC0,DRAM_CHANNEL_1:DFC1" \
            -t "${AURORA_LIKWID_INTERVAL:-100ms}" -O -- /bin/true 2>&1 \
            | grep -E '^# (HWThreads|GID)' > "${ATH_RANK_DIR}/BANDWIDTH_header.txt"
        exec 2>"${ATH_RANK_DIR}/BANDWIDTH_timeline.txt"
        exec likwid-perfctr -f -C "${ATH_CORES}" \
            -g "DRAM_CHANNEL_0:DFC0,DRAM_CHANNEL_1:DFC1" \
            -t "${AURORA_LIKWID_INTERVAL:-100ms}" -O \
            -- "$@"
    fi
    exec likwid-perfctr -f -C "${ATH_CORES}" \
        -g "${AURORA_LIKWID_GROUP}" \
        -O -o "${ATH_RANK_DIR}/${AURORA_LIKWID_GROUP}.csv" \
        -- "$@"
}

if [[ $ZSH_EVAL_CONTEXT == toplevel ]]; then
    shift
    ath_profiler_rank_shim "$@"
fi
