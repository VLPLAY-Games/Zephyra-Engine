#include "zephyra/terrain.h"
#include "zephyra/graph.h"
#include "zephyra/render_pipeline.h"
#include "zephyra/zephyra.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); return 1; } } while (0)

int main(int argc, char **argv) {
    CHECK(argc == 5);
    const unsigned char legacy[] = {
        'Z','H','G','T', 2,0,0,0, 0,0,0,0, 0,0,128,62, 0,0,0,63, 0,0,128,63
    };
    ZTerrain3D terrain = {0};
    terrain.octaves = 1;
    terrain.noise_scale = 1;
    strcpy(terrain.heightmap, "legacy.zheight");
    CHECK(z_write_file(terrain.heightmap, legacy, sizeof legacy));
    CHECK(z_terrain_resolution(&terrain) == 2);
    CHECK(z_terrain_save_heights(&terrain, "converted.zheight"));
    strcpy(terrain.heightmap, "converted.zheight");
    CHECK(z_terrain_resolution(&terrain) == 2);
    CHECK(!memcmp(z_terrain_heights(&terrain), legacy + 8, 16));
    size_t length;
    unsigned char *data = (unsigned char *)z_read_file(terrain.heightmap, &length);
    CHECK(data && length == 32 && data[4] == 0 && data[8] == 1);
    for (int invalid = 0; invalid < 3; ++invalid) {
        z_terrain_cache_clear();
        data[8] = invalid == 0 ? 2 : 1;
        if (invalid == 2) data[31] = 127;
        CHECK(z_write_file(terrain.heightmap, data, length - (invalid == 1)));
        CHECK(!z_terrain_save_heights(&terrain, terrain.heightmap));
    }
    z_free(data);
    z_terrain_cache_clear();
    ZProjectSettings project, copy;
    CHECK(z_project_settings_load(&project, argv[1]));
    CHECK(!strcmp(project.product, "ZephyraDemo") && project.width == 1280);
    CHECK(z_project_settings_save(&project, "candidate.zproject"));
    CHECK(z_project_settings_load(&copy, "candidate.zproject"));
    CHECK(!strcmp(copy.start_scene, project.start_scene));
    ZScene scene;
    z_scene_init(&scene, "Candidate");
    CHECK(z_scene_load(&scene, argv[2]));
    CHECK(z_scene_find_id(&scene, 1) != Z_NULL_ENTITY);
    CHECK(z_scene_save(&scene, "candidate.zscene"));
    CHECK(z_scene_load(&scene, "candidate.zscene"));
    CHECK(z_scene_find_id(&scene, 1) == z_scene_find_name(&scene, "Marker"));
    CHECK(z_scene_find_id(&scene, 1) != Z_NULL_ENTITY);
    CHECK(z_write_file("future.zproject", "ZPROJECT 10\n", 12));
    CHECK(!z_project_settings_load(&copy, "future.zproject"));
    CHECK(!strcmp(copy.product, "ZephyraDemo"));
    ZInputMap map;
    z_input_map_init(&map, NULL);
    CHECK(z_input_map_load(&map, argv[3]));
    CHECK(z_input_map_save(&map, "migrated.zinput"));
    CHECK(z_input_map_load(&map, "migrated.zinput"));
    CHECK(z_input_action_find(&map, "Confirm"));
    const char malformed_input[] = "ZINPUT 2broken\ndeadzone 0.75\n";
    CHECK(z_write_file("malformed.zinput", malformed_input, sizeof malformed_input - 1));
    CHECK(!z_input_map_load(&map, "malformed.zinput"));
    CHECK(z_input_action_find(&map, "Confirm"));
    const char future_input[] = "ZINPUT 99\ndeadzone 0.75\n";
    float old_deadzone = map.deadzone;
    CHECK(z_write_file("future.zinput", future_input, sizeof future_input - 1));
    CHECK(!z_input_map_load(&map, "future.zinput"));
    CHECK(map.deadzone == old_deadzone);
    CHECK(z_input_action_find(&map, "Confirm"));
    z_input_map_free(&map);
    ZRenderPipelineSettings pipeline;
    CHECK(z_render_pipeline_load(&pipeline, argv[4]));
    CHECK(z_render_pipeline_save(&pipeline, "migrated.zpipeline"));
    CHECK(z_render_pipeline_load(&pipeline, "migrated.zpipeline"));
    CHECK(pipeline.batch_limit == 128);
    const char future_pipeline[] =
        "ZPIPELINE 99\nfeatures 1 1 1 1 1 1 1 1\noutput 0 1 256\n";
    ZRenderPipelineSettings original_pipeline = pipeline;
    CHECK(z_write_file("future.zpipeline", future_pipeline, sizeof future_pipeline - 1));
    CHECK(!z_render_pipeline_load(&pipeline, "future.zpipeline"));
    CHECK(!memcmp(&pipeline, &original_pipeline, sizeof pipeline));
    ZGraph graph;
    z_graph_init(&graph, "Original");
    CHECK(z_graph_save(&graph, "candidate.zgraph"));
    CHECK(z_graph_load(&graph, "candidate.zgraph"));
    CHECK(z_write_file("future.zgraph", "ZGRAPH 10\n", 10));
    CHECK(!z_graph_load(&graph, "future.zgraph"));
    CHECK(!strcmp(graph.name, "Original"));
    z_graph_free(&graph);
    ZAnimClip *clip = z_alloc(sizeof *clip), *clip_copy = z_alloc(sizeof *clip_copy);
    z_anim_clip_default(clip);
    strcpy(clip->texture, "Assets/Character.png");
    CHECK(z_anim_clip_save(clip, "candidate.zanim"));
    CHECK(z_anim_clip_load(clip, "candidate.zanim"));
    memcpy(clip_copy, clip, sizeof *clip);
    ZAnimController controller, controller_copy;
    z_anim_ctrl_default(&controller);
    controller.param_count = 1;
    strcpy(controller.param_names[0], "Speed");
    controller.param_defaults[0] = 0.5f;
    CHECK(z_anim_ctrl_save(&controller, "candidate.zctrl"));
    CHECK(z_anim_ctrl_load(&controller, "candidate.zctrl"));
    memcpy(&controller_copy, &controller, sizeof controller);
    const char *invalid_anim[] = {"", "ZANIM 99\n", "ZANIMbroken\n"};
    const char *invalid_ctrl[] = {"", "ZCTRL 99\n", "ZCTRLbroken\n"};
    for (size_t i = 0; i < 3; ++i) {
        CHECK(z_write_file("invalid.zanim", invalid_anim[i], strlen(invalid_anim[i])));
        CHECK(!z_anim_clip_load(clip, "invalid.zanim"));
        CHECK(!memcmp(clip_copy, clip, sizeof *clip));
        CHECK(z_write_file("invalid.zctrl", invalid_ctrl[i], strlen(invalid_ctrl[i])));
        CHECK(!z_anim_ctrl_load(&controller, "invalid.zctrl"));
        CHECK(!memcmp(&controller_copy, &controller, sizeof controller));
    }
    const char *bad_clips[] = {
        "ZANIM 1\ngrid 0 1\n", "ZANIM 1\ngrid 4097 1\n", "ZANIM 1\nfps nan\n",
        "ZANIM 1\nfps -1\n", "ZANIM 1\nloop 2\n", "ZANIM 1\ntexture missing-quotes\n",
        "ZANIM 1\nframes -1\n", "ZANIM 1\ngrid 2 1\nframes 2\n",
        "ZANIM 1\nframes 0 junk\n", "ZANIM 1\nregion missing-quotes\n"
    };
    for (size_t i = 0; i < sizeof bad_clips / sizeof *bad_clips; ++i) {
        CHECK(z_write_file("invalid.zanim", bad_clips[i], strlen(bad_clips[i])));
        CHECK(!z_anim_clip_load(clip, "invalid.zanim"));
        CHECK(!memcmp(clip_copy, clip, sizeof *clip));
    }
    z_free(clip_copy);
    z_free(clip);
    z_scene_free(&scene);
    return 0;
}
