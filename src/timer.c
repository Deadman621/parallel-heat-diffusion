#include <omp.h>
#include <timer.h>

void timer_start(heat_timer_t *timer) {
    if (!timer) return;
    timer->start = omp_get_wtime();
    timer->end = timer->start;
}

double timer_stop(heat_timer_t *timer) {
    if (!timer) return 0.0;
    timer->end = omp_get_wtime();
    return timer->end - timer->start;
}

double timer_elapsed(const heat_timer_t *timer) {
    if (!timer) return 0.0;
    return timer->end - timer->start;
}
