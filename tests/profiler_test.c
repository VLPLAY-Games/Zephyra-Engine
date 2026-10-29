#include <stdio.h>
#include "zephyra/profiler.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

int main(void) {
    z_prof_set_enabled(true);
    for (int f = 0; f < 3; f++) {
        z_prof_frame_begin();
        Z_PROF("outer") {
            z_sleep_ms(5);
            for (int i = 0; i < 2; i++) Z_PROF("inner") z_sleep_ms(3);
        }
        z_prof_frame_end();
    }
    CHECK(z_prof_scope_count() == 2, "two scopes, got %d", z_prof_scope_count());
    ZProfScope o = z_prof_scope(0), in = z_prof_scope(1);
    CHECK(!strcmp(o.name, "outer") && o.depth == 0 && o.calls == 1 && o.ms >= 10.5, "outer %.2f ms", o.ms);
    CHECK(!strcmp(in.name, "inner") && in.depth == 1 && in.calls == 2 && in.ms >= 5.5 && in.ms < o.ms, "inner merges its calls: %.2f ms x%d", in.ms, in.calls);
    float h[10];
    CHECK(z_prof_history(h, 10) == 3 && h[2] >= 10.5f && z_prof_frame_ms() >= 10.5, "history of 3 frames");
    z_prof_set_enabled(false);
    z_prof_frame_begin(); Z_PROF("x") z_sleep_ms(1); z_prof_frame_end();
    CHECK(z_prof_scope_count() == 2, "disabled profiler records nothing");
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("profiler tests passed\n");
    return 0;
}
