// STREAM-style memory bandwidth probe (copy and triad), used as the DRAM ceiling in the report.
// Build: gcc -O3 -march=native -fopenmp scripts/bandwidth.c -o build/bandwidth
// Run:   OMP_NUM_THREADS=P build/bandwidth   -> prints "P,copy_GBs,triad_GBs"
#include <omp.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    size_t n = (size_t)1 << 25; // 32M doubles = 256 MiB per array, far larger than any cache
    double *a = malloc(n * sizeof(double)), *b = malloc(n * sizeof(double)), *c = malloc(n * sizeof(double));
    if (!a || !b || !c) { fprintf(stderr, "allocation failed\n"); return 1; }

    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < n; i++) { a[i] = 1.0; b[i] = 2.0; c[i] = 0.0; }

    double best_copy = 1e30, best_triad = 1e30;
    for (int r = 0; r < 5; r++) {
        double t = omp_get_wtime();
        #pragma omp parallel for schedule(static)
        for (size_t i = 0; i < n; i++) c[i] = a[i];
        t = omp_get_wtime() - t;
        if (t < best_copy) best_copy = t;

        t = omp_get_wtime();
        #pragma omp parallel for schedule(static)
        for (size_t i = 0; i < n; i++) a[i] = b[i] + 3.0 * c[i];
        t = omp_get_wtime() - t;
        if (t < best_triad) best_triad = t;
    }

    // STREAM counting: copy moves 2 arrays, triad 3 arrays (write-allocate traffic not counted)
    printf("%d,%.2f,%.2f\n", omp_get_max_threads(),
           2.0 * (double)n * sizeof(double) / best_copy / 1e9,
           3.0 * (double)n * sizeof(double) / best_triad / 1e9);
    int keep = a[0] == 42.0; // use the result so the stores are not optimized away
    free(a); free(b); free(c);
    return keep;
}
