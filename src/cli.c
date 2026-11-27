#include <cli.h>

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char *prog) {
    printf("Usage: %s [options]\n\n"
           "2D Explicit Heat Diffusion Solver (5-point stencil, OpenMP)\n"
           "Updates interior cells using: T_new = T + alpha * (N + S + E + W - 4*T),\n"
           "where alpha = diffusivity * dt / (h * h)  (stable for 0 < alpha <= 0.25).\n\n"
           "Grid dimensions:\n"
           "  --size <N>                   Square grid N x N (sets both rows X and cols Y; default: 1024)\n"
           "  --rows <X>                   Number of grid rows X (overrides --size)\n"
           "  --cols <Y>                   Number of grid columns Y (overrides --size)\n\n"
           "Simulation & physics:\n"
           "  --steps <K>                  Number of time steps to simulate (default: 1000)\n"
           "  --h <val>                    Spatial step / distance between adjacent cells (default: 1.0)\n"
           "  --dt <val>                   Duration of each time step (default: 0.1)\n"
           "  --diffusivity <val>          Thermal diffusivity kappa (default: 1.0)\n\n"
           "Initial & boundary temperatures:\n"
           "  --init <mode>                Initial temperature pattern (default: default)\n"
           "                                 default    : deterministic ((i*j) %% 39) * 2.5\n"
           "                                 hot_center : uniform background + hot central quarter\n"
           "                                 uniform    : constant background temperature everywhere\n"
           "  --boundary <val>             Fixed temperature along outer grid edges (default: 0.0)\n"
           "  --background <val>           Interior base temp for hot_center/uniform (default: 0.0)\n"
           "  --hot <val>                  Central hot-region temp for hot_center (default: 100.0)\n\n"
           "Execution & OpenMP:\n"
           "  --mode <serial|parallel>     Run serial or OpenMP parallel solver (default: parallel)\n"
           "  --threads <P>                OpenMP thread count (default: 1 serial, max threads parallel)\n"
           "  --schedule <kind>            OpenMP loop schedule: static | dynamic | guided (default: static)\n"
           "  --chunk <C>                  OpenMP schedule chunk size (default: 0 = runtime default)\n\n"
           "Validation & output:\n"
           "  --validate                   Compare against serial reference (e_inf <= 1e-10 + boundaries)\n"
           "  --csv                        Print single CSV line: mode,rows,cols,steps,threads,sched,chunk,init,time\n"
           "  --verbose                    Print full grid after every time step (for small debug grids)\n"
           "  -h, --help                   Show this help message\n\n"
           "Examples:\n"
           "  %s --size 64 --steps 100 --threads 4 --validate\n"
           "  %s --rows 40 --cols 80 --steps 200 --init hot_center --hot 100 --background 20\n",
           prog, prog, prog);
}

static int fail_arg(const char *opt, const char *detail) {
    fprintf(stderr, "Error: invalid %s%s\n", opt, detail ? detail : "");
    return -1;
}

static bool parse_size_arg(const char *s, size_t *out) {
    char *end = NULL;
    if (!s || *s == '\0' || *s == '-') return false;
    errno = 0;
    unsigned long long val = strtoull(s, &end, 10);
    if (errno != 0 || (end && *end != '\0')) return false;
    *out = (size_t)val;
    return true;
}

static bool parse_int_arg(const char *s, int *out) {
    char *end = NULL;
    if (!s || *s == '\0') return false;
    errno = 0;
    long val = strtol(s, &end, 10);
    if (errno != 0 || val < INT_MIN || val > INT_MAX || (end && *end != '\0')) return false;
    *out = (int)val;
    return true;
}

static bool parse_double_arg(const char *s, double *out) {
    char *end = NULL;
    if (!s || *s == '\0') return false;
    errno = 0;
    double val = strtod(s, &end);
    if (errno != 0 || !isfinite(val) || (end && *end != '\0')) return false;
    *out = val;
    return true;
}

const char *cli_schedule_name(omp_sched_t schedule) {
    switch (schedule) {
    case omp_sched_dynamic: return "dynamic";
    case omp_sched_guided:  return "guided";
    case omp_sched_static:
    default:                return "static";
    }
}

const char *cli_init_name(grid_init_mode_t mode) {
    switch (mode) {
    case GRID_INIT_HOT_CENTER: return "hot_center";
    case GRID_INIT_UNIFORM:    return "uniform";
    case GRID_INIT_DEFAULT:
    default:                   return "default";
    }
}

int cli_parse(int argc, char **argv, cli_config_t *cfg) {
    *cfg = (cli_config_t){
        .heat = {
            .x = 1024, .y = 1024, .K = 1000,
            .h = 1.0, .dt = 0.1, .diffusivity = 1.0,
            .boundary = 0.0, .init_mode = GRID_INIT_DEFAULT,
            .background = 0.0, .hot_value = 100.0, .verbose = false
        },
        .mode = MODE_PARALLEL,
        .threads = 1,
        .schedule = omp_sched_static,
        .chunk = 0,
        .validate = false,
        .csv = false
    };

    bool threads_set = false, rows_set = false, cols_set = false;

    #define NEED_VAL() do { if (++i >= argc) return fail_arg(arg, " (missing value)"); val = argv[i]; } while (0)

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        const char *val = NULL;

        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            print_usage(argv[0]);
            return 1;
        }
        if (strcmp(arg, "--validate") == 0) { cfg->validate = true; continue; }
        if (strcmp(arg, "--csv") == 0)      { cfg->csv = true; continue; }
        if (strcmp(arg, "--verbose") == 0)  { cfg->heat.verbose = true; continue; }

        if (strcmp(arg, "--size") == 0) {
            NEED_VAL();
            size_t n = 0;
            if (!parse_size_arg(val, &n) || n == 0) return fail_arg(arg, " value");
            if (!rows_set) cfg->heat.x = n;
            if (!cols_set) cfg->heat.y = n;
        } else if (strcmp(arg, "--rows") == 0) {
            NEED_VAL();
            if (!parse_size_arg(val, &cfg->heat.x) || cfg->heat.x == 0) return fail_arg(arg, " value");
            rows_set = true;
        } else if (strcmp(arg, "--cols") == 0) {
            NEED_VAL();
            if (!parse_size_arg(val, &cfg->heat.y) || cfg->heat.y == 0) return fail_arg(arg, " value");
            cols_set = true;
        } else if (strcmp(arg, "--steps") == 0) {
            NEED_VAL();
            if (!parse_size_arg(val, &cfg->heat.K)) return fail_arg(arg, " value");
        } else if (strcmp(arg, "--threads") == 0) {
            NEED_VAL();
            if (!parse_int_arg(val, &cfg->threads) || cfg->threads <= 0) return fail_arg(arg, " value");
            threads_set = true;
        } else if (strcmp(arg, "--mode") == 0) {
            NEED_VAL();
            if (strcmp(val, "parallel") == 0)    cfg->mode = MODE_PARALLEL;
            else if (strcmp(val, "serial") == 0) cfg->mode = MODE_SERIAL;
            else return fail_arg(arg, " (use serial or parallel)");
        } else if (strcmp(arg, "--schedule") == 0) {
            NEED_VAL();
            if (strcmp(val, "static") == 0)       cfg->schedule = omp_sched_static;
            else if (strcmp(val, "dynamic") == 0) cfg->schedule = omp_sched_dynamic;
            else if (strcmp(val, "guided") == 0)  cfg->schedule = omp_sched_guided;
            else return fail_arg(arg, " (use static, dynamic, or guided)");
        } else if (strcmp(arg, "--chunk") == 0) {
            NEED_VAL();
            if (!parse_int_arg(val, &cfg->chunk) || cfg->chunk < 0) return fail_arg(arg, " value");
        } else if (strcmp(arg, "--init") == 0) {
            NEED_VAL();
            if (strcmp(val, "default") == 0)         cfg->heat.init_mode = GRID_INIT_DEFAULT;
            else if (strcmp(val, "hot_center") == 0) cfg->heat.init_mode = GRID_INIT_HOT_CENTER;
            else if (strcmp(val, "uniform") == 0)    cfg->heat.init_mode = GRID_INIT_UNIFORM;
            else return fail_arg(arg, " (use default, hot_center, or uniform)");
        } else if (strcmp(arg, "--h") == 0) {
            NEED_VAL();
            if (!parse_double_arg(val, &cfg->heat.h) || cfg->heat.h <= 0.0) return fail_arg(arg, " value");
        } else if (strcmp(arg, "--dt") == 0) {
            NEED_VAL();
            if (!parse_double_arg(val, &cfg->heat.dt) || cfg->heat.dt < 0.0) return fail_arg(arg, " value");
        } else if (strcmp(arg, "--diffusivity") == 0) {
            NEED_VAL();
            if (!parse_double_arg(val, &cfg->heat.diffusivity) || cfg->heat.diffusivity < 0.0) return fail_arg(arg, " value");
        } else if (strcmp(arg, "--boundary") == 0) {
            NEED_VAL();
            if (!parse_double_arg(val, &cfg->heat.boundary)) return fail_arg(arg, " value");
        } else if (strcmp(arg, "--background") == 0) {
            NEED_VAL();
            if (!parse_double_arg(val, &cfg->heat.background)) return fail_arg(arg, " value");
        } else if (strcmp(arg, "--hot") == 0) {
            NEED_VAL();
            if (!parse_double_arg(val, &cfg->heat.hot_value)) return fail_arg(arg, " value");
        } else {
            return fail_arg(arg, " (unknown option)");
        }
    }

    #undef NEED_VAL

    if (cfg->heat.init_mode == GRID_INIT_UNIFORM && cfg->heat.boundary != cfg->heat.background) {
        return fail_arg("--init uniform", " (requires --boundary == --background)");
    }

    if (cfg->mode == MODE_SERIAL) {
        cfg->threads = 1;
    } else if (!threads_set) {
        cfg->threads = omp_get_max_threads();
    }

    double alpha = cfg->heat.diffusivity * cfg->heat.dt / (cfg->heat.h * cfg->heat.h);
    if (alpha > 0.25) {
        fprintf(stderr, "Warning: alpha = %.6f exceeds 2D stability limit 0.25\n", alpha);
    }

    return 0;
}
