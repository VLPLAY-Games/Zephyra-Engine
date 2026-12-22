# Level tools demo

From the repository root:

```sh
cmake --build build --target zephyra_editor level_tools_example
mkdir -p build/level-tools-demo
(cd build/level-tools-demo && ../level_tools_example)
build/editor/zephyra_editor build/level-tools-demo
```

The generator writes into the **current directory** and does not overwrite an existing `Level-Tools.zproject`. The project contains sculpted terrain with four albedo layers, a quad-based inset/extruded tower, a Catmull–Rom ribbon and 126 deterministic trees. Trees use ordinary compatible renderers for GPU instancing. Original small TGA textures are generated procedurally; no external assets are required.

Open **Window → Level Tools**. Select Editable tower for Model, Editable spline ribbon for Spline, or Sculpted terrain for brushes. For Scatter, select Seeded trees and choose Use selected scatter group, then change the seed and Generate / Replace. Save the scene afterward. Ctrl+Z/Ctrl+Y restore geometry, heights and weight maps.

The automated GUI check modifies and saves the project, so run it on a separate copy:

```sh
ZEPHYRA_AUTOTEST=leveltools \
ZEPHYRA_SMOKE_SCREENSHOT=/absolute/path/level-tools.png \
build/editor/zephyra_editor build/level-tools-demo
```

The check ends at frame 90. Its log should contain `mesh`, `spline`, `sculpt`, `paint`, `scatter/erase Undo/Redo passed` and `all tools saved successfully`.

[Detailed guide, formats and limits](../../docs/LEVEL_TOOLS.md).
