# Offline asset tools

- meshoptimizer v0.22: https://github.com/zeux/meshoptimizer/tree/v0.22
  Original `src/` and `LICENSE.md`, MIT. Linked into `zephyra_asset_codec` only.
- dr_flac 0.13.3, dr_libs commit `69d777c482775858e8ea8a7b047c9bcd451febc8`:
  https://github.com/mackron/dr_libs/tree/69d777c482775858e8ea8a7b047c9bcd451febc8
  Original `dr_flac.h` and `LICENSE` (MIT/public-domain choice), offline codec only.
- Existing stb_image/stb_image_write provide image decode/PNG/RGBE output.
- Optional external Blender 4.2 LTS is invoked as a separate user-installed program;
  its binaries/Python modules are not included or linked.

No network downloads occur at configure/build/import time. Format scope and test
instructions: [ASSET_PIPELINE.md](../docs/ASSET_PIPELINE.md).
