/**
 * @file aul_configuration.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF AtomicChat OpenCode
 * @brief
 * @version 0.3
 * @date Created: 2026-02-24
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "aul_configuration.h"

const aul_configuration_t AUL_CONFIG_DEFAULT = {
    .rank = 0,
    .opt_group_id = 0,
    .opt_group_size = -1,
    .persistent_path = "./checkpoints",
    .use_error_correction = false,
    .connection_mode = eAULCModeAuto,
    .opt_ip = NULL,
    .opt_hostname = NULL,
    .opt_log_file = NULL,
    .opt_AEL_configs = NULL,
    .opt_n_AEL_configs = 0,
    .opt_toml_config = NULL,
};
