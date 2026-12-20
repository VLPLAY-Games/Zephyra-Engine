Recast, Detour and DetourCrowd source directories from
https://github.com/recastnavigation/recastnavigation/tree/v1.6.0
Release commit 6dc1667, version 1.6.0 (2023-05-21).
Downloaded from the GitHub tag archive. Zlib license: see License.txt.
Zephyra compiles these sources into its static archive; the public wrapper is
engine/include/zephyra/nav_poly.h. No network download at configure/build time.
Upstream demo, debug renderer, tests and tile-cache module are not included.

Local patch: DetourCrowd/Source/DetourProximityGrid.cpp hashPos2 uses unsigned
multiply/XOR instead of overflowing signed multiplication (found by UBSAN).
All other upstream implementation files are unchanged.
