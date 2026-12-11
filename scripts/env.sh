#!/usr/bin/env zsh


# -- BEGIN User Environment Variables -- 
#  Begin with '/' to set global directory, 
#   otherwise it is assumed to be a local directory
#   offset from the installation directory

AURORA_CLUSTER_NAME="odp0k"
AURORA_LOG_DIR="results/0.0.5"

# Include FLOPS_SP (single-precision flops) alongside FLOPS_DP (double-precision)
# This allows analysis of mixed-precision applications; DATA gives loads and stores
AURORA_LIKWID_GROUPS=(MEM FLOPS_DP FLOPS_SP CACHE TLB CPI BRANCH DATA BANDWIDTH ICACHE)

# -- END User Environment Variables -- 

function _ath_finddir_basedir(){
    # Helper function to find the base repository directory (pure)
    # Returns by echo, return value indicates git (0) or fallback (1)
    if [[ $(git rev-parse --is-inside-work-tree 2>/dev/null) == true ]]; then
        # Return through stdo (fd=1)
        printf "%s" "$(git rev-parse --show-toplevel)"
        return 0
    else
        # Compatibility layer for tarballs
        printf "WARNING: Git repository not detected.\n" >&2
        printf "Using: %s as the top level directory.\n" "$(pwd)" >&2
        # Return through stdo (fd=1)
        printf "%s" "$(pwd)"
        return 1
    fi
}

function _ath_finddir_abspath(){
    # Converts a relative (within this repo) or absolute path
    # to an absolute path. (pure)
    # Returns by echo, value indicates success (0) or failure (1)
    local DIR=$1
    if [[ $DIR[1] == "/" ]]; then
        local DIR=$DIR
    else
        local BASE_DIR="$(_ath_finddir_basedir 2>/dev/null)"
        local DIR="${BASE_DIR:-$(pwd)}/$DIR"
    fi

    echo "$DIR"

    if [[ ! -d $DIR ]]; then
        printf "Warning: Directory '%s' not found.\n" "$DIR" >&2
        return 1
    else
        return 0
    fi
}

function ath_setup_env(){
    # All AURORA paths declared here (impure)
    # Scripts ALWAYS use these paths rather than relative paths
    AURORA_TOP_DIR=$(_ath_finddir_basedir)
    if [[ $? -ne 0 ]]; then
        printf "Fallback: Using %s as the top level directory.\n" $AURORA_TOP_DIR >& 2
    fi

    AURORA_SCRIPT_DIR="${AURORA_TOP_DIR}/scripts"
    AURORA_TESTS_DIR="${AURORA_SCRIPT_DIR}/tests"
    AURORA_LAUNCH_DIR="${AURORA_SCRIPT_DIR}/launch"
    AURORA_CLUSTER_DIR="${AURORA_SCRIPT_DIR}/clusters/${AURORA_CLUSTER_NAME}"
    AURORA_LOG_DIR=$(_ath_finddir_abspath "$AURORA_LOG_DIR")
    mkdir -p $AURORA_LOG_DIR
    if [[ $? -ne 0 ]]; then
        printf "Warning: Invalid Logging Directory.\n" >& 2
    fi
    AURORA_EXPORT_LIST=(
        # Testing Harness Exports
        'AURORA_TOP_DIR'
        'AURORA_SCRIPT_DIR'
        'AURORA_TESTS_DIR'
        'AURORA_LAUNCH_DIR'
        'AURORA_CLUSTER_DIR'
        'AURORA_LOG_DIR'
        # Platform Exports
        'AURORA_LAUNCH_PLATFORM'
        # SSH Exports
        'AURORA_SSH_USER'
        'AURORA_SSH_OPTS'
        'AURORA_REMOTE_ENV'
        # Slurm Exports
        'SBATCH_PARTITION'
        'SLURM_PARTITION'
        # Cluster Exports
        'AURORA_CLUSTER_NODES'
        'AURORA_CLUSTER_NODES_STR'
        'AURORA_CLUSTER_TEST_NODES'
        'AURORA_CLUSTER_BACKEND_NODES'
        'AURORA_CLUSTER_CHECKPOINT_DIR'
        'AURORA_CLUSTER_TMP_DIR'
    )

    for EXPORT in ${AURORA_EXPORT_LIST}; do
        export ${EXPORT}
    done
    export AURORA_EXPORT_LIST

    source ${AURORA_LAUNCH_DIR}/launch_test.zsh
}

function ath_verify_cluster_config(){
    # Verifies that the cluster configuration contains the correct scripts
    # (impure) $1 - Cluster Name
    local CLUSTER_NAME=$1
    local CLUSTER_DIR="${AURORA_SCRIPT_DIR}/clusters/${CLUSTER_NAME}"
    if [[ ! -d $CLUSTER_DIR ]]; then
        printf "Error: Cluster Directory Not Found\n" >&2
        printf "Cluster Directory must contain cluster configuration scripts.\n" >&2
        return 1
    fi

    if [[ ! -f "$CLUSTER_DIR/env.sh" ]]; then
        printf "Error: Cluster ENV script not found\n" >&2
        return 2
    fi
    if [[ ! -f "$CLUSTER_DIR/launch_config.sh" ]]; then
        printf "Error: Cluster Launch Configuration script not found\n" >&2
        return 3
    fi

    return 0
}

function ath_source_cluster_config(){
    local CLUSTER_NAME=$1
    local CLUSTER_DIR="${AURORA_SCRIPT_DIR}/clusters/${CLUSTER_NAME}"
    if ath_verify_cluster_config "$CLUSTER_NAME"; then
        # Source Launch Configuration
        source $AURORA_CLUSTER_DIR/launch_config.sh

        # Verify the launch platform is valid
        case "$AURORA_LAUNCH_PLATFORM" in
            host|slurm|ssh|none) ;;
            *)
                printf "Error: AURORA_LAUNCH_PLATFORM must be in ('host', 'slurm', 'ssh', 'none')\n" >&2
                return 4
                ;;
        esac
        # Remote backend launches require a client,backend node pair
        if [[ "$AURORA_LAUNCH_PLATFORM" == "slurm" || "$AURORA_LAUNCH_PLATFORM" == "ssh" ]]; then
            # Check if we have multi-node setup (comma-separated entries)
            local first_node="${AURORA_CLUSTER_NODES[0]}"
            if [[ "${#AURORA_CLUSTER_NODES[@]}" -gt 1 ]] || [[ ! "$first_node" == *,* ]]; then
                printf "Error: %s launch requires 'client,backend' node entries\n" \
                    "$AURORA_LAUNCH_PLATFORM" >&2
                return 5
            fi
        fi

        # Must compress the array into a string to share across scripts
        export AURORA_CLUSTER_NODES_STR="${(j: :)AURORA_CLUSTER_NODES}"
        # Seperate the lists for easy access in tests
        # -> Platform Details (arrays in CSV format)
        export AURORA_CLUSTER_BACKEND_NODES=${(j:,:)AURORA_CLUSTER_NODES#*,}
        export AURORA_CLUSTER_TEST_NODES=${(j:,:)AURORA_CLUSTER_NODES%%,*}
    else
        printf "Error: Cluster configuration invalid.\n"
    fi
}

ath_setup_env
if ath_verify_cluster_config $AURORA_CLUSTER_NAME; then
    ath_source_cluster_config $AURORA_CLUSTER_NAME
fi

