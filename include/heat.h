#pragma once

#include<stdbool.h>
#include<stddef.h>
#include<state.h>
#include<timer.h>

extern size_t HEAT_ERROR_CODE;

enum HeatErrors {
    NO_HEAT_ERROR,
    INVALID_ARGUMENT
};

typedef struct Heat {    
    // grid parameters
    size_t x; // horizontal resolution
    size_t y; // vertical resolution
    size_t K; // number of time steps
    
    double h; // spacing
    double dt; // delta_t = size of time step
    double diffusivity;

    double boundary; // boundary values stay fixed

    grid_init_mode_t init_mode; // default: GRID_INIT_DEFAULT
    double background;          // background temperature for HOT_CENTER / UNIFORM
    double hot_value;           // central hot region temperature for HOT_CENTER

    bool verbose;               // print grid at each step (disabled for benchmarks)
    bool parallel_init;         // threads first-touch their own rows during initialization
    heat_timer_t timer;         // stencil-only execution timer

    state_t states[2]; // use only two states for propagation
} heat_t;

state_t create_initial_state(heat_t* config, char* load_from_file, const grid_t *const load_from_grid); 
state_t simulate(heat_t* config);

state_t simulate_parallel(heat_t* config);

void save_to_file(heat_t config, state_t state);
void terminate(heat_t* config); // cleanup + release all pointers