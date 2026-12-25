// Run with a host C compiler. No Switch libraries are required.
#include "../overlay/linux/ds_ff.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    assert(pd_ds_ff_runs(0, 0, 0) == 3);
    assert(pd_ds_ff_runs(0, 0, 4) == 10);
    assert(pd_ds_ff_runs(0, 0, 8) == 5);
    assert(pd_ds_ff_runs(0, 0, 16) == 2);
    assert(pd_ds_ff_runs(0, 0, 50) == 2);
    for (int speed = 2; speed <= 10; ++speed) {
        assert(pd_ds_ff_runs(speed, 0, 20) == speed);
        assert(pd_ds_ff_runs(speed, 1, 8) == 1);
    }
    // Model the renderer deciding one frame ahead. Vary speed and capture
    // requests across batch boundaries, including returning to normal play.
    int ready = 1;
    for (int batch = 0; batch < 10000; ++batch) {
        int runs = 1 + ((batch * 7) % 10);
        int pictures = 0;
        for (int i = 0; i < runs; ++i) {
            struct pd_ds_draw_plan p = pd_ds_plan(i, runs);
            if (p.draw) {
                assert(ready && i == 0);
                ++pictures;
            }
            assert(p.prepare_next == (i == runs - 1));
            ready = p.prepare_next || (i + batch) % 7 == 0;
        }
        assert(ready && pictures == 1);
    }
    puts("DS fast-forward schedule passed");
}
