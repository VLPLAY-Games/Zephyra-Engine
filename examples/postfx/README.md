# 3D postprocessing

Open **Project Settings → Render Pipeline (SRP)**. Effects live in scene policy,
version 2 `.zpipeline` assets, or `ZRenderView3D.pipeline` overrides. Version 1 assets
and scenes without post settings retain the previous rendering behavior.
`Cinematic.zpipeline` enables all effects; tune focus distance and fog for the scene.
`Warm.cube` is an optional display RGB grading example; set its project-relative path
in **Color LUT**. Assets are not copied into a project automatically.

The sequence is multisample geometry/resolve → SSR → volumetric fog → TAA → motion
blur → DoF → HDR bloom → exposure/tone mapping/gamma → LUT → FXAA (if selected).
TAA, FXAA and MSAA are mutually exclusive AA modes. UI is drawn afterwards.

- **MSAA** uses real multisample RGBA16F/depth textures, 2/4/8 samples, clamped to
  GL color/depth sample limits. Depth is resolved before SSAO, and HDR/normal/motion
  data after geometry. Extension edits to resolved HDR/depth are replicated back
  into multisample storage before geometry resumes. Output remains single-sample.
- **TAA** uses an 8-step Halton projection jitter, camera/object/skeleton motion,
  depth rejection, neighborhood clipping and a configurable history weight.
  Assign a stable, nonzero `view.history_id` per view; camera helpers and Scene View
  already do this. ID zero selects FXAA instead of temporal jitter/accumulation.
  Histories are isolated by scene, view ID, output framebuffer and dimensions.
  Resize, policy/projection change, large camera cuts, backwards time, a time gap
  over 0.5 seconds, `reset_history`, and pool eviction invalidate history. For
  smaller teleports or scene replacements at the same address, set `reset_history`.
- **Motion blur** uses a shutter fraction and pixel radius cap. Velocity includes
  camera and rigid transforms, prior skin matrices, and vertex hooks evaluated at
  previous material time. Previous bone transforms are uploaded through a vertex
  texture, preserving GL 3.3 uniform limits. Moving rigid groups temporarily use
  individual draws to retain their distinct previous transforms; stationary groups
  can still instance/batch. Custom geometry changes driven by parameter or texture
  edits require `reset_history`; previous parameter/texture contents are not stored.
- **DoF** uses a signed circle of confusion from focus distance/range and a
  golden-angle gather with a maximum radius in pixels. It approximates foreground
  coverage; it is not an offline lens simulation.
- **SSR** traces 64 bounded view-space steps and refines intersections with five
  binary steps. World normals, roughness and metallic come from material hooks,
  including normal maps. Edge/distance/roughness fades attenuate the specular
  overlay. Existing IBL remains the fallback. SSR cannot reflect offscreen or
  occluded geometry; the overlay approximates the extra reflected contribution.
- **Volumetric fog** integrates world-space exponential height density with
  Beer–Lambert transmittance in 32 jittered samples. Ambient illumination and the
  first directional light contribute; its cascaded shadows modulate scattering.
  Henyey–Greenstein anisotropy controls forward scattering. Local point/spot lights
  do not currently scatter into this medium.
- **LUT** loads standard red-fastest 3D `.cube` files (2–64 entries per axis),
  `DOMAIN_MIN/MAX`, finite samples and optional comments/TITLE. GPU trilinear lookup
  uses texel-center coordinates. Grading operates on tone-mapped gamma RGB with a
  blend strength; it is not an ACES log-input LUT stage. Malformed files log once
  per path change and disable grading. To reload edited content, use **Reload LUT / Reset History** or
  `z_render3d_reload_postfx()`. `z_color_lut_sample` provides the same domain/trilinear sampling on CPU.

Depth/normal/velocity describe opaque and cutout surfaces. Alpha-blended objects
and particles render with MSAA but do not write independent motion/depth, so depth
and temporal effects approximate them using the underlying surface. Fullscreen
sampling is feedback-safe; each effect uses a separate HDR target before copying
back. Surface/history pooling is bounded to eight views. At large resolutions or
many simultaneous cameras, HDR, history and MSAA buffers have a substantial VRAM
cost. `ZRender3DStats` exposes post pass count, actual MSAA samples and history reuse.
