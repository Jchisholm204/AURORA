#!/usr/bin/env zsh

# Profiler: mpiP
# Sourced by run_profilers.sh: declares the rank count, no configurations
# Sourced by launchers: ath_profiler_wrap
#
# mpiP is an MPI profiling layer, not a wrapper command: the library is loaded
# with LD_PRELOAD and intercepts every MPI call. At MPI_Finalize rank 0 merges
# the statistics of every task and writes one report into the run's trace
# directory, named <app>.<ranks>.<pid>.<report>.mpiP by mpiP itself.

# MPI collectives need more than one rank to be worth measuring
: ${AURORA_PROFILER_PROCS:=4}
# Stack traceback depth; 1 records only the immediate caller of each MPI call
: ${AURORA_MPIP_STACK_DEPTH:=2}

function ath_profiler_wrap(){
    # Prints the command prefix placed before the test executable
    # $1 - Trace directory for this job
    local ATH_TRACE_DIR=$1
    local ATH_MPIP_LIB="${MPIP_HOME}/lib/libmpiP.so"
    if [[ ! -f "${ATH_MPIP_LIB}" ]]; then
        printf "Error: mpiP library not found (MPIP_HOME='%s')\n" "${MPIP_HOME}" >&2
        return 1
    fi
    # mpiP does not create its output directory, and falls back to stdout
    mkdir -p "${ATH_TRACE_DIR}" || return 1
    # Preload only the application, not mpirun and its daemons; keep any
    # LD_PRELOAD the cluster environment already uses. The launcher word-splits
    # this command, so the MPIP options are joined with the commas mpiP accepts
    # rather than with spaces.
    printf "env LD_PRELOAD=%s MPIP=-f%s,-k%s" \
        "${LD_PRELOAD:+${LD_PRELOAD}:}${ATH_MPIP_LIB}" \
        "${ATH_TRACE_DIR}" \
        "${AURORA_MPIP_STACK_DEPTH}"
}
