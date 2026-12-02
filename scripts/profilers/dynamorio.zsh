#!/usr/bin/env zsh

# Profiler: DynamoRIO
# Sourced by launchers: ath_profiler_wrap
# Run directly as the per-rank shim: zsh dynamorio.zsh --rank-shim <trace_dir> -- <app> <args>
#
# The page_timeline client (profilers/dynamorio_client) writes per-page access counts
# over time chunks and reuse-interval histograms for each thread of each rank.

# Memory references per time chunk, log2 of the page size (12 = 4 KiB pages)
: ${AURORA_DR_CHUNK_REFS:=1000000}
: ${AURORA_DR_PAGE_SHIFT:=12}

# DynamoRIO instruments every instruction, so one rank is enough to capture the
# access pattern; extra ranks mostly repeat it at a large cost in run time.
: ${AURORA_PROFILER_PROCS:=1}

AURORA_DR_CLIENT_SRC="${AURORA_SCRIPT_DIR}/profilers/dynamorio_client"
AURORA_DR_CLIENT_BUILD="${AURORA_CLUSTER_TMP_DIR}/profilers/dynamorio_client"
AURORA_DR_CLIENT_LIB="${AURORA_DR_CLIENT_BUILD}/libpage_timeline.so"

function ath_profiler_build(){
    # Builds the client against the DynamoRIO install if it is missing
    if [[ -f "${AURORA_DR_CLIENT_LIB}" ]]; then
        return 0
    fi
    mkdir -p "${AURORA_DR_CLIENT_BUILD}" || return 1
    cmake -S "${AURORA_DR_CLIENT_SRC}" -B "${AURORA_DR_CLIENT_BUILD}" \
        -DDynamoRIO_DIR="${DYNAMORIO_HOME}/cmake" >&2 || return 1
    cmake --build "${AURORA_DR_CLIENT_BUILD}" >&2 || return 1
}

function ath_profiler_wrap(){
    # Prints the command prefix placed before the test executable
    # $1 - Trace directory for this job
    local ATH_TRACE_DIR=$1
    if [[ ! -x "${DYNAMORIO_HOME}/bin64/drrun" ]]; then
        printf "Error: DynamoRIO drrun not found (DYNAMORIO_HOME='%s')\n" "${DYNAMORIO_HOME}" >&2
        return 1
    fi
    ath_profiler_build || {
        printf "Error: DynamoRIO client build failed (%s)\n" "${AURORA_DR_CLIENT_SRC}" >&2
        return 1
    }
    mkdir -p "${ATH_TRACE_DIR}" || return 1
    printf "zsh %s/profilers/dynamorio.zsh --rank-shim %s --" "${AURORA_SCRIPT_DIR}" "${ATH_TRACE_DIR}"
}

function ath_profiler_rank_shim(){
    # Runs one MPI rank under drrun with the page_timeline client
    # $1 - Trace directory for this job, then "--", then the application and its args
    local ATH_TRACE_DIR=$1
    shift
    if [[ "$1" == "--" ]]; then
        shift
    fi
    local ATH_RANK=${OMPI_COMM_WORLD_RANK:-${PMI_RANK:-0}}
    local ATH_RANK_DIR="${ATH_TRACE_DIR}/rank${ATH_RANK}"
    mkdir -p "${ATH_RANK_DIR}" || return 1
    exec "${DYNAMORIO_HOME}/bin64/drrun" -c "${AURORA_DR_CLIENT_LIB}" \
        -outdir "${ATH_RANK_DIR}" \
        -chunk_refs "${AURORA_DR_CHUNK_REFS}" \
        -page_shift "${AURORA_DR_PAGE_SHIFT}" \
        -- "$@"
}

if [[ $ZSH_EVAL_CONTEXT == toplevel ]]; then
    shift
    ath_profiler_rank_shim "$@"
fi
