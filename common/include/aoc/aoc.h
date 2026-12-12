/**
 * @file aoc.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AURORA Operating Configuration: all high-level client-server
 *        configuration for a client connection
 * @version 0.2
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#ifndef _AOC_H_
#define _AOC_H_

#include "aoc_connection.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Overridable compile-time constants
#ifndef BIT
#define BIT(x) ((1) << (x))
#endif

#ifndef AOC_MAX_CLIENTS
#define AOC_MAX_CLIENTS 256
#endif

// Compiled-in defaults, used when a configuration option is omitted (or set
// to its *_NULL value). Override at compile time with -D<name>=<value>.
#ifndef AOC_WATCHDOG_INTERVAL_DEFAULT
#define AOC_WATCHDOG_INTERVAL_DEFAULT 10
#endif
#ifndef AOC_WATCHDOG_RETRIES_DEFAULT
#define AOC_WATCHDOG_RETRIES_DEFAULT 2
#endif
#ifndef eAOC_LOG_LEVEL_DEFAULT
#define eAOC_LOG_LEVEL_DEFAULT eAOC_LOG_LEVEL_INFO
#endif
#ifndef eAOC_CKPTSTRAT_DEFAULT
#define eAOC_CKPTSTRAT_DEFAULT eAOC_CKPTSTRAT_FULL
#endif
#ifndef eAOC_MEMSTRAT_DEFAULT
#define eAOC_MEMSTRAT_DEFAULT eAOC_MEMSTRAT_ALL
#endif
#ifndef eAOC_RESTORESTRAT_DEFAULT
#define eAOC_RESTORESTRAT_DEFAULT eAOC_RESTORESTRAT_LOCAL
#endif

enum aurora_operating_configuration_error_e {
    eAOC_OK = 0,

    // Caller errors
    eAOC_ERR_NULL = BIT(0),

    // Configuration load errors
    eAOC_ERR_FILE = BIT(1),

    // Informational: the getter returned a compiled-in default because the
    // configured value was its *_NULL option
    eAOC_WARN_DEFAULT = BIT(2),
};

enum aurora_operating_configuration_log_level_e {
    // Unset: getters resolve to eAOC_LOG_LEVEL_DEFAULT
    eAOC_LOG_LEVEL_UNSET = 0,
    eAOC_LOG_LEVEL_TRACE,
    eAOC_LOG_LEVEL_DEBUG,
    eAOC_LOG_LEVEL_INFO,
    eAOC_LOG_LEVEL_WARN,
    eAOC_LOG_LEVEL_ERROR,
    eAOC_LOG_LEVEL_FATAL,
};

enum aurora_operating_configuration_ckptstrat_e {
    // Unset: getters resolve to eAOC_CKPTSTRAT_DEFAULT
    eAOC_CKPTSTRAT_NULL = 0,
    eAOC_CKPTSTRAT_FULL,
    eAOC_CKPTSTRAT_INCREMENTAL,
};

enum aurora_operating_configuration_memstrat_e {
    // Unset: getters resolve to eAOC_MEMSTRAT_DEFAULT
    eAOC_MEMSTRAT_NULL = 0,
    eAOC_MEMSTRAT_ALL,
    eAOC_MEMSTRAT_POOL,
};

enum aurora_operating_configuration_restorestrat_e {
    // Unset: getters resolve to eAOC_RESTORESTRAT_DEFAULT
    eAOC_RESTORESTRAT_NULL = 0,
    eAOC_RESTORESTRAT_LOCAL,
    eAOC_RESTORESTRAT_REMOTE,
};

typedef enum aurora_operating_configuration_error_e eAOC_error;
typedef enum aurora_operating_configuration_log_level_e eAOC_log_level;
typedef enum aurora_operating_configuration_ckptstrat_e eAOC_ckptstrat;
typedef enum aurora_operating_configuration_memstrat_e eAOC_memstrat;
typedef enum aurora_operating_configuration_restorestrat_e
    eAOC_restorestrat;

struct aurora_operating_configuration
#ifdef AOC_INTERNAL
{
    uint64_t rank;
    uint64_t group_id;
    uint64_t group_size;

    int watchdog_interval;
    int watchdog_retries;

    bool auto_launch;
    bool auto_discover;

    eAOC_ckptstrat ckpt_strategy;
    eAOC_memstrat mem_strategy;
    eAOC_restorestrat restore_strategy;

    eAOC_log_level print_level;
    eAOC_log_level file_level;

    size_t n_log_clients;

    // Block-relative offsets of the trailing strings (0 = unset). Stored so a
    // received block can re-materialize its pointers with aoc_ptr_init.
    uint32_t persistent_path_offset;
    uint32_t log_file_dir_offset;

    // Embedded connection data; the pointers below reference inside this
    // single block (log_clients array, then the strings)
    aoc_connection_t are;
    char *persistent_path;
    char *log_file_dir;
    aoc_connection_t *log_clients;
}
#endif
;

typedef struct aurora_operating_configuration aoc_hndl;

/**
 * @brief Create an AOC instance from configuration supplied in code.
 *
 * The instance is one contiguous block: safe to copy or send over the network
 * without packing. Free only with aoc_destroy_instance.
 *
 * @param rank Client MPI rank (0 for non-MPI programs)
 * @param group_id Unique job group ID (typically the SLURM job ID)
 * @param group_size Number of ranks in the group (minimum 1)
 * @param persistent_path Path for persistent checkpoints and metadata
 *        (required)
 * @param watchdog_interval Seconds between server liveliness checks
 *        (0 disables the watchdog; < 0 selects the compiled default)
 * @param watchdog_retries Retries before declaring a client dead
 *        (< 0 selects the compiled default)
 * @param auto_are_launch Attempt to launch the ARE on the backend
 * @param auto_are_discover Automatically find and connect to the ARE
 * @param opt_remote_engine_connection ARE connection details; ignore when
 *        auto-discovering
 * @param log_file_path Log output file path, or NULL
 * @param print Console logging level (UNSET selects the default)
 * @param file File logging level (UNSET selects the default)
 * @param log_clients External logger connection list (may be NULL when
 *        n_log_clients is 0)
 * @param n_log_clients Number of external loggers (clamped to
 *        AOC_MAX_CLIENTS)
 * @param default_checkpoint_strategy NULL selects the compiled default
 * @param default_memory_strategy NULL selects the compiled default
 * @param default_restore_strategy NULL selects the compiled default
 * @return AOC handle, or NULL on invalid input or allocation failure
 */
extern aoc_hndl *aoc_create_instance(
    uint64_t rank, uint64_t group_id, uint64_t group_size,
    char *persistent_path, int watchdog_interval, int watchdog_retries,
    bool auto_are_launch, bool auto_are_discover,
    aoc_connection_t opt_remote_engine_connection, char *log_file_path,
    eAOC_log_level print, eAOC_log_level file, aoc_connection_t *log_clients,
    size_t n_log_clients, eAOC_ckptstrat default_checkpoint_strategy,
    eAOC_memstrat default_memory_strategy,
    eAOC_restorestrat default_restore_strategy);

/**
 * @brief Create an AOC instance by loading a TOML configuration file.
 *
 * Options missing from the file take compiled defaults. The file must define
 * checkpointing.persistent_path. An explicit remote_engine hostname or ip
 * that fails to resolve falls back to auto discovery when it is enabled (the
 * default); with auto discovery disabled, the load fails.
 *
 * @param toml_path Path of the TOML configuration file (required)
 * @param rank Client MPI rank (0 for non-MPI programs)
 * @param group_id Unique job group ID (typically the SLURM job ID)
 * @param group_size Number of ranks in the group (minimum 1)
 * @return AOC handle, or NULL on load, parse, or allocation failure
 */
extern aoc_hndl *aoc_load_instance(char *toml_path, uint64_t rank,
                                   uint64_t group_id, uint64_t group_size);

/**
 * @brief Free an AOC instance and NULL the caller's pointer.
 *
 * @param ppConfig Pointer to the AOC handle pointer
 */
extern void aoc_destroy_instance(aoc_hndl **ppConfig);

/**
 * @brief Get the block size of an initialized AOC instance.
 *
 * Can be used for copying the instance or sending it over the network.
 */
extern size_t aoc_instance_size(aoc_hndl *pHndl);

/**
 * @brief Re-materialize the internal pointers of a received AOC block
 * (receive side of a network transfer). The block head is returned unchanged.
 *
 * @param ptr Raw block pointer (head of a buffer of at least size bytes)
 * @param size Size of the received buffer in bytes; the block's offsets and
 * client count are validated against it
 * @return AOC handle with correctly configured internal pointers, or NULL
 * if the block is too small or internally inconsistent
 */
extern aoc_hndl *aoc_ptr_init(void *ptr, size_t size);

/** @brief Get the client MPI rank (0 for non-MPI programs) */
extern uint64_t aoc_get_rank(const aoc_hndl *pConfig);

/** @brief Get the group ID for this job instance */
extern uint64_t aoc_get_group_id(const aoc_hndl *pConfig);

/** @brief Get the number of ranks within the group (minimum 1) */
extern uint64_t aoc_get_group_size(const aoc_hndl *pConfig);

/**
 * @brief Get the path for persistent checkpoints and metadata.
 *
 * @return Read-only pointer into the instance block (do not free), or NULL
 * for a NULL handle
 */
extern const char *aoc_get_persistent_path(const aoc_hndl *pConfig);

/** @brief Get the watchdog interval in seconds (0 disables the watchdog) */
extern int aoc_get_watchdog_interval(const aoc_hndl *pConfig);

/** @brief Get the number of watchdog retries before declaring a client dead */
extern int aoc_get_watchdog_retries(const aoc_hndl *pConfig);

/** @brief Get the auto-launch configuration of the ARE */
extern bool aoc_get_auto_launch(const aoc_hndl *pConfig);

/** @brief Get the auto-discovery configuration of the ARE */
extern bool aoc_get_auto_discovery(const aoc_hndl *pConfig);

/**
 * @brief Get the ARE connection information.
 *
 * @return Read-only pointer into the instance block (do not free), or NULL
 * when auto-discovery is enabled without a configured connection
 */
extern const aoc_connection_t *aoc_get_are(const aoc_hndl *pConfig);

/**
 * @brief Get the external logger connection list.
 *
 * @return Read-only pointer into the instance block (do not free), or NULL
 * when no loggers are configured
 */
extern const aoc_connection_t *aoc_get_logging_clients(const aoc_hndl *pConfig);

/** @brief Get the number of external loggers */
extern size_t aoc_get_logging_clients_size(const aoc_hndl *pConfig);

/**
 * @brief Get the client's preferred checkpoint strategy.
 *
 * @return eAOC_OK, or eAOC_WARN_DEFAULT when the compiled default was
 * returned because eAOC_CKPTSTRAT_NULL was configured; eAOC_ERR_NULL on a
 * NULL parameter
 */
extern eAOC_error aoc_get_checkpoint_strategy(const aoc_hndl *pConfig,
                                              eAOC_ckptstrat *out_strategy);

/**
 * @brief Get the default memory strategy.
 *
 * @return eAOC_OK, or eAOC_WARN_DEFAULT when the compiled default was
 * returned; eAOC_ERR_NULL on a NULL parameter
 */
extern eAOC_error aoc_get_memory_strategy(const aoc_hndl *pConfig,
                                          eAOC_memstrat *out_strategy);

/**
 * @brief Get the default restore strategy.
 *
 * @return eAOC_OK, or eAOC_WARN_DEFAULT when the compiled default was
 * returned; eAOC_ERR_NULL on a NULL parameter
 */
extern eAOC_error aoc_get_restore_strategy(const aoc_hndl *pConfig,
                                           eAOC_restorestrat *out_strategy);

/**
 * @brief Get the console logging level.
 *
 * @return eAOC_OK, or eAOC_ERR_NULL on a NULL parameter
 */
extern eAOC_error aoc_get_print_level(const aoc_hndl *pConfig,
                                      eAOC_log_level *out_level);

/**
 * @brief Get the file logging level.
 *
 * @return eAOC_OK, or eAOC_ERR_NULL on a NULL parameter
 */
extern eAOC_error aoc_get_file_level(const aoc_hndl *pConfig,
                                     eAOC_log_level *out_level);

/**
 * @brief Get the path to the log output directory.
 *
 * @param out_dir Set to the read-only directory pointer (may be NULL when
 * not configured)
 * @return eAOC_OK, or eAOC_ERR_NULL on a NULL parameter
 */
extern eAOC_error aoc_get_log_file_dir(const aoc_hndl *pConfig,
                                       char **out_dir);

#endif // _AOC_H_
