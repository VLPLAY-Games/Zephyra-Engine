/* Builds a graph, runs it through the interpreter and writes the generated C
 * (argv[1]) so the same scenario can be run compiled. */
#include "script_scenario.h"

int main(int argc, char **argv) {
    ZGraph g;
    z_graph_init(&g, "test");
    z_graph_add_var(&g, "speed", 4.0f);
    z_graph_add_var(&g, "counter", 0.0f);
    z_graph_add_var(&g, "marks", 0.0f);

    int upd = z_graph_add_node(&g, ZN_ON_UPDATE, 0, 0);
    int axis = z_graph_add_node(&g, ZN_KEY_AXIS, 0, 0);
    int getspeed = z_graph_add_node(&g, ZN_GET_VAR, 0, 0); z_graph_find_node(&g, getspeed)->ivalue = 0;
    int mul = z_graph_add_node(&g, ZN_MUL, 0, 0);
    int setvx = z_graph_add_node(&g, ZN_SET_VEL_X, 0, 0);
    int getc = z_graph_add_node(&g, ZN_GET_VAR, 0, 0); z_graph_find_node(&g, getc)->ivalue = 1;
    int add = z_graph_add_node(&g, ZN_ADD, 0, 0); z_graph_find_node(&g, add)->defaults[1] = 1;
    int setc = z_graph_add_node(&g, ZN_SET_VAR, 0, 0); z_graph_find_node(&g, setc)->ivalue = 1;
    int gt = z_graph_add_node(&g, ZN_GREATER, 0, 0); z_graph_find_node(&g, gt)->defaults[1] = 60;
    int br = z_graph_add_node(&g, ZN_BRANCH, 0, 0);
    int rot = z_graph_add_node(&g, ZN_ROTATE, 0, 0); z_graph_find_node(&g, rot)->defaults[1] = 1;
    int rep = z_graph_add_node(&g, ZN_REPEAT, 0, 0); z_graph_find_node(&g, rep)->defaults[1] = 4;
    int getm = z_graph_add_node(&g, ZN_GET_VAR, 0, 0); z_graph_find_node(&g, getm)->ivalue = 2;
    int addm = z_graph_add_node(&g, ZN_ADD, 0, 0);
    int setm = z_graph_add_node(&g, ZN_SET_VAR, 0, 0); z_graph_find_node(&g, setm)->ivalue = 2;
    int key = z_graph_add_node(&g, ZN_ON_KEY_PRESSED, 0, 0); z_graph_find_node(&g, key)->ivalue = Z_KEY_SPACE;
    int imp = z_graph_add_node(&g, ZN_ADD_IMPULSE, 0, 0); z_graph_find_node(&g, imp)->defaults[2] = 7;
    int ok = 1;
    ok &= z_graph_connect(&g, axis, 0, mul, 0);
    ok &= z_graph_connect(&g, getspeed, 0, mul, 1);
    ok &= z_graph_connect(&g, upd, 0, setvx, 0);
    ok &= z_graph_connect(&g, mul, 0, setvx, 1);
    ok &= z_graph_connect(&g, setvx, 0, setc, 0);
    ok &= z_graph_connect(&g, getc, 0, add, 0);
    ok &= z_graph_connect(&g, add, 0, setc, 1);
    ok &= z_graph_connect(&g, setc, 0, br, 0);
    ok &= z_graph_connect(&g, getc, 0, gt, 0);
    ok &= z_graph_connect(&g, gt, 0, br, 1);
    ok &= z_graph_connect(&g, br, 0, rot, 0);
    ok &= z_graph_connect(&g, br, 1, rep, 0);
    ok &= z_graph_connect(&g, rep, 0, setm, 0);
    ok &= z_graph_connect(&g, getm, 0, addm, 0);
    ok &= z_graph_connect(&g, rep, 2, addm, 1);
    ok &= z_graph_connect(&g, addm, 0, setm, 1);
    ok &= z_graph_connect(&g, key, 0, imp, 0);
    if (!ok) { printf("FAIL: connect\n"); return 1; }
    /* type mismatch must be refused: exec output into a data input */
    if (z_graph_connect(&g, upd, 0, mul, 0)) { printf("FAIL: exec->data accepted\n"); return 1; }

    z_graph_save(&g, "test.zgraph");
    z_graph_free(&g);
    if (!z_graph_load(&g, "test.zgraph")) { printf("FAIL: load\n"); return 1; }
    printf("graph: %d nodes, %d links after reload\n", g.node_count, g.link_count);

    if (argc > 1) {
        char *code = z_graph_to_c(&g, "test");
        z_write_file(argv[1], code, strlen(code));
        z_free(code);
    }
    z_graph_free(&g);
    printf("interpreted: ");
    run_scenario();
    return 0;
}
