# OpenXR headers

Unmodified KhronosGroup/OpenXR-SDK **release-1.1.54** headers, fetched from
https://github.com/KhronosGroup/OpenXR-SDK/tree/release-1.1.54/include/openxr .
The public headers declare Apache-2.0 OR MIT; the upstream Apache license is
included as `LICENSE`. Zephyra uses the Apache-2.0 option.

Only headers are vendored. The optional application module discovers the system
OpenXR loader dynamically. No vendor runtime, device driver or Khronos loader
binary is bundled. Ordinary builds do not compile or link the XR module.
The implementation requests core OpenXR 1.0 plus `XR_KHR_opengl_enable`; the pinned
1.1 headers do not force an installed runtime to implement OpenXR 1.1.

SHA-256 of upstream files:

| File | SHA-256 |
| --- | --- |
| `openxr.h` | `d8bc0c759dbecfbd29901418f809d919f2d1ab6c710ab5fdf5205766fb92910b` |
| `openxr_platform.h` | `0da6b2ca34132704366236cebb9112dee85ae802c529476b902ecf4dcea278fd` |
| `openxr_platform_defines.h` | `59a5369c34013beeea505aa0465768acad558ac016bab3320780e2a653a07bfb` |
| `LICENSE` | `cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30` |
