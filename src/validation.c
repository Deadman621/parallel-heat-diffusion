#include <validation.h>

#include <math.h>

double max_abs_error(const grid_t a, const grid_t b) {
    if (a.data == NULL || b.data == NULL) {
        GRID_ERROR_CODE = NOT_ALLOCATED;
        return -1.0;
    }
    if (a.X != b.X || a.Y != b.Y) {
        GRID_ERROR_CODE = DIMENSIONAL_MISMATCH;
        return -1.0;
    }

    double max_err = 0.0;
    size_t n = a.X * a.Y;
    for (size_t k = 0; k < n; k++) {
        double err = fabs(a.data[k] - b.data[k]);
        if (err > max_err) max_err = err;
    }
    return max_err;
}

bool verify_boundaries(const grid_t g, double expected, double tol) {
    if (g.data == NULL) {
        GRID_ERROR_CODE = NOT_ALLOCATED;
        return false;
    }
    if (g.X == 0 || g.Y == 0) return true;

    size_t last_row = (g.X - 1) * g.Y;
    for (size_t j = 0; j < g.Y; j++) {
        if (fabs(g.data[j] - expected) > tol ||
            fabs(g.data[last_row + j] - expected) > tol) {
            return false;
        }
    }
    for (size_t i = 0; i < g.X; i++) {
        if (fabs(g.data[i * g.Y] - expected) > tol ||
            fabs(g.data[i * g.Y + (g.Y - 1)] - expected) > tol) {
            return false;
        }
    }
    return true;
}

bool verify_uniform(const grid_t g, double expected, double tol) {
    if (g.data == NULL) {
        GRID_ERROR_CODE = NOT_ALLOCATED;
        return false;
    }

    size_t n = g.X * g.Y;
    for (size_t k = 0; k < n; k++) {
        if (fabs(g.data[k] - expected) > tol) return false;
    }
    return true;
}
