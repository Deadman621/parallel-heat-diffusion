#pragma once

#include <heat.h>
#include <omp.h>
#include <stdbool.h>

typedef enum RunMode {
    MODE_PARALLEL = 0,
    MODE_SERIAL
} run_mode_t;

typedef struct CliConfig {
    heat_t heat;
    run_mode_t mode;
    int threads;
    omp_sched_t schedule;
    int chunk;
    bool validate;
    bool csv;
} cli_config_t;

/*
 * Parses CLI arguments into cfg (populating defaults first).
 * Returns:
 *   0  on success (ready to run)
 *   1  when --help / -h was printed (exit cleanly with 0)
 *  -1  on invalid arguments (error already printed to stderr)
 */
int cli_parse(int argc, char **argv, cli_config_t *cfg);
const char *cli_schedule_name(omp_sched_t schedule);
const char *cli_init_name(grid_init_mode_t mode);
