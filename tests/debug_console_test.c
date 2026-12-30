#include "zephyra/zephyra.h"
#include <stdio.h>
#include <assert.h>
#include "../runtime/debug_console.h"
static void key(int code,ZScene *scene,ZRuntime *runtime){ZEvent e={0};e.type=Z_EVENT_KEY;e.down=true;e.key=code;debug_console_event(&e,scene,runtime);}
int main(void) {
    (void)debug_console_draw;
    ZScene scene;z_scene_init(&scene,"Console");ZRuntime runtime;z_runtime_init(&runtime,&scene,NULL);
    debug_console.open=true;strcpy(debug_console.input,"StAt ");key(Z_KEY_DOWN,&scene,&runtime);int choice=debug_console.choice;assert(choice>0);
    key(Z_KEY_TAB,&scene,&runtime);assert(!strncmp(debug_console.input,"stat ",5));
    debug_console.input[0]=0;ZEvent character={0};character.type=Z_EVENT_CHAR;character.codepoint=0x754c;debug_console_event(&character,&scene,&runtime);assert(!strcmp(debug_console.input,"界"));
    character.codepoint=0x301;debug_console_event(&character,&scene,&runtime);key(Z_KEY_BACKSPACE,&scene,&runtime);assert(!debug_console.input[0]);
    character.codepoint=0xd800;debug_console_event(&character,&scene,&runtime);assert(!debug_console.input[0]);
    strcpy(debug_console.input,"RENDER.SET exposure 2");key(Z_KEY_TAB,&scene,&runtime);assert(!strcmp(debug_console.input,"RENDER.SET exposure 2"));key(Z_KEY_ENTER,&scene,&runtime);assert(scene.render_settings.exposure==2);
    strcpy(debug_console.input,"PAUSE extra");key(Z_KEY_ENTER,&scene,&runtime);assert(!debug_console.paused);
    strcpy(debug_console.input,"PAUSE");key(Z_KEY_ENTER,&scene,&runtime);assert(debug_console.paused);
    strcpy(debug_console.input,"RESUME");key(Z_KEY_ENTER,&scene,&runtime);assert(!debug_console.paused);
    debug_console.hint_count=1;debug_console.hint_y[0]=90;debug_console.hint_command[0]=0;debug_console.hint_arguments=false;
    ZEvent e={0};e.type=Z_EVENT_MOUSE_MOVE;e.x=20;e.y=95;debug_console_event(&e,&scene,&runtime);e.type=Z_EVENT_MOUSE_BUTTON;e.down=true;e.button=0;debug_console_event(&e,&scene,&runtime);assert(!strcmp(debug_console.input,"help"));
    for(int i=0;i<200;++i)debug_console_log(Z_LOG_WARN,"bounded",NULL);debug_console_flush(false);assert(debug_console.log_count==128&&debug_pending.count==1);
    strcpy(debug_console.input,"CLEAR");key(Z_KEY_ENTER,&scene,&runtime);assert(!debug_console.log_count&&!debug_pending.count);
    strcpy(debug_console.input,"");key(Z_KEY_UP,&scene,&runtime);assert(!strcmp(debug_console.input,"CLEAR"));
    z_runtime_free(&runtime);z_scene_free(&scene);puts("Debug console selection, completion, history, worker queue and clear passed");
}
