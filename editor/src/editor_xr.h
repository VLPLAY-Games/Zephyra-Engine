#pragma once
#ifdef ZEPHYRA_HAS_XR
void ed_xr_toolbar();
void ed_xr_settings();
void ed_xr_tick(float dt);
bool ed_xr_render(int width, int height);
void ed_xr_stop();
void ed_xr_scene_change();
bool ed_xr_should_pause();
bool ed_xr_active();
void ed_xr_smoke();
#else
inline void ed_xr_toolbar() {}
inline void ed_xr_settings() {}
inline void ed_xr_tick(float) {}
inline bool ed_xr_render(int, int) { return false; }
inline void ed_xr_stop() {}
inline void ed_xr_scene_change() {}
inline bool ed_xr_should_pause() { return false; }
inline bool ed_xr_active() { return false; }
inline void ed_xr_smoke() {}
#endif
