/* Included only by a Debug player. No console state or input capture in Release. */
#ifndef NDEBUG
static struct {
    bool open, full, paused, release_input, vsync_change, vsync;
    char input[512], history[64][512], log[128][1024];
    int history_count, history_pos, log_count, scroll;
    unsigned stats;
    ZLogLevel levels[128];
    ZFont *font;
} debug_console;
static void debug_console_log(ZLogLevel level, const char *message, void *user) {

    (void)user;
    int at = debug_console.log_count++ % 128;
    debug_console.levels[at] = level;
    const char *label = level == Z_LOG_ERROR ? "ERROR" : level == Z_LOG_WARN ? "WARN" :
                        level == Z_LOG_TRACE ? "TRACE" : "INFO";
    snprintf(debug_console.log[at], 1024, "[%s] %s", label, message);
}
static void debug_console_event(const ZEvent *e, ZScene *s, ZRuntime *rt) {
    if (e->type == Z_EVENT_KEY && e->down && !e->repeat && e->key == Z_KEY_GRAVE) {
        debug_console.open = !debug_console.open;
        debug_console.release_input=true;
        return;
    }
    if (!debug_console.open)
        return;
    if (e->type == Z_EVENT_SCROLL) {
        debug_console.scroll = (int)z_clamp(debug_console.scroll + e->y, 0, 127);
        return;
    }
    if (e->type == Z_EVENT_CHAR && e->codepoint >= 32 && e->codepoint < 127 && e->codepoint != '`') {
        size_t n = strlen(debug_console.input);
        if (n < 510) {
            debug_console.input[n] = (char)e->codepoint;
            debug_console.input[n + 1] = 0;
        }
    }
    if (e->type != Z_EVENT_KEY || !e->down)
        return;
    if (e->key == Z_KEY_F11)
        debug_console.full = !debug_console.full;
    if (e->key == Z_KEY_ESCAPE)
        debug_console.open = false;
    if (e->key == Z_KEY_BACKSPACE && *debug_console.input)
        debug_console.input[strlen(debug_console.input) - 1] = 0;
    if (e->key == Z_KEY_UP || e->key == Z_KEY_DOWN) {
        int dir = e->key == Z_KEY_UP ? -1 : 1;
        debug_console.history_pos = (int)z_clamp(debug_console.history_pos + dir, 0, debug_console.history_count);
        snprintf(debug_console.input, 512, "%s",
                 debug_console.history_pos < debug_console.history_count
                     ? debug_console.history[debug_console.history_pos % 64]
                     : "");
    }
    if (e->key == Z_KEY_TAB) {
        for (int i = 0; i < z_command_count(); i++)
            if (strncmp(z_command_name(i), debug_console.input, strlen(debug_console.input)) == 0) {
                snprintf(debug_console.input, 512, "%s ", z_command_name(i));
                break;
            }
    }
    if (e->key == Z_KEY_ENTER && *debug_console.input) {
        char out[8192];
        ZCommandContext c = {s, rt, false, debug_console.stats, false, false, false};
        bool ok = z_command_execute(&c, debug_console.input, out, sizeof out);
        debug_console.stats = c.stats;
        if (c.vsync_change) { debug_console.vsync_change = true; debug_console.vsync = c.vsync; }
        if (!strcmp(debug_console.input, "pause"))
            debug_console.paused = true;
        if (!strcmp(debug_console.input, "resume"))
            debug_console.paused = false;
        if (debug_console.history_count < 64) {
            snprintf(debug_console.history[debug_console.history_count++], 512, "%s", debug_console.input);
        } else {
            memmove(debug_console.history, debug_console.history + 1, 63 * 512);
            snprintf(debug_console.history[63], 512, "%s", debug_console.input);
        }
        debug_console.history_pos = debug_console.history_count;
        if (c.clear_log) debug_console.log_count = debug_console.scroll = 0;
        else if (ok) Z_INFO("> %s: %s", debug_console.input, out);
        else Z_WARN("> %s: %s", debug_console.input, out);
        debug_console.input[0] = 0;
    }
}
static void debug_console_draw(int w, int h, float dt) {
    if (!debug_console.open && !debug_console.stats) return;
    int height = debug_console.full ? h : h / 2;
    z_renderer_begin(z_mat4_ortho(0, w, h, 0, -1, 1));
    if (debug_console.open) {
        ZVec2 quad[4] = {{0, 0}, {w, 0}, {w, height}, {0, height}};
        z_draw_quad_points(NULL, quad, (ZColor){.02f, .025f, .035f, .96f});
    }
    if (!debug_console.font)
        debug_console.font = z_font_get("DebugConsole.ttf", 16);
    ZFont *f = debug_console.font;
    char line[1024];

#ifndef ZEPHYRA_NO_3D_RENDERER
    ZRender3DStats r = z_render3d_stats();
#else
    ZRender3DStats r = {0};
#endif
    if (!debug_console.open) {
        ZColor color = {.55f, 1, .8f, 1};
        int y = 10;
        if (debug_console.stats & Z_STAT_FPS) {
            snprintf(line, sizeof line, "%.1f FPS | %.2f ms/frame", dt > 0 ? 1/dt : 0, dt*1000);
            z_font_draw(f, 10, y, line, color); y += 20;
        }
        if (debug_console.stats & Z_STAT_RENDER) {
            snprintf(line, sizeof line, "Mesh passes: %d draws | %llu triangles", r.mesh_draw_calls,
                     (unsigned long long)r.submitted_triangles);
            z_font_draw(f, 10, y, line, color); y += 20;
        }
        if (debug_console.stats & Z_STAT_MEMORY) {
            snprintf(line, sizeof line, "Tracked CPU: %.2f MiB", z_memory_snapshot().live_bytes/1048576.);
            z_font_draw(f, 10, y, line, color);
        }
        z_renderer_end();
        return;
    }
    snprintf(line, sizeof line, "Debug console | %.1f FPS %.2f ms | %d draws | F11 fullscreen | ` close | Tab help",
             dt > 0 ? 1 / dt : 0, dt * 1000, r.mesh_draw_calls);
    z_font_draw(f, 8, 8, line, (ZColor){1, 1, 1, 1});
    int rows = (height - 70) / 18, count = debug_console.log_count < 128 ? debug_console.log_count : 128;
    int hints = 0;
    for (int i=0; *debug_console.input && i<z_command_count() && hints<4 && hints<rows; ++i) {
        if (strncmp(z_command_name(i), debug_console.input, strlen(debug_console.input))) continue;
        snprintf(line,sizeof line,"%s  -  %s", z_command_name(i), z_command_help(i));
        z_font_draw(f,8,height-44-hints*18,line,(ZColor){.45f,.78f,1,1});
        ++hints;
    }
    for (int i = 0; i < rows-hints && i + debug_console.scroll < count; i++) {
        int at = (debug_console.log_count - 1 - i - debug_console.scroll + 128) % 128;
        ZLogLevel level = debug_console.levels[at];
        ZColor color = level == Z_LOG_ERROR ? (ZColor){1,.4f,.4f,1} :
                       level == Z_LOG_WARN ? (ZColor){1,.8f,.3f,1} :
                       level == Z_LOG_TRACE ? (ZColor){.55f,.6f,.7f,1} : (ZColor){.8f,.85f,.9f,1};
        z_font_draw(f, 8, (float)(height - 60 - (i+hints) * 18), debug_console.log[at], color);
    }
    snprintf(line, sizeof line, "> %s_", debug_console.input);
    z_font_draw(f, 8, (float)height - 24, line, (ZColor){.4f, 1, .5f, 1});
    z_renderer_end();
}
#endif
