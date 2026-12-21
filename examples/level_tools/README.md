# Level tools demo

Из корня репозитория:

```sh
cmake --build build --target zephyra_editor level_tools_example
mkdir -p build/level-tools-demo
(cd build/level-tools-demo && ../level_tools_example)
build/editor/zephyra_editor build/level-tools-demo
```

Генератор пишет в **текущий каталог** и не перезаписывает существующий `Level-Tools.zproject`. Проект содержит terrain со sculpt и четырьмя albedo-слоями, quad-based башню с inset/extrude, Catmull–Rom ribbon и 126 детерминированных деревьев. Деревья — обычные совместимые renderers для GPU instancing; оригинальные маленькие TGA-текстуры создаются программно, внешних ассетов нет.

Откройте **Window → Level Tools**. Выберите Editable tower для Model, Editable spline ribbon для Spline или Sculpted terrain для кистей. Для Scatter выберите Seeded trees и нажмите Use selected scatter group, затем измените seed и Generate / Replace. Сохраните сцену после изменений. Ctrl+Z/Ctrl+Y возвращают геометрию, высоты и weight maps.

Автоматическая GUI-проверка изменяет и сохраняет проект, поэтому запускайте её на отдельной копии:

```sh
ZEPHYRA_AUTOTEST=leveltools \
ZEPHYRA_SMOKE_SCREENSHOT=/absolute/path/level-tools.png \
build/editor/zephyra_editor build/level-tools-demo
```

Проверка заканчивается на 90-м кадре, в логе должны быть строки `mesh`, `spline`, `sculpt`, `paint`, `scatter/erase Undo/Redo passed` и `all tools saved successfully`.

[Подробное руководство, форматы и ограничения](../../docs/LEVEL_TOOLS.md).
