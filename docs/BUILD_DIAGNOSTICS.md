# Сборка, персональные настройки и диагностика

Окна **Build → Build Window**, **Editor Settings**, **Project Settings** используют общий backend для UI и CLI.

## Сборка

```sh
zephyra_editor --build /path/to/project --release --jobs 4
zephyra_editor --build /path/to/project --debug --jobs 4 --dependencies
```

Без флагов используется Release, персональный лимит jobs либо Auto (до 8 логических процессоров). Это параллелизм компиляции, не CPU affinity. Импорт и компиляция идут последовательно; вложенные CMake-сборки получают один лимит. CLI `--jobs` переопределяет персональную настройку. Аргументы CMake передаются процессу напрямую.

В Build Window доступны профиль, упаковка в `data.zpak` / loose Assets, dependency-only режим, прогресс фаз, отмена, логи и Build and Run. Нативный toolchain должен быть установлен: CMake показывает ошибки обнаружения компилятора. `--target native` — текущая платформа. Cross Linux/Windows и Switch доступны только после реализации toolchain/packager этапа 4; сейчас выводится причина отказа.

Dependency-only экспорт включает start scene, localization, icon, input actions и транзитивные зависимости из базы ассетов. Для путей, вычисляемых во время игры, укажите `dependencies_explicit` в `.zmeta` соответствующего корневого ассета, либо используйте полную упаковку. Компилируются все `.zgraph`; runtime-контент выбирается отдельно. `Build/size-report.txt` содержит размер executable, ассетов и остальных файлов. `generated` и `_cmake` — промежуточные каталоги, не часть поставки игры.

Отмена импорта кооперативная; компиляция прерывает группу дочерних процессов (Windows Job Object / POSIX process group). При закрытии редактор дожидается worker. Исходные ассеты не удаляются. Выходной `Build` является рабочим каталогом сборки: после отмены не распространяйте его как завершённый билд. Отчёт/строка успешного завершения создаются после успешной компиляции.

Метаданные продукта, компании/разработчика, версии и icon path находятся в Project Settings и копируются в `game.zproject`. Иконка окна загружается игроком. Ресурсы `.exe`/`.nro` и проверка этих платформ относятся к этапу 4.

HarfBuzz: Debug использует отладочную информацию; Release, RelWithDebInfo и MinSizeRel отключают только её у HarfBuzz (`-g0` на GNU/Clang). Оптимизации и набор возможностей библиотеки не меняются.

## Editor Settings

Персональные настройки хранятся в user data `ZephyraEditor/settings.txt`; для изолированного запуска задайте `ZEPHYRA_EDITOR_CONFIG`. Переназначение 11 Ctrl+letter shortcuts, настройка сетки Actor preview, тема, масштаб шрифтов UI и скорость fly-навигации применяются сразу. Autosave сохраняет отдельную копию `Library/autosave.zscene` в Edit, пока нет активного редактирования и фоновых заданий. Оригинальный scene-файл не заменяется.

В Cache and Build: лимит compile jobs (0 Auto), путь build cache, Blender executable и перенос Library. Build cache разделяется на каталоги проекта и профиля. Library переносится только в пустой отдельный каталог; проверяются вложенность путей, доступность и свободное место. Общий advisory lock `.zephyra-jobs.lock` защищает от одновременных CLI/UI writers. Редактор блокирует перенос/очистку при своих фоновых заданиях. Старый каталог остаётся `Library.before-move` для отката; ссылка `Library` сохраняет все существующие пути и ключи cook/cache. Для Windows нужна возможность создавать directory symlink. Очистка удаляет только `artifacts` и `cache`, не Assets/историю операций/оригиналы.

Project Settings — общие настройки проекта, сохраняемые в `.zproject`; rendering/lighting помечены как настройки сцены. Есть поиск разделов, Save/Revert и сброс project defaults. Персональные настройки не подменяют общие данные проекта.

## Диагностика

Profiler показывает историю frame time, CPU scopes с ID потоков, статистику рендера и streamed GPU texture bytes. CPU scope API потокобезопасен; начатые в другом frame scopes не зачисляются новому кадру. Захват выключается при закрытии Profiler.

Frame debugger / GPU timing захватывает последний render graph: порядок/зависимости, logical resource lifetimes, mesh draw submissions (indices × instances). Это инспекция захваченных метаданных, не replay отдельных GPU-команд или выбор пикселя. Freeze сохраняет текущий результат. До 2048 mesh submissions; переполнение отображается. Fullscreen post draws представлены пассами, не отдельными mesh-записями.

GPU timestamps используют четырёхслотовый ring. Проверяется availability; получение результата не ждёт GPU. До готовности/при отсутствии entrypoints показывается pending/unavailable. Результаты относятся к завершённому предыдущему захвату, а не текущему CPU frame. Настоящая VRAM residency и GPU-driver allocations этим API не измеряются.

Memory: engine allocator в Debug учитывает live/peak bytes, количество блоков и thread-local allocation tags; snapshot показывает дельту. Сторонние malloc и allocator overhead не включены. В Release hooks аллокатора и runtime console не компилируются. Profiler/render capture активируется только явно редактором/API.

Physics: список collider shapes, активных пар и последних 3D contact events; в Scene gizmos видны все 3D colliders. При захвате сохраняются последние 64 обычных 3D raycast/overlap-запроса; rays рисуются поверх сцены. Batch/snapshot queries для nav bake отдельно не трассируются.

## Консоль

Console разворачивается на всю рабочую область кнопкой Fullscreen; Restore возвращает docking/позицию. Фильтр, история, лог и поиск остаются. Двойной клик копирует строку, Copy visible — отфильтрованные строки. Tab дополняет команды; Up/Down — история. Контекст явно указан: Editor scene или Play runtime.

Общий реестр: `help`, `stats`, `entities`, `render.get <key>`, `render.set <key> <number>`, `get <entity> <variable>`, `set <entity> <variable> <number>`, `pause`, `resume`. Редактор исполняет pause/resume через состояние Play. get/set работают с инициализированными runtime-переменными. Имена аргументов в консоли разделены пробелами; используйте имена Actor без пробелов.

Debug player: клавиша `` ` `` открывает оверлей, F11 переключает половину/весь экран, Escape закрывает. Есть FPS/frame time/draw calls, ввод, Tab, история, прокрутка логов колесом. Пока консоль открыта, keyboard/gamepad actions/mouse не передаются gameplay. ASCII ввод команд; Unicode вывод поддерживается обычным font runtime. Шрифт `DebugConsole.ttf` и его лицензия поставляются только с Debug. В Release нет состояния, шрифта, callback и обработки ввода консоли.
