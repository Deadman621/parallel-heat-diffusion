#pragma once

typedef struct HeatTimer {
    double start;
    double end;
} heat_timer_t;

void   timer_start(heat_timer_t *timer);
double timer_stop(heat_timer_t *timer);
double timer_elapsed(const heat_timer_t *timer);
