#include<heat.h>
#include<grid.h>

#include<stdio.h>

size_t HEAT_ERROR_CODE = 0;

state_t create_initial_state(heat_t* config, char* load_from_file, const grid_t *const load_from_grid) {
    grid_t d1 = {config->x, config->y, NULL};
    grid_t d2 = d1;

    if (config->h == 0.0 || (load_from_file && load_from_grid)) {
        state_t error = {d1, 0, 0.0};
        HEAT_ERROR_CODE = INVALID_ARGUMENT;
        return error;
    }

    double alpha = config->diffusivity * config->dt / (config->h * config->h);
    state_t error = {d1, 0, alpha};

    if (load_from_file) {
        grid_fetch_file(&d1, load_from_file);
        if (GRID_ERROR_CODE)
            return error;

        if (config->x != d1.X || config->y != d1.Y) {
            GRID_ERROR_CODE = DIMENSIONAL_MISMATCH;
            grid_dlloc(&d1);
            return error;
        }

        grid_alloc(&d2);
        if (GRID_ERROR_CODE) {
            grid_dlloc(&d1);
            return error;
        }

        grid_copy(d1, d2);
    }

    else if (load_from_grid) {
        state_t grid_err = {*load_from_grid, 0, alpha};

        if (load_from_grid->X != config->x || load_from_grid->Y != config->y) {
            GRID_ERROR_CODE = DIMENSIONAL_MISMATCH;
            return grid_err;
        }

        if (!load_from_grid->data) {
            GRID_ERROR_CODE = NOT_ALLOCATED;
            return grid_err;
        }

        grid_alloc(&d1);
        if (GRID_ERROR_CODE)
            return grid_err;

        grid_alloc(&d2);
        if (GRID_ERROR_CODE) {
            grid_dlloc(&d1);
            return grid_err;
        }

        grid_copy(*load_from_grid, d1);
        grid_copy(*load_from_grid, d2);
    }

    else {
        grid_alloc(&d1);
        if (GRID_ERROR_CODE)
            return error;

        grid_alloc(&d2);
        if (GRID_ERROR_CODE) {
            grid_dlloc(&d1);
            return error;
        }

        if (config->parallel_init) {
            // Same team and schedule as the stencil loop, so each page is first touched
            // by the thread that later updates it. Runs before the timer starts.
            #pragma omp parallel
            {
                grid_init_mode_parallel(d1, config->init_mode, &config->boundary, config->background, config->hot_value);
                grid_init_mode_parallel(d2, config->init_mode, &config->boundary, config->background, config->hot_value);
            }
        } else {
            grid_init_mode(d1, config->init_mode, &config->boundary, config->background, config->hot_value);
            grid_init_mode(d2, config->init_mode, &config->boundary, config->background, config->hot_value);
        }
    }

    state_t a = {d1, 0, alpha}, b = {d2, 0, alpha};

    config->states[0] = a;
    config->states[1] = b;

    return a;
}

state_t simulate(heat_t* config) {
    size_t K = config->K;
    state_t* states = config->states;

    timer_start(&config->timer);

    for (size_t i = 0; i < K; i++) {
        size_t k = i & 1;
        states[k ^ 1] = forward(states[k], states[k ^ 1]);
        if (config->verbose) {
            printf("timestep = %zu\n", i);
            grid_show(states[k ^ 1].domain);
        }
    }

    timer_stop(&config->timer);

    return states[K & 1];
}

state_t simulate_parallel(heat_t* config) {
    size_t K = config->K;
    state_t* states = config->states;

    #pragma omp single
    timer_start(&config->timer);

    for (size_t i = 0; i < K; i++) {
        size_t k = i & 1;
        forward_parallel(states[k], &states[k ^ 1]);
        if (config->verbose) {
            #pragma omp single
            {
                printf("timestep = %zu\n", i);
                grid_show(states[k ^ 1].domain);
            }
        }
    }

    #pragma omp single
    {
        timer_stop(&config->timer);
        states[K & 1].k += K; // both states start at k = 0; the single's barrier publishes this
    }

    return states[K & 1];
}

void save_to_file(heat_t config, state_t state) {
    char filename[128];
    snprintf(filename, sizeof(filename), "heat_%zux%zu_step%zu.bin", config.x, config.y, state.k);
    grid_store_file(state.domain, filename);
}

void terminate(heat_t* config) {
    grid_dlloc(&config->states[0].domain);
    grid_dlloc(&config->states[1].domain);
}
