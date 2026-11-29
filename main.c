#include <cli.h>
#include <heat.h>
#include <timer.h>
#include <validation.h>

#include <omp.h>
#include <stdio.h>

static void print_grid_err(void) {
    char msg[100];
    grid_error(msg, sizeof(msg), GRID_ERROR_CODE);
    fprintf(stderr, "%s\n", msg);
}

static bool run_validation(const cli_config_t *cfg, const grid_t result) {
    double max_err = 0.0;

    if (cfg->mode == MODE_PARALLEL) {
        heat_t ref = cfg->heat;
        ref.states[0].domain.data = NULL;
        ref.states[1].domain.data = NULL;
        ref.verbose = false;
        ref.parallel_init = false; // the reference stays fully serial
        create_initial_state(&ref, NULL, NULL);
        if (HEAT_ERROR_CODE || GRID_ERROR_CODE) {
            terminate(&ref);
            return false;
        }
        state_t serial_final = simulate(&ref);
        max_err = max_abs_error(result, serial_final.domain);
        terminate(&ref);
    }

    double alpha = cfg->heat.diffusivity * cfg->heat.dt / (cfg->heat.h * cfg->heat.h);
    bool alpha_ok = (alpha > 0.0) && (alpha <= 0.25);
    bool err_ok = (max_err >= 0.0) && (max_err <= VALIDATION_DEFAULT_TOL);
    bool bnd_ok = verify_boundaries(result, cfg->heat.boundary, VALIDATION_DEFAULT_TOL);
    bool uni_ok = (cfg->heat.init_mode != GRID_INIT_UNIFORM) || verify_uniform(result, cfg->heat.background, VALIDATION_DEFAULT_TOL);
    bool passed = err_ok && bnd_ok && uni_ok && alpha_ok;

    if (!cfg->csv) {
        const char *uni_str = "";
        if (cfg->heat.init_mode == GRID_INIT_UNIFORM) {
            uni_str = uni_ok ? ", uniform=OK" : ", uniform=FAIL";
        }
        printf("Validation [%s %zux%zu steps=%zu threads=%d sched=%s init=%s]: %s "
               "(e_inf=%.3e, alpha=%.4f [%s], boundaries=%s%s)\n",
               cfg->mode == MODE_SERIAL ? "serial" : "parallel",
               cfg->heat.x, cfg->heat.y, cfg->heat.K, cfg->threads,
               cli_schedule_name(cfg->schedule), cli_init_name(cfg->heat.init_mode),
               passed ? "PASS" : "FAIL", max_err, alpha, alpha_ok ? "OK" : "FAIL",
               bnd_ok ? "OK" : "FAIL", uni_str);
    }

    return passed;
}

int main(int argc, char **argv) {
    cli_config_t cfg;
    int rc = cli_parse(argc, argv, &cfg);
    if (rc != 0) return rc > 0 ? 0 : 1;

    omp_set_num_threads(cfg.threads);
    omp_set_schedule(cfg.schedule, cfg.chunk);

    HEAT_ERROR_CODE = NO_HEAT_ERROR;
    GRID_ERROR_CODE = NO_ERROR;
    cfg.heat.parallel_init = (cfg.mode == MODE_PARALLEL);

    create_initial_state(&cfg.heat, NULL, NULL);
    if (HEAT_ERROR_CODE) {
        fprintf(stderr, "Invalid Arguments Passed\n");
        return 1;
    }
    if (GRID_ERROR_CODE) {
        print_grid_err();
        return 1;
    }

    state_t final_state;
    if (cfg.mode == MODE_SERIAL) {
        final_state = simulate(&cfg.heat);
    } else {
        #pragma omp parallel shared(GRID_ERROR_CODE, HEAT_ERROR_CODE)
        {
            state_t local = simulate_parallel(&cfg.heat);
            #pragma omp single
            final_state = local;
        }
    }

    if (GRID_ERROR_CODE) {
        print_grid_err();
        terminate(&cfg.heat);
        return 1;
    }

    int exit_code = (cfg.validate && !run_validation(&cfg, final_state.domain)) ? 1 : 0;
    double elapsed = timer_elapsed(&cfg.heat.timer);
    const char *mode_str = (cfg.mode == MODE_SERIAL) ? "serial" : "parallel";
    const char *sched_str = cli_schedule_name(cfg.schedule);
    const char *init_str = cli_init_name(cfg.heat.init_mode);

    if (cfg.csv) {
        printf("%s,%zu,%zu,%zu,%d,%s,%d,%s,%.9f\n",
               mode_str, cfg.heat.x, cfg.heat.y, cfg.heat.K, cfg.threads,
               sched_str, cfg.chunk, init_str, elapsed);
    } else {
        printf("mode=%s size=%zux%zu steps=%zu threads=%d schedule=%s(%d) init=%s time=%.6f s\n",
               mode_str, cfg.heat.x, cfg.heat.y, cfg.heat.K, cfg.threads,
               sched_str, cfg.chunk, init_str, elapsed);
    }

    terminate(&cfg.heat);
    return exit_code;
}
