#pragma once

// Private host/core query. With no plan, render normally. A DS frame starts
// the following frame's 3D work at line 215, so schedule both decisions.
#define PD_ENV_DS_DRAW_PLAN 0x20025
struct pd_ds_draw_plan {
    int draw;
    int prepare_next;
};

static inline struct pd_ds_draw_plan pd_ds_plan(int index, int runs) {
    struct pd_ds_draw_plan plan = {index == 0, index + 1 == runs};
    return plan;
}

// Keep SMART waits at normal speed. MAX aims for one input poll per 40 ms.
// Batch size is an upper bound on work between polls, not a speed guarantee.
static inline int pd_ds_ff_runs(int speed, int waiting, double cost) {
    if (waiting) return 1;
    if (speed >= 2 && speed <= 10) return speed;
    if (!(cost > 0)) return 3;
    if (cost <= 4.0) return 10;
    int runs = (int)(40.0 / cost);
    return runs < 2 ? 2 : runs;
}
