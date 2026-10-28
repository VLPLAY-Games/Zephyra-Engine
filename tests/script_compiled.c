#include "script_scenario.h"
extern const ZScriptVTable zg_test_vtable;
int main(void) {
    z_script_register(&zg_test_vtable);
    printf("compiled:    ");
    run_scenario();
    return 0;
}
