/* Included only by a Debug player. No console state or input capture in Release. */
#ifndef NDEBUG
#include <stdatomic.h>
static atomic_flag debug_log_lock=ATOMIC_FLAG_INIT;
static struct { char text[128][1024]; ZLogLevel levels[128]; int count; unsigned dropped; } debug_pending;
static struct {
    bool open, full, paused, release_input, vsync_change, vsync;
    char input[512], history[64][512], log[128][1024];
    int history_count, history_pos, log_count, log_head, scroll, choice;
    int hint_y[4], hint_command[4], hint_count;
    bool hint_arguments;
    float mouse_x,mouse_y;
    unsigned stats;
    ZLogLevel levels[128];
    ZFont *font;
} debug_console;
static void debug_console_log(ZLogLevel level, const char *message, void *user) {
    (void)user;
    level=z_log_effective_level(level,message);
    while(atomic_flag_test_and_set_explicit(&debug_log_lock,memory_order_acquire)) {}
    if(debug_pending.count==128){++debug_pending.dropped;atomic_flag_clear_explicit(&debug_log_lock,memory_order_release);return;}
    int at=debug_pending.count++;
    debug_pending.levels[at] = level;
    const char *label = level == Z_LOG_ERROR ? "ERROR" : level == Z_LOG_WARN ? "WARN" :
                        level == Z_LOG_TRACE ? "TRACE" : "INFO";
    char prefix[12];snprintf(prefix,sizeof prefix,"[%s]",label);
    if(message&&!strncmp(message,prefix,strlen(prefix)))snprintf(debug_pending.text[at],1024,"%.1023s",message);
    else snprintf(debug_pending.text[at], 1024, "[%s] %.1000s", label, message?message:"");
    atomic_flag_clear_explicit(&debug_log_lock,memory_order_release);
}
static void debug_console_flush(bool clear) {
    while(atomic_flag_test_and_set_explicit(&debug_log_lock,memory_order_acquire)) {}
    if(clear)debug_console.log_count=debug_console.log_head=debug_console.scroll=0;
    else for(int i=0;i<debug_pending.count;++i) {
        int at=debug_console.log_head;
        memcpy(debug_console.log[at],debug_pending.text[i],1024);
        debug_console.levels[at]=debug_pending.levels[i];
        debug_console.log_head=(at+1)%128;
        if(debug_console.log_count<128)++debug_console.log_count;
    }
    unsigned dropped=debug_pending.dropped;
    debug_pending.count=0;debug_pending.dropped=0;
    atomic_flag_clear_explicit(&debug_log_lock,memory_order_release);
    if(dropped&&!clear) {char note[128];snprintf(note,sizeof note,"Runtime console dropped %u worker messages",dropped);debug_console_log(Z_LOG_WARN,note,NULL);}
}
static void debug_console_event(const ZEvent *e, ZScene *s, ZRuntime *rt) {
    if (e->type == Z_EVENT_KEY && e->down && !e->repeat && e->key == Z_KEY_GRAVE) {
        debug_console.open = !debug_console.open;
        debug_console.release_input=true;
        return;
    }
    if (!debug_console.open)
        return;
    int matches[64];bool arguments=false;
    int match_count=z_command_suggest(debug_console.input,matches,64,&arguments);
    if(e->type==Z_EVENT_MOUSE_MOVE){debug_console.mouse_x=e->x;debug_console.mouse_y=e->y;}
    if(e->type==Z_EVENT_MOUSE_BUTTON && e->down && e->button==0 && !debug_console.hint_arguments)
        for(int i=0;i<debug_console.hint_count;++i)if(debug_console.mouse_x>=0&&debug_console.mouse_y>=debug_console.hint_y[i]&&debug_console.mouse_y<debug_console.hint_y[i]+18) {
            snprintf(debug_console.input,sizeof debug_console.input,"%s",z_command_name(debug_console.hint_command[i]));debug_console.choice=0;return;
        }
    if (e->type == Z_EVENT_SCROLL) {
        debug_console.scroll = (int)z_clamp(debug_console.scroll + e->y, 0, 127);
        return;
    }
    if (e->type == Z_EVENT_CHAR && e->codepoint >= 32 && e->codepoint <= 0x10ffff && e->codepoint != '`' &&
        !(e->codepoint>=0x7f&&e->codepoint<0xa0) && !(e->codepoint>=0xd800&&e->codepoint<=0xdfff)) {
        uint32_t cp=e->codepoint;char encoded[4];int count;
        if(cp<0x80){encoded[0]=(char)cp;count=1;}
        else if(cp<0x800){encoded[0]=(char)(0xc0|(cp>>6));encoded[1]=(char)(0x80|(cp&63));count=2;}
        else if(cp<0x10000){encoded[0]=(char)(0xe0|(cp>>12));encoded[1]=(char)(0x80|((cp>>6)&63));encoded[2]=(char)(0x80|(cp&63));count=3;}
        else{encoded[0]=(char)(0xf0|(cp>>18));encoded[1]=(char)(0x80|((cp>>12)&63));encoded[2]=(char)(0x80|((cp>>6)&63));encoded[3]=(char)(0x80|(cp&63));count=4;}
        size_t n = strlen(debug_console.input);
        if (n+(size_t)count < sizeof debug_console.input) {
            memcpy(debug_console.input+n,encoded,(size_t)count);
            debug_console.input[n + count] = 0;
            debug_console.choice=0;
        }
    }
    if (e->type != Z_EVENT_KEY || !e->down)
        return;
    if (e->key == Z_KEY_F11)
        debug_console.full = !debug_console.full;
    if (e->key == Z_KEY_ESCAPE)
        debug_console.open = false;
    if (e->key == Z_KEY_BACKSPACE && *debug_console.input) {
        debug_console.input[z_text_grapheme(debug_console.input,(int)strlen(debug_console.input),-1)] = 0;
        debug_console.choice=0;
    }
    if (e->key == Z_KEY_UP || e->key == Z_KEY_DOWN) {
        if(match_count && !arguments) {
            debug_console.choice=(debug_console.choice+(e->key==Z_KEY_UP?match_count-1:1))%match_count;
            return;
        }
        int dir = e->key == Z_KEY_UP ? -1 : 1;
        debug_console.history_pos = (int)z_clamp(debug_console.history_pos + dir, 0, debug_console.history_count);
        snprintf(debug_console.input, 512, "%s",
                 debug_console.history_pos < debug_console.history_count
                     ? debug_console.history[debug_console.history_pos % 64]
                     : "");
    }
    if (e->key == Z_KEY_TAB) {
        if(match_count&&!arguments)snprintf(debug_console.input,512,"%s ",z_command_name(matches[debug_console.choice%match_count]));
        return;
    }
    if (e->key == Z_KEY_ENTER && *debug_console.input) {
        char out[8192];
        ZCommandContext c = {s, rt, false, debug_console.stats, false, false, false};
        bool ok = z_command_execute(&c, debug_console.input, out, sizeof out);
        debug_console.stats = c.stats;
        if (c.vsync_change) { debug_console.vsync_change = true; debug_console.vsync = c.vsync; }
        if (ok && match_count && !strcmp(z_command_name(matches[0]), "pause"))
            debug_console.paused = true;
        if (ok && match_count && !strcmp(z_command_name(matches[0]), "resume"))
            debug_console.paused = false;
        if (debug_console.history_count < 64) {
            snprintf(debug_console.history[debug_console.history_count++], 512, "%s", debug_console.input);
        } else {
            memmove(debug_console.history, debug_console.history + 1, 63 * 512);
            snprintf(debug_console.history[63], 512, "%s", debug_console.input);
        }
        debug_console.history_pos = debug_console.history_count;
        if (c.clear_log) debug_console_flush(true);
        else if (ok) Z_INFO("> %s: %s", debug_console.input, out);
        else Z_WARN("> %s: %s", debug_console.input, out);
        debug_console.input[0] = 0;
        debug_console.choice=0;
    }
}
static void debug_console_draw(int w, int h, float dt) {
    debug_console_flush(false);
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
            if(z_memory_tracking_enabled())snprintf(line, sizeof line, "Tracked CPU: %.2f MiB", z_memory_snapshot().live_bytes/1048576.);
            else snprintf(line,sizeof line,"CPU allocation tracking unavailable in the linked runtime");
            z_font_draw(f, 10, y, line, color);
            y+=20;
        }
        if(debug_console.stats&Z_STAT_CPU) {
            if(z_prof_enabled()&&z_prof_scope_count())snprintf(line,sizeof line,"Profiled work frame: %.2f ms wall",z_prof_frame_ms());
            else snprintf(line,sizeof line,"CPU scope timing unavailable");
            z_font_draw(f,10,y,line,color);y+=20;
        }
        if(debug_console.stats&Z_STAT_GPU) {
            const ZDebugFrame *frame=z_debug_frame();double ms=0;
            if(frame->gpu_ready){for(int i=0;i<frame->graph.pass_count;++i)ms+=frame->gpu_ms[i];snprintf(line,sizeof line,"Captured GPU passes: %.2f ms",ms);}
            else snprintf(line,sizeof line,"GPU pass timestamps unavailable / pending");
            z_font_draw(f,10,y,line,color);
        }
        z_renderer_end();
        return;
    }
    snprintf(line, sizeof line, "Debug console | %.1f FPS %.2f ms | %d draws | F11 fullscreen | ` close | Tab help",
             dt > 0 ? 1 / dt : 0, dt * 1000, r.mesh_draw_calls);
    z_font_draw(f, 8, 8, line, (ZColor){1, 1, 1, 1});
    int rows = (height - 70) / 18, count = debug_console.log_count < 128 ? debug_console.log_count : 128;
    int matches[64];bool arguments=false;
    int match_count=z_command_suggest(debug_console.input,matches,64,&arguments);
    int hints=0;
    debug_console.hint_arguments=arguments;
    if(match_count)debug_console.choice%=match_count;
    for(int i=debug_console.choice; i<match_count && hints<4 && hints<rows; ++i) {
        int index=matches[i],y=height-44-hints*18;
        snprintf(line,sizeof line,"%s%s  -  %s",i==debug_console.choice&&!arguments?"> ":"",z_command_name(index),z_command_help(index));
        z_font_draw(f,8,y,line,(ZColor){.45f,.78f,1,1});
        debug_console.hint_y[hints]=y;debug_console.hint_command[hints]=index;++hints;
    }
    if(*debug_console.input&&!match_count){z_font_draw(f,8,height-44,"No matching command",(ZColor){1,.8f,.3f,1});hints=1;}
    debug_console.hint_count=match_count?hints:0;
    for (int i = 0; i < rows-hints && i + debug_console.scroll < count; i++) {
        int at = (debug_console.log_head - 1 - i - debug_console.scroll + 128) % 128;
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
