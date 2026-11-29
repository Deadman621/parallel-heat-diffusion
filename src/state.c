#include<grid.h>
#include<state.h>

// Updates one interior row. Plain pointers (no grid_fetch/grid_store calls) let GCC
// inline and vectorize the loop. Serial and parallel share it, so results are bit-identical.
// Non-temporal (streaming) stores were tried here and measured 1.1x-20x slower, so they are not used.
static inline void forward_row(const double *restrict up, const double *restrict mid,
                               const double *restrict down, double *restrict out,
                               size_t y, double alpha) {
    for (size_t j = 1; j < y - 1; j++) {
        double T = mid[j];
        out[j] = T + alpha * (up[j] + down[j] + mid[j - 1] + mid[j + 1] - (4 * T));
    }
}

state_t forward(const state_t A, state_t B) {
    size_t x = A.domain.X;
    size_t y = A.domain.Y;

    if (x >= 3 && y >= 3) {
        const double *src = A.domain.data;
        double *dst = B.domain.data;
        for (size_t i = 1; i < x - 1; i++)
            forward_row(src + (i - 1) * y, src + i * y, src + (i + 1) * y, dst + i * y, y, A.alpha);
    }

    B.k = A.k + 1;
    return B;
}

void forward_parallel(const state_t A, state_t *const B) {
    size_t x = A.domain.X;
    size_t y = A.domain.Y;

    if (x >= 3 && y >= 3) {
        const double *src = A.domain.data;
        double *dst = B->domain.data;
        // Contiguous row blocks per thread (no collapse): keeps the inner loop vectorizable.
        #pragma omp for schedule(runtime)
        for (size_t i = 1; i < x - 1; i++)
            forward_row(src + (i - 1) * y, src + i * y, src + (i + 1) * y, dst + i * y, y, A.alpha);
    }
    // B->k is not updated here: a per-step omp single would add a second barrier.
    // simulate_parallel() sets the final step count once, after the time loop.
}
