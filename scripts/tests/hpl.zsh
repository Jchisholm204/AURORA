#!/usr/bin/env zsh

# HPL Test (NO Checkpointing), problem size N with block size HPL_NB

# All scripts re-source the ENV
source ${AURORA_SCRIPT_DIR}/env.sh

local JOB_NAME=$1
local LOG_DIR="${AURORA_JOB_LOG_DIR:-${AURORA_LOG_DIR}/${JOB_NAME}}"
local TEST_NODES=$2
local N_RUNS=$4
local SIZE=$5
local PROCS=$6

# Block size for the LU factorization
local HPL_NB=64

echo "JOB: ${JOB_NAME}"
echo "LOG_DIR: ${LOG_DIR}"
echo "TEST_NODES: ${TEST_NODES}"
echo "N_RUNS: ${N_RUNS}"
echo "SIZE: ${SIZE}"
echo "PROCS: ${PROCS}"

# Process grid: P x Q as close to square as the rank count allows (P <= Q)
local GRID_P=1
local D
for (( D = 1; D * D <= PROCS; D++ )); do
    if (( PROCS % D == 0 )); then
        GRID_P=$D
    fi
done
local GRID_Q=$(( PROCS / GRID_P ))

local TMP_DIR=${AURORA_CLUSTER_TMP_DIR}/${JOB_NAME}_${SIZE}_${PROCS}_${N_RUNS}
local BUILD_DIR=${TMP_DIR}/build

function build_test_hpl(){
    mkdir -p "${BUILD_DIR}"
    ${AURORA_LAUNCH_DIR}/build.zsh \
        ${BUILD_DIR} \
        ${BUILD_DIR}
}

function write_hpl_dat(){
    # HPL reads HPL.dat from its working directory
    cat > HPL.dat <<HPLDAT
HPLinpack benchmark input file
AURORA ${JOB_NAME}
HPL.out      output file name (if any)
6            device out (6=stdout,7=stderr,file)
1            # of problems sizes (N)
${SIZE}         Ns
1            # of NBs
${HPL_NB}           NBs
0            PMAP process mapping (0=Row-,1=Column-major)
1            # of process grids (P x Q)
${GRID_P}            Ps
${GRID_Q}            Qs
16.0         threshold
1            # of panel fact
2            PFACTs (0=left, 1=Crout, 2=Right)
1            # of recursive stopping criterium
4            NBMINs (>= 1)
1            # of panels in recursion
2            NDIVs
1            # of recursive panel fact.
2            RFACTs (0=left, 1=Crout, 2=Right)
1            # of broadcast
0            BCASTs (0=1rg,1=1rM,2=2rg,3=2rM,4=Lng,5=LnM)
1            # of lookahead depth
0            DEPTHs (>=0)
2            SWAP (0=bin-exch,1=long,2=mix)
64           swapping threshold
0            L1 in (0=transposed,1=no-transposed) form
0            U  in (0=transposed,1=no-transposed) form
1            Equilibration (0=no,1=yes)
8            memory alignment in double (> 0)
HPLDAT
}

function run_test_hpl(){
    local ITERATION=$1
    local RUN_DIR="${TMP_DIR}/run_i${ITERATION}"
    mkdir -p "${RUN_DIR}"
    cd "${RUN_DIR}"
    write_hpl_dat

    echo "Starting HPL Test:"
    echo "ITERATION=$ITERATION"
    ath_launch_test \
        "${JOB_NAME}_p${PROCS}_i${ITERATION}_n${SIZE}" \
        "${LOG_DIR}" \
        "${BUILD_DIR}/tests/hpl" \
        "${TEST_NODES}" \
        ${PROCS} \
        "" \
        ""

    echo "Test Completed..."
}

echo 'Starting HPL Test:'
mkdir -p "${LOG_DIR}"
mkdir -p "${TMP_DIR}"
build_test_hpl

# Iterate over test conditions
for ((i = 0; i < $N_RUNS; i++)); do
    run_test_hpl "${i}"
done

echo "HPL Test Concluded"
