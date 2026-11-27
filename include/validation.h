#pragma once

#include <stdbool.h>
#include <grid.h>

#define VALIDATION_DEFAULT_TOL 1e-10

double max_abs_error(const grid_t a, const grid_t b);
bool   verify_boundaries(const grid_t g, double expected, double tol);
bool   verify_uniform(const grid_t g, double expected, double tol);
