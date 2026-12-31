# Desktop and OpenXR interaction project

Build the optional module and generator, then generate into an empty directory:

```sh
cmake -S . -B build-xr -DZEPHYRA_BUILD_XR=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-xr --target xr_example zephyra_editor zephyra_xr_sdk -j4
mkdir -p /tmp/zephyra-xr-demo
cd /tmp/zephyra-xr-demo
/path/to/build-xr/xr_example
```

Open `XR-Demo.zproject` in the XR-enabled editor. Ordinary **Play** uses the
same scene, WASD planar movement, arrow-key turning and mouse UI. **XR Play**
uses OpenXR tracking and preserves the normal project/desktop controls. The
sample defaults to optional XR: if no compatible runtime/HMD exists, the exported
XR player continues in desktop mode and reports the reason. Enable **Require
runtime** in Project Settings → OpenXR to reject fallback instead.

The generated project contains a walkable/teleportable collider floor, dynamic
grabbable cubes, runtime controller proxy hands, a world-space Canvas, an
original short spatial click beacon with HRTF and editable `.zgraph` assets.
Its volume/language controls persist through normal save APIs, and the FXAA
button exercises live render settings. The XR app saves its quality preference
separately from the project's desktop policy. English, Russian and Japanese
labels use the bundled licensed Latin/Cyrillic/Japanese font subset.

VR controls:

- Left stick/trackpad: navmesh-constrained locomotion; right: snap/smooth turn.
- Aim select at the floor: teleport after reachability/range checks.
- Squeeze next to a dynamic cube: grab; release squeeze to restore physics.
- Aim select at the Canvas: button/slider interaction; UI consumes that ray.
- Left menu: recenter. Profile-specific buttons depend on runtime bindings.
- Stop / Ctrl+P: end editor Play, release objects, restore input/audio/vsync.

Project Settings → OpenXR exposes rig origin, LOCAL/STAGE, clip distances,
comfort, action-map assets, XR effects, mirror, runtime preflight and diagnostics.
Two `.zinput` overrides can remap the existing named actions (`select`, `grab`,
`recenter`, vector `move`) without treating poses as ordinary input axes.

Use Build Game with a matching optional desktop XR SDK. The normal player and
normal AOT object remain separate; XR export selects the `xr/` SDK and rejects
2D-only, Switch or missing XR capabilities. Native source exports link only the
optional module when this project's XR asset enables it. An XR AOT kit includes
separate `player-xr.o`, `player-xr-debug.o` and `libzephyra_xr.a`, covered by the
existing kit manifest. Never mix them with an older core archive.

The two-pass renderer uses the runtime's eye poses/FOV/images, independent eye
histories and occlusion resources, head-centred LOD selection, HDR/shadows/post,
world UI and an optional left-eye desktop mirror. Runtime composition owns
reprojection and lens distortion. AA/SSR/AO/DoF/blur/fog/LUT are exercised by GL
fixtures; blur/DoF/SSR default off for VR comfort. Multiview and foveation are
not enabled without capability-specific implementations.

No physical headset/runtime has been accepted yet. Follow the
[hardware matrix/checklist](../../docs/OPENXR_BACKEND_AND_RIG.md) for native
Windows/Linux, seated/standing, device reconnect, haptics and long sessions.
Monitor FPS and synthetic GL fixture timings do not certify headset refresh.
