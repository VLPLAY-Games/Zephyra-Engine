# Zephyra: план этапов 2–5 — версии 1.0.0 и 1.1.0

Статус: план принят к выполнению по два пункта за подход, строго по порядку этапов; отдельные команды владельца могут ограничить пакет одним пунктом. Этап 2 завершён в документированных пределах общего runtime; в этапе 3 выполнены 3.1–3.8 в документированных пределах. Пакет 3.7–3.8 включает отдельный Actor Editor и типизированные переменные. Этап 4 без отдельной команды не начинать. Этап 4 заканчивается выпуском 1.0.0; только после этого начинается этап 5 для 1.1.0 (OpenXR и закрытие оставшихся недоделок).
Это порядок будущей работы, а не список уже реализованных возможностей.
Размеры S/M/L — относительная сложность, не обещание сроков.

## Правила исполнения

- Строгий порядок: этап 2 → этап 3 → этап 4 (релиз 1.0.0) → этап 5 (релиз 1.1.0). Следующий этап начинается только после проверки критериев завершения предыдущего.
- Пункты внутри этапа выполняются в порядке ниже: сначала необходимые данные и runtime, затем инструменты и интеграция.
- Уже существующие системы расширяем с сохранением старых проектов. Не заменяем их параллельными несовместимыми реализациями без необходимости.
- Для каждой системы: формат и владение данными → рабочая реализация → интеграция со сценой/сохранением → пример → проверки корректности и производительности → документация ограничений.
- Минимальные загрузчики, тестовые ассеты и инспектор параметров допустимы вместе с runtime этапа 2. Полноценные визуальные инструменты и импорт-пайплайн относятся к этапу 3.
- Тесты добавляются вместе с функциональностью. Пункт этапа 4 про CI означает полную автоматическую матрицу, а не отсрочку проверок до конца проекта.
- Крупные зависимости предпочитаем изолировать: C API ядра, C++/SDK в инструментах или адаптерах. Декодеры и тяжёлые SDK импорта не должны автоматически попадать в каждую игру.
- Выбор сторонних библиотек предварительный: перед внедрением проверить актуальные API, поддержку платформ, лицензии и размер. Apache-2.0 проекта не отменяет лицензий зависимостей и требования к уведомлениям.
- Выполнять по два следующих пункта текущего этапа за подход; после реализации и проверок — коммит и пуш от имени владельца, затем отчёт. Это явно разрешено владельцем. Остаток этапа завершается до перехода к следующему.

## Текущее основание

По текущим публичным API уже есть: спрайтовые клипы и контроллер состояний 2D; скелетные 2D-меши; именованные Input Actions с простыми привязками и Linux joystick; аудиошины, голоса, fade и декодирование; Canvas с anchors, виджетами и базовым текстом; навигация по сетке высот; импорт glTF; базовые timeline, profiler, build/export и hub.
Это основа для расширения, но не эквивалент новых пунктов: сетка высот не заменяет полигональный navmesh, stereo pan не заменяет HRTF, а наличие окна профайлера не закрывает memory/frame debugging.

## Этап 2. Геймплейные системы

### 2.1. Единый ввод — M

Статус: реализован runtime, совместимость `.zinput` v1/v2, SDL2 на ПК, тесты устройств/actions/remap; libnx-адаптер подготовлен и скомпилирован devkitA64. Физические геймпады/вибрация и Windows/Switch runtime остаются аппаратными проверками этапа 4. Подробности и ограничения: [examples/gameplay/README.md](examples/gameplay/README.md).

Почему первым: управление персонажем, UI и примеры остальных систем должны использовать одинаковые действия.

1. Отделить устройства от действий: стабильные идентификаторы устройств, несколько геймпадов/игроков, события подключения и отключения.
2. Развить `.zinput`: button/value/vector2, карты и контексты Gameplay/UI, composites, приоритеты, корректные pressed/released при переключениях.
3. Runtime remap с отменой, обнаружением конфликтов, сохранением пользовательских overrides и восстановлением defaults.
4. Radial/axial deadzones, пороги триггеров, нормализация и кривые стиков.
5. Адаптеры ПК: выбрать согласованную схему SDL Gamepad и/или XInput без двойного учёта устройств. Gamepad API браузера подключать только при появлении web-target: это не обязательный backend нативного ПК.
6. Общий интерфейс вибрации с capabilities, длительностью, остановкой при disconnect; отдельное описание частот/амплитуд HD Rumble.
7. Подготовить изолированный libnx-адаптер Joy-Con/Pro Controller, конфигурации пар/одиночных контроллеров и контракт hot-plug. Полная интеграция и проверка Switch — в 4.3.

Готово: remap работает после перезапуска; отключение не оставляет зажатые действия; подключение во время игры корректно; клавиатура, мышь и доступные ПК-геймпады проверены.

### 2.2. Анимация 3D — L

Статус: реализованы `.zanim3d`, glTF sampling/skinning, 1D/2D blends, state machine, crossfades/layers/masks, события, root motion, two-bone/FABRIK с ограничениями, explicit retargeting. Интегрированы сцена, сериализация, inspector и exported player. Визуальное создание графов/ригов остаётся в этапе 3. 2D blend использует distance weights; retargeting — явные карты/reference poses; auto-foot-placement и полный humanoid auto-mapper не заявляются. Подробности: [examples/gameplay/README.md](examples/gameplay/README.md).

1. Единые данные skeleton/bind pose/inverse bind/clip, sampling TRS и GPU skinning с CPU-эталоном для тестов. Минимально загрузить glTF skin/animation, если текущий импорт их не покрывает; FBX/USD остаются в этапе 3.
2. Pose buffer и оценка графа без выделения памяти на каждом кадре; обработка отсутствующих треков и масштабов.
3. Crossfade, blend trees 1D/2D, слои, маски костей и additive poses.
4. State machine 3D: параметры, triggers, exit time, прерываемые переходы, синхронизация циклов. Старый 2D-контроллер остаётся читаемым.
5. Анимационные события: время, циклы, переходы, пропуск нескольких циклов большим dt, защита от повторов; вызовы через очередь после оценки графа.
6. Root motion: извлечение delta translation/rotation, передача контроллеру движения/физике, режим in-place; согласовать fixed update и render interpolation.
7. Two-bone IK и FABRIK: pole vector, ограничения, недостижимая цель, веса; этап решения после смешивания поз.
8. Retargeting: явная карта костей, reference pose, различия пропорций и масштабов, компенсация root/hips. Начать с понятного humanoid-профиля, затем произвольные карты.

Готово: управляемый персонаж ходит/бежит через blend tree, меняет состояния, двигается root motion с коллизиями, ставит ноги IK, воспроизводит события и использует один клип на двух разных ригах.

### 2.3. ИИ и полигональная навигация — L

Статус: runtime выполнен. Recast/Detour/DetourCrowd 1.6.0 через C API, behavior trees/blackboard, LOS/слух/память, scene AI Agent, движение/анимация, сохранение `.zbt`/`.znav` и инспектор. Подробные границы: [пример и документация](examples/ai_audio/README.md). Старый grid API сохранён. Dynamic tile carving, потоковая загрузка тайлов, редактор off-mesh gizmo и визуальные деревья не заявляются; игровые прыжки/root-motion controllers используют C API и собственную логику.

1. Blackboard и behavior trees: sequence/selector/parallel/decorators, running/success/failure, корректные abort/reset и бюджеты обновления.
2. Сенсоры: зрение через spatial query + line of sight, слух через события, команды/фильтры/память и разнесённая по кадрам частота проверок.
3. Полигональная навигация: предпочтительный кандидат Recast/Detour через C-обёртку; bake из геометрии, rasterization, clearance, erosion, regions, contour/polygon/detail mesh, tiles.
4. Запросы nearest polygon, path corridor, funnel, area costs, masks; навигация по этажам, лестницам и мостам. Версионируемые запечённые данные.
5. Off-mesh links: одно-/двусторонние связи, условия доступности, стоимость, передача управления специальному действию прыжка/двери/лестницы.
6. Steering и crowd: seek/arrive/separation, local avoidance, ограничения ускорения/скорости, очередь запросов пути и восстановление после блокировок.
7. Связать ИИ с Input-независимыми командами движения, анимацией и физикой; не перемещать тело одновременно навигацией и root motion.

Готово: группа агентов проходит многоуровневую сцену, обходит препятствия и использует off-mesh переходы; поведение прерывается сенсорами; известны CPU/память при нескольких размерах толпы.

### 2.4. Аудио — M

Статус: runtime выполнен. SPSC-команды и callback без mutex/I/O/allocator, 256 logical / до 64 real voices, streaming WAV/OGG из loose/zpak, seek/loop/fades, шины с routing/EQ/sends/reverb/snapshots, синтетическая FIR HRTF, `.zaudioevent`, настройки источников в сцене/инспекторе. HRTF аналитическая, без измеренных HRIR-данных; MP3 пока только clip decode. Native Windows/Switch и субъективная проверка пространственного звучания на реальных наушниках остаются платформенной проверкой. [API, пример, форматы и ограничения](examples/ai_audio/README.md).

1. Разделить control/audio/decoder threads: очередь команд, устойчивые voice handles, отсутствие файлового I/O, блокирующих операций и выделений памяти в callback.
2. Streaming музыки: фоновые декодеры, кольцевые буферы, seek/loop/crossfade, обработка underrun и ограниченный бюджет памяти.
3. Микшер: иерархия шин, sends, snapshots, EQ, reverb, плавное изменение параметров и защита от clipping.
4. 3D spatial audio и HRTF через изолированный backend; проверить происхождение и лицензию HRIR-данных; сохранить дешёвый режим для ограниченных платформ.
5. Приоритеты, voice stealing, virtual voices и лимиты; корректное продолжение виртуального источника.
6. Собственные audio event assets: случайные варианты, параметры, слои, routing, cooldown/concurrency. «FMOD/Wwise-подобные» означает модель событий, а не совместимость с их банками.
7. Подключить события анимации и ИИ; offline mix-тесты, контроль пиков/затухания и поведения при потере устройства.

Готово: музыка не декодируется целиком в RAM; эффекты/пространство слышимы и проверяемы; перегрузка голосов управляемая; события работают в standalone игре.

### 2.5. Runtime UI и локализованный текст — L

Статус: реализован общий runtime. HarfBuzz 8.3.0 + SheenBidi 2.6 + libunibreak 6.1 встроены в libzephyra; Unicode shaping/bidi, fallback `.zfont` v1, динамические атласы, кластеры/caret/hit testing, XIM/IMM preedit API. Flex row/column/wrap с min/max и grow/shrink, retained geometry cache, display scale, стили/темы и transitions, типизированные двухсторонние bindings с generation handles, UI.* action navigation, scroll/clipping, анимации value/size/offset/alpha, transactional `.zloc` v1 с plural/named formatting. Старые Canvas и сцены читаются. Минимальный инспектор показывает flex; полноценные UI/theme authoring tools не начинались. [Пример, API, форматы и ограничения](examples/runtime_ui/README.md).

Границы: документированное фиксированное CSS-подмножество; 127 байт legacy widget text; integer plural rules для перечисленных языков вместо полного ICU MessageFormat; нет color emoji/variable font axes/OS accessibility. Native XIM/IMM composition требует отдельной проверки с действующим IME-сервисом; здесь проверен общий preedit/commit поток и отсутствие случайного submit при IME Enter. Windows runtime и аппаратный gamepad/Switch остаются проверками этапа 4. Обычный экспорт примера исполняет языковые/аудио графы и UI input actions; custom C host-кнопки Remap/Wave доступны в standalone примере и отключены в обычном экспортном fixture.

1. Сначала текст: Unicode, font fallback и динамический кэш глифов; кандидаты FreeType + HarfBuzz + Unicode bidi/line-break библиотека, с проверкой лицензий и размера.
2. Shaping, bidi, переносы, hit testing и caret по текстовым кластерам; IME composition через платформенный интерфейс. CJK, арабский/RTL и смешанный текст, а не просто расширенный набор символов.
3. Flex layout: row/column, grow/shrink, basis, wrap, gap, min/max, align/justify, padding/margin; dirty/invalidation. CSS-подобное поведение с документированным подмножеством, не весь CSS.
4. Стили и темы, состояния виджетов, наследование и overrides; масштабирование/DPI и совместимость старого anchored Canvas.
5. Фокус, навигация действиями ввода, scroll/clipping, обработка указателя и геймпада.
6. Типизированный data binding с уведомлениями об изменениях и контролем lifetime, без полного обхода данных каждый кадр.
7. UI-анимации: transitions, easing, отмена/смена состояния, обновление layout только при необходимости.
8. Таблицы локализации: fallback, множественные формы и форматирование, смена языка в рантайме; font assets для выбранных языков.

Готово: одно меню настроек управляется мышью и геймпадом, меняет bindings/аудио, перестраивается при разных размерах окна и корректно показывает кириллицу, CJK и RTL с вводом текста.

### Критерий закрытия этапа 2

Общий standalone-пример объединяет персонажа, ИИ, анимацию, звук и локализованный UI. Работают сохранение/загрузка новых данных и старые сцены. CPU/GL-регрессии и доступные санитайзеры проходят; измерены frame time и память. Полноценные редакторы этих систем ещё относятся к этапу 3.

Зависимость Switch фиксируется явно: этап 2 закрывает общий API, изолированный адаптер и доступные compile/mock-проверки; реальные Joy-Con/HD Rumble не объявляются проверенными до 4.3. Если требовать аппаратной проверки Switch уже для закрытия этапа 2, строгий запрет переходов делает исходный порядок невыполнимым — это ограничение самого плана.

## Этап 3. Редактор и пайплайн ассетов

### 3.1. Asset database, импортеры и Library — L

1. Стабильный asset ID и metadata, реестр типов, typed references, зависимости, миграция старых path references. Это основание безопасных переносов и поиска использований.
2. Library cache: ключ source hash + import settings + версия импортера/формата + target profile; зависимости, инвалидация, фоновые задания, отмена, атомарная публикация результатов.
3. Профили платформ: Max In-Game Resolution, resize, color space, normal maps, mipmaps, target compression; обработанные копии реально занимают меньше места на диске и в build.
4. Оригинал сохранять отдельно от производных. Уменьшение самого исходника — отдельная явная операция с backup/preview, не побочный эффект изменения import settings. Поведение точно описать, а не обещать полную идентичность UE.
5. Импортеры по порядку: существующие форматы/glTF → текстуры и аудио → Aseprite/PSD → FBX → USD. FBX/USD — форматы сцен/моделей, не текстур; включить mesh/rig/animation/material mapping, систему координат и units.
6. Выбрать отдельные adapters/tools для FBX/USD; определить поддерживаемые подмножества, версии, анимацию и потери конвертации. Не обещать произвольный PSD/FBX/USD без списка возможностей и fixtures.
7. Batch settings, reimport, thumbnails/previews, диагностика ошибок и отчёт о стоимости ассета.
8. В настройках Static Mesh: автоматическое упрощение с задаваемым процентом сокращения треугольников/полигонов (0% — исходная геометрия), preview и фактические счётчики до/после. Генерация цепочки LOD с отдельным процентом и порогом переключения для каждого уровня; сохранение границ, UV-швов, нормалей и material slots по настраиваемым ограничениям. Оригинал сохранять, упрощённые меши хранить как производные в Library и включать параметры в ключ cache; поддержать batch/reimport, отмену и платформенные профили. Runtime использует существующую систему LOD. Для триангулированных ассетов явно показывать, что polygon count совпадает с triangle count; недостижимый процент из-за ограничений сообщать, показывая фактический результат.

Готово: повторный импорт использует cache; изменение зависимости переимпортирует нужные результаты; один исходник даёт разные размеры/форматы для профилей; исходник не теряется.

Статус: **3.1 реализован в документированных пределах**. Инструкция и список форматов/ограничений: [docs/ASSET_PIPELINE.md](docs/ASSET_PIPELINE.md). В редакторе отдельное окно **Window → Asset Import**: фоновый импорт при открытии проекта, пакетные profile settings, reimport/cancel, оригинал/производная/LOD preview, фактические счётчики и диагностика. Build Game/CLI используют cooked assets, а не исходные файлы. Стабильные versioned `.zmeta`, реестр типов, typed ID references и совместимость legacy paths; автоматическая миграция создаёт registry identity, не переписывает пользовательские строки вслепую. Runtime понимает ID в VFS/model/font/compiled-script dispatch. Операции Content Browser из 3.2 не добавлялись.

Library использует content/settings/dependency hashes, версии схемы/импортеров и target profile; циклы, повреждённый cache, изменённые во время импорта источники и отмена проверяются. Результаты — неизменяемые поколения с атомарным указателем; force reimport не удаляет используемое старое поколение. Metadata/export writers защищены OS lock. Источники остаются в Assets; явное уменьшение исходного PNG сначала создаёт preview, затем проверяет hashes и сохраняет byte-exact backup вне Library. Автоматический cleanup старых поколений/перенос cache остаётся в 3.7.

PNG/JPEG/BMP/TGA, HDR RGBE, flattened RGB8 PSD raw/RLE, строгий RGBA Aseprite subset со sheet/`.zanim`, WAV/OGG/MP3 и FLAC → PCM16 WAV. glTF/GLB сохраняют geometry/node transforms/materials/skin/animation, готовят и встраиваемые текстуры; старые full-resolution BIN payloads удаляются. FBX/USD через отдельный Blender **4.2 LTS**: реальными original fixtures проверены FBX 7400 и USDA, материал, две кости, веса и анимация; непрямые USD binary composition dependencies могут требовать `dependencies_explicit`. Это не обещание произвольного lossless PSD/FBX/USD. Python 3.8+ нужен только host/editor tooling; Python/Blender не нужны игре. Кодеки и scripts поставляются рядом с editor.

Static OBJ/glTF/GLB и статические результаты адаптера используют meshoptimizer **0.22**: процент, относительная ошибка, configurable border lock, сохранение UV/hard-normal seams, UV2/color streams и material primitive boundaries; до трёх LOD с отдельными расстояниями, автоматически используемых renderer. Для skin/morph/animated meshes static reduction отклоняется. У тестовой сетки **512 → 256** треугольников, LOD1 **128**, LOD2 при запросе 90% — **62** с явным `limited_by_constraints`; исходник не меняется. Старый OBJ renderer по-прежнему использует материал компонента; runtime material slots поддерживаются через glTF.

Профили desktop/switch/mobile ограничивают реальное разрешение; sRGB фильтруется в linear light, normal maps перенормализуются, mipmaps реально загружаются обычным texture cache из Library/loose export/.zpak. Проверочная PNG **2048×2048, 16 784 447 байт → 512×512, 1 049 316 байт** base PNG; все производные вместе ~1.46 MB. Исходные байты сохранены. GPU base RGBA8 уменьшается с 16 MiB до 1 MiB. Compression сейчас PNG/RGBE; **BC/ASTC/ETC не реализованы**, неизвестные настройки отклоняются. Embedded glTF/streamed textures используют существующий runtime GPU-mip path после cooked base. Выбор целевой платформы полного build UI остаётся в 3.7/этапе 4.

Проверки: CTest **50/50**, включая **9** выполненных OpenGL-проверок и настоящий Blender adapter test; **40/40** CPU под ASAN/UBSAN. Новые тесты: `asset_manifest`, `asset_import_pipeline`, `asset_import_blender` (при настроенном Blender), `asset_import_gl`; проверяются ID/types/compiled scripts, corrupt cache/dependency invalidation/cycles, lock/cancel, profiles, сохранность originals и backup, PSD/Aseprite/FLAC, OBJ/glTF LOD и vertex streams, фактические GL normal mip pixels и runtime LOD/override в Library и loose export. Редакторный GUI smoke и Release `.zpak` export/player проверены отдельно. **Пункт 3.1 завершён; по следующей команде владельца выполнен 3.2.**


### 3.2. Content browser — M

Поиск/фильтры/метки → зависимости и «кто использует» → перенос/переименование с обновлением реестра → безопасное удаление с просмотром ссылок → расширяемое ПКМ-меню создания всех зарегистрированных типов и файловых операций. Переносы обновляют сериализованные ссылки там, где ещё остались пути, и поддерживают rollback.

Для звуковых файлов: кнопка Play поверх миниатюры появляется при наведении, клик запускает предпрослушивание, повторный клик останавливает. Отображать playing/stop, длительность и громкость preview; не запускать звук просто от наведения, не создавать голоса каждый кадр; остановить preview при смене проекта/удалении ассета. Preview использует отдельную editor-аудиошину.

Предпросмотр изображений: открытие `.png`, `.jpg`/`.jpeg` и `.ico` из Content browser в отдельной вкладке редактора; масштабирование, pan, fit/1:1, шахматный фон прозрачности, размеры и сведения о формате. Для ICO — выбор встроенного размера/кадра и поддержка PNG/DIB-вариантов; ошибки декодирования показывать в preview. Просмотр не изменяет исходник.

Предпросмотр шрифтов: открытие поддерживаемых font assets (как минимум TTF/OTF), редактируемый образец текста, размер и доступные начертания, сведения о покрытии и отсутствующих глифах. Использовать shaping/fallback из 2.5; показывать CJK, RTL и смешанный текст так же, как в runtime, с явным обозначением подстановочного шрифта.

Статус: **3.2 реализован в документированных пределах**. [Руководство](docs/CONTENT_BROWSER.md): поиск с Unicode casefold и фильтрами по типам/меткам, зависимости/«кто использует» (включая настройки проекта), копирование path/ID, move/rename папок и файлов с сохранением ID и обновлением сериализованных ссылок, duplicate с новым ID, безопасное удаление и расширяемые проектными шаблонами ПКМ-меню. Индексация/файловые команды работают в фоне с отменой и общим writer lock; journal восстанавливает исходники/метаданные при ошибке, отмене или прерванном процессе. Чистые документы перезагружаются; единый Undo остаётся в 3.3.

Preview: отдельная editor-аудиошина, hover Play/Stop, один голос, длительность/громкость; dockable PNG/JPG/ICO с zoom/pan/fit/1:1/шахматным фоном и выбором PNG/BI_RGB DIB-кадров; TTF/OTF/.zfont с реальным runtime shaping/fallback, образцом, размером, family/style, покрытием и счётчиками отсутствующих/подставленных глифов. Ограничения: неизвестные бинарные ссылки не переписываются; FBX/USD требуют свежего discovery и блокируют неподдерживаемые переносы; ICO compression/collections/variable-font axes не добавлялись. Кэш шрифтов сохраняет лимит runtime 64 face/size.

Проверки пакета: **53/53 CTest**, включая **9 выполненных OpenGL**; **43/43 CPU под ASAN/UBSAN**. Новые `content_browser` (13 сценариев), `content_assets` и `ico_decode`; GUI smoke изображений/ICO и CJK/RTL-шрифтов. По завершении пакета 3.2 работа была остановлена; 3.3 выполнен по последующей отдельной команде.

### 3.3. Сцены и единая история редактирования — M

1. Общая система editor commands/transactions: scene, components, hierarchy, assets, материалы/графы; группировка drag-операций и ограничение истории по памяти. Undo/redo покрывает изменяемые редакторские данные; внешние операции с необратимыми последствиями явно выделены.
2. Multi-select/multi-edit со смешанными значениями и корректными undo; stable entity IDs.
3. Prefab variants: наследование, overrides, nested dependencies, защита от циклов, rebase изменений базового prefab.
4. Additive loading: отдельные scene instances, namespaces ID, lifecycle, ссылки между сценами и unload.
5. Scene streaming поверх additive: async prepare, main-thread activation, cancel, приоритет/бюджет, освобождение ресурсов с учётом общих ссылок.
6. Viewport quality/debug modes и snapping к сетке/углу/поверхности, единый undo для gizmo.

Готово: несколько сцен и variants сохраняются/перезагружаются; операции отменяются; streaming не блокирует кадр длительным импортом и не оставляет висячие ссылки.

Статус 3.3: реализован базовый контракт и редакторская интеграция в [документированных пределах](docs/SCENE_EDITING.md): общий ограниченный Undo для документов и журналируемых Content Browser операций; stable IDs; mixed multi-edit трансформаций/активности/общих mesh-параметров; prefab variants и сопоставление детей по source ID; независимые scene instances, ссылки/выгрузка, async prepare с отменой/приоритетом/CPU-бюджетом; окно Scenes и `.zscenes`; 3D quality/wireframe/surface snapping. Ограничения явно перечислены в руководстве: property-level/structural prefab patches, полная reflection multi-edit, автоматическое объединение игровых physics/nav/script миров, GPU prewarming и Undo внешних/native Save/bake/import операций не заявляются реализованными. На момент закрытия 3.3 пункт 3.4 ещё не начинался; его последующее выполнение отражено ниже.

Проверки 3.3: **54/54 CTest**, включая **9 реально выполненных OpenGL**; **44/44 CPU ASAN/UBSAN**. Новый `scene_editing`, 14 сценариев `content_browser`, GUI smoke Undo/Redo и mixed multi-edit в 3D.

### 3.4. Инструменты уровня — L

Общий selection/commands → spline curves и редактирование точек → mesh modeling (vertices/edges/faces, extrude/inset/merge, normals/UV, collider rebuild) → terrain height/sculpt и слои текстур → scatter/foliage по surfaces/splines/terrain с seed, masks, density и erase. Использовать существующие LOD/instancing/streaming. Перестраивать collision/nav bake только для изменённых областей. Демо включает сохранение и undo каждого инструмента.

Статус 3.4: реализован в [документированных пределах](docs/LEVEL_TOOLS.md). Window → Level Tools: выбор vertices/edges/faces и viewport drag вершин; convex polygon extrude/inset/split/merge, hard normals/planar UV, OBJ bake и обновление box collider изменённого объекта; Catmull–Rom control points/closed curves/ribbon; sculpt raise/lower/smooth/flatten и четыре albedo-слоя с нормализованной RGBA weight map; seed/mask/density/slope/height/spacing scatter по rigid surfaces/terrain и вдоль spline, сохранённый `.zscatter`, sphere erase, обычные renderers с существующим GPU instancing/LOD/streaming. Независимые версии исходников/height/weights дают общий Undo/Redo. Authoring component сохраняется/копируется/участвует в prefab overrides; Content Browser обновляет ссылки. [Генератор 3D-проекта](examples/level_tools/README.md).

Навигация: новый независимый regional Recast bake растеризует только пересекающие dirty bounds тайлы и border, копируя остальные. Окно сравнивает геометрию по persistent IDs; terrain помечается консервативно целиком. Grid/vertical bounds фиксированы полным bake; после загрузки `.znav`, при off-mesh links/area overrides или расширении bounds нужен Full bake. CPU-сбор геометрии остаётся общесценовым. Тест: 1 из 36 тайлов, около 0.7 мс на этой VM (маленькая fixture, не игровой benchmark).

Границы 3.4: box collision proxy вместо точной mesh collision; не CSG/полный DCC; конвертация mesh регенерирует UV seams; ribbon с world-up без transport frames/banking; terrain albedo печётся в 512×512 и выбранный terrain перестраивается целиком; нет GPU terrain patches/per-layer normals/roughness. Scatter — сохранённые child renderers, до 4096 попыток в UI, upright placement, проекция на rigid OBJ/primitives/terrain; erase задаётся сферой из панели. Нет непрерывной foliage erase/paint кисти, compact instance assets, автоматической регенерации и GC промежуточных revisions. Эти продолжения занесены в 5.7, а не объявлены готовыми.

Проверки 3.4: **56/56 CTest**, включая **10 реально выполненных OpenGL**; **45/45 CPU ASAN/UBSAN**. `level_tools`: modeling/spline/height/weights/scatter/nav region, ошибочные данные, scene/authoring prefab round trips; `level_tools_gl`: реальные пиксели слоёв, возврат прежней карты, GPU instancing. Content Browser — 15 сценариев. GUI smoke проверяет Undo/Redo mesh, spline, sculpt, paint, scatter creation/erase и сохраняет сцену. Обычный Release-export 3D-примера собран, настоящий player открыл окно, отрисовывал сцену и штатно закрылся с кодом 0. На момент закрытия 3.4 пункт 3.5 ещё не начинался; следующий пакет отражён ниже.


### 3.5. Анимационные инструменты — M

Общий curve editor → Timeline с animation/audio/event/property/camera tracks, scrubbing и сохранением → камеры follow/look-at, damping, blends и collision → визуальный 3D animator/blend-tree/retarget editor → визуальное создание костей 2D/3D, bind pose, weight painting/normalization и preview skinning. Эти инструменты используют runtime этапа 2; для отсутствующих API не создают отдельную модель исполнения. Bake/export результатов через Library.

Статус 3.5: реализован [пакет анимационных инструментов](docs/ANIMATION_ACTORS.md). Timeline: 3D TRS, property/FOV/light/animator tracks, event → script function, camera blends, общий curve sampler/editor и безопасный scrub. Perspective rig: follow/look-at/damping и collider ray clearance. Window → Animation Tools / Actor Classes: state/transition и blend-tree diagrams, редактирование настоящего runtime controller с parameters/layers/masks/events/IK; независимые CPU rig documents 2D/3D, child bones/bind pose, clip keys, normalized four-influence paint, skinning/retarget preview. glTF export сохраняет поддерживаемые channels/skins/material factors/base-color+normal images, повторный round trip не раздувает node hierarchy. `.zskel2d`/`.zretarget` сохраняются с проверкой runtime-загрузчиком. Общая история включает rig/weights/animation channels. [Самодостаточный пример](examples/animation_authoring/README.md) → обычный Library import/cook → Release export.

Границы 3.5: curve interpolation ограничена Linear/Step/Smooth существующего runtime; skeletal paint — CPU/X-ray с четырьмя influences; glTF export поддерживаемой модели не переносит неизвестные extensions/morph targets/неподдерживаемые texture slots; camera collision — ray + clearance, не sphere sweep, Look At без повёрнутого parent. State machine preview использует обычный Play; pose preview — существующие sample/skin/retarget API. Save/Export файлов отдельно от Undo документа в памяти. Это явно описано в руководстве.

### 3.6. Actor-классы, наследование визуальных скриптов и runtime settings — M

Сначала ввести собственный Actor как создаваемый ассет класса: root transform, иерархия компонентов, Static Mesh, Skeletal Mesh, colliders, audio, lights и scripts; окно редактирования состава и preview, размещение экземпляров в сцене, exposed properties и instance overrides. Это составной игровой объект по аналогии с Actor/Blueprint в UE, а не обязательное копирование названий и внутреннего устройства UE.

Наследование классов визуальных скриптов: один явный parent, унаследованные компоненты/переменные/функции/события, override с вызовом parent, defaults и ограничения редактирования inherited-компонентов; предотвращение циклов, распространение изменений базы, сохранение overrides, корректные ссылки при переименовании. Различать наследование класса, prefab variants и экземпляр объекта; определить единую модель вместо трёх несовместимых механизмов. Минимальный контракт классов/компонентов проектировать вместе с 3.3, полноценный editor и исполнение — здесь.

Типизированные pins и совместимость старых `.zgraph` → математика/массивы → save/file API с границами project/user storage → ноды input/animation/audio/AI/physics/UI → quality/render settings. Настройки разрешения, теней, TAA/FXAA/MSAA, DoF, fog, LUT применяются через проверяемый общий API, с capabilities платформы, безопасным пересозданием GPU-ресурсов и сохранением выбора пользователя. Генерируемый код и editor preview должны исполнять одинаковую семантику.

Статус 3.6: реализован [общий контракт Actor/graph/runtime settings](docs/ANIMATION_ACTORS.md). `.zactor` — отдельный asset type поверх стабильной scene/prefab composition: root/components, authoring в Hierarchy/Inspector/Scene viewport, создание/размещение/parent class, component-group overrides, Apply с сохранением parent и запрет удаления/переподчинения inherited components в editor. Exposed numeric instance values сохраняются по именам и применяются до OnStart. Graph parent/defaults/function/event overrides и Call Parent разрешаются общим resolver для Play/C; cycle/depth/capacity validation. Старые graphs без parent сохраняют node IDs. Content Browser переносит class/parent graph refs.

Ноды: Integer/To Integer, расширенная математика, bounded numeric arrays, project-read/user-read-write text API, validated render get/set, LUT, resolution host requests и сохранение user graphics. Существующие input/animation/audio/AI/physics/UI ноды используют runtime этапа 2. Texture/target reallocation выполняет renderer на границе кадра, MSAA ограничивается device support. Роли Actor class/prefab variant/scene instance различаются, данные и refresh общие.

Границы 3.6: overrides остаются component-group (property-level structural patching из ограничений 3.3 не объявляется готовым); class preview — обычный редактируемый экземпляр в authoring-сцене. Parent Actor не создаёт автоматически child script graph. Exposed values — numeric, текст — существующие именованные text variables; native filesystem API не является API чтения всех файлов `.zpak` или sandbox недоверенного native кода. Лимиты и поддерживаемые render keys приведены в руководстве. Пункты 3.7/3.8 и платформенные порты этапа 4 не начинались.

Проверки общего пакета **после реализации 3.6**: **58/58 CTest**, в том числе **11 реально выполненных OpenGL**; **46/46 CPU ASAN/UBSAN**. Новые `authoring`/`authoring_gl`, 16 сценариев Content Browser, генерация/компиляция всех контекстно допустимых graph nodes и существующий interpreter/C parity, GUI smoke общего Undo/Redo bind pose/Actor properties и сохранения. Самодостаточный animated Actor demo проходит обычный standalone Release export; native player проверен отдельно. Результаты и ограничения включены в аудит 5.1/5.7, без переноса ещё не выполненных 3.7/3.8.

### 3.7. Build window, Editor Settings и Project Settings — M — реализовано

Сделать отдельные Editor Settings и Project Settings в общем понятном меню настроек. Editor Settings: персональные тема/масштаб UI, shortcuts, навигация Viewport, autosave, пути к инструментам и настройки preview; сохранять в user config, не навязывать всем участникам проекта. Project Settings: общие defaults ввода/графики/аудио/локализации, target/build profiles и метаданные; хранить в проекте и включать в контроль версий. Поиск по настройкам, reset, подсказка области действия, live apply либо явное указание необходимости перезапуска.

В Editor Settings добавить вкладку «Кэш и сборка»: выбор каталога Library/обработанных ассетов и временного build cache, отображение занятого места, очистка и безопасный перенос с проверкой доступности/свободного места. Не удалять исходные ассеты; согласовать layout и ключи cache с 3.1, исключить конфликт одновременных заданий при смене пути. Здесь же — лимит параллельных задач сборки: Auto или заданное число доступных логических процессоров, с отображением доступного количества; передавать лимит общему CLI/UI build backend и вложенным сборкам, избегая перемножения параллелизма. Это лимит compile jobs, а не закрепление процессов за физическими ядрами. Настройки персональные, сохраняются между запусками; CLI может явно переопределить лимит.

Один build backend для CLI/UI → target/profile/toolchain discovery → Release/Debug → `.zpak` или loose files → dependency-based inclusion → progress/cancel/logs → size report (executable/assets/dependencies) → product/version/developer/icon в Project Settings. Предусмотреть Windows/Switch capabilities, но полноценные порты оставить этапу 4; недоступные targets показывают причину. Метаданные иконок преобразуются под `.exe`/`.nro` соответствующим target packager.

Результат 3.7: отдельные Build / Editor Settings / Project Settings; Release/Debug, pack/loose, dependency-root closure, CLI/UI backend, jobs, прогресс фаз/отмена/logs, size report. Персональная конфигурация, 11 переназначаемых Ctrl+letter shortcuts, тема/font scale, fly speed, preview grid, autosave, build cache/tool paths; Library relocation с space/path checks, общим process lock и rollback copy. Project defaults остаются version controlled. HarfBuzz: Debug с символами, остальные конфигурации без его debug sections; дополнительных оптимизаций нет. Полный workflow и ограничения: [BUILD_DIAGNOSTICS.md](docs/BUILD_DIAGNOSTICS.md).

Границы: UI/CLI native target; cross toolchains и embedding exe/nro icons — gates этапа 4. Dependency mode требует explicit dependencies для вычисляемых runtime-путей. Library relocation использует directory link, на Windows нужны соответствующие права; предыдущий cache не удаляется. Cancel не объявляет рабочий Build пригодным к поставке.

### 3.8. Отладочные инструменты — M — реализовано

Развить существующий profiler: CPU thread scopes, неблокирующие GPU timestamp queries → frame debugger по render graph/passes/resources/draws → physics shapes/contacts/queries → allocation tags, CPU/GPU memory estimates и snapshots → Debug-only runtime console с командами, FPS/frame time/draw calls. Учесть, что GPU queries могут быть недоступны или давать delayed/disjoint results. Проверить отсутствие console/debug capture overhead в Release.

Консоль и логи редактора разворачиваются на всю рабочую область/весь экран и возвращаются в прежнее расположение; Debug-консоль игры также поддерживает полноэкранный режим. Сохранить фильтры, поиск, прокрутку и выделение/копирование логов при переключении. Поле ввода команд, история, автодополнение и справка используют общий реестр команд редактора/Debug runtime с явным контекстом исполнения; полноэкранный режим не теряет фокус ввода и не передаёт нажатия игровому управлению.

Результат 3.8: потокобезопасные CPU scopes, ring GPU timestamp queries с availability (без ожидания), metadata frame debugger render graph/passes/logical resources/mesh submissions и freeze; physics collider/pair/contact/query inspection; Debug allocator tags/live/peak snapshots, GPU texture/target estimates. Общий command registry, editor console fullscreen/restore/filter/copy/history/completion, Debug player console с FPS/frame time/draw calls, F11 и блокировкой gameplay input. Release player не содержит runtime console и не вызывает debug-capture hooks. Это не GPU command replay/pixel history и не измерение driver VRAM residency. Подробности: [BUILD_DIAGNOSTICS.md](docs/BUILD_DIAGNOSTICS.md).

Дополнение Actor к пакету: двойной клик открывает изолированный Actor Editor, drag/drop размещает экземпляр в 2D/3D Scene; class components/preview/graph/defaults, child class / explicit child graph, typed instance overrides. Float/int32/bool/Unicode char/String/Actor reference/Vector3/Array/Double/int64; typed Get/Set, class/name lookup + count/index iteration, cross-Actor variable/string/array access и typed copies. Границы контейнеров, numeric conversions и ссылки между сценами: [ANIMATION_ACTORS.md](docs/ANIMATION_ACTORS.md). Snapshot histories уровня и class workspace разделены; файлы сохраняются явно.

Проверки пакета 3.7–3.8: общий CTest 59/59 (11 реальных OpenGL-сценариев), ASAN/UBSAN CPU 47/47; GUI Actor isolation/components/Undo/Redo/save, settings persistence/lock/cache relocation+rollback, cancel process group; standalone Debug console stats/pause/resume/F11/shutdown, Release zpak build/player. Финальные логи — build/stage3738-* (не входят в исходники).

### Критерий закрытия этапа 3

Новый тестовый проект создаётся и проходит полный цикл через редактор: import → поиск/перенос ассетов → сцены/prefabs/terrain → анимация/графы → standalone build → диагностика. Проверены холодный/тёплый импорт, undo/redo, повреждённый cache, отмена jobs, повторное открытие и старые проекты. Форматы и API готовы к платформенной стабилизации.

## Этап 4. Полировка и релиз 1.0.0

### 4.1. Кандидат контрактов 1.0 и аудит распространения

Инвентаризация форматов, зависимостей, лицензий и сторонних данных; зафиксировать candidate schemas, миграторы и compatibility fixtures. Это начало указанного пункта обратной совместимости: окончательная фиксация будет в 4.9. Не замораживать все байты ABI статической библиотеки: формат данных и исходный API описываются отдельно от совместимости binary/toolchain.

### 4.2. Windows и нативные Release-сборки — M

Довести platform/window/input/audio/filesystem/process/thread/export/editor до полной работы на Windows; Unicode paths, case sensitivity, DPI, clipboard/IME. Проверить реальный runtime и editor, а не только компиляцию. Настроить Release CI для Linux/Windows, артефакты и smoke tests. Native builds — эталон для последующей кросс-сборки.

### 4.3. Switch 1 через открытый стек — M с высоким платформенным риском

Изолированный target: toolchain/libnx → окно/display/EGL и доступный GL backend → ввод Joy-Con/Pro + HD Rumble → filesystem/audio/threading → ограничения памяти/рендеринга/ассетов → elf2nro, metadata и icon → пример `.nro`. Проверить фактические GL capabilities и работу требуемых эффектов, а не считать совпадение номера версии достаточным. Полноценная проверка производительности, hot-plug и HD Rumble требует реального устройства. Это homebrew-target; закрытые SDK, ключи, обход защиты и распространение чужих компонентов не входят в работу.

### 4.4. Плагины кросс-сборки — L

Версионируемый manifest с host/target/arch/engine ABI/compiler/flags/dependencies → протокол toolchain discovery → пакеты static runtime + headers + target dependencies + compiler + packager → матрица Windows→Linux/Switch и Linux→Windows/Switch. Проверить совместимость libc/sysroot, OpenGL/backend и компиляторов; одного `libzephyra_*.a` недостаточно. Полностью автономная сборка на чистом host, контроль размера пакетов и лицензий переносимых toolchains. Не предполагать наличие готового Switch toolchain на любом host без проверки.

### 4.5. Репозиторий каталога и базовые ассеты — S + M

Создать `VLPLAY-Games/zephyra-assets` и формат индекса: stable IDs, версии, требования к engine/host/target, размер, SHA-256, dependencies, лицензия и URL. Releases — архивы, Pages — индекс. Подготовить стартовые наборы текстур до 2048×2048 и меньшие варианты, материалов, шейдеров, мешей, ригов, 2D/3D-анимаций и LUT; проверить лицензии/происхождение, импорт и работу на профилях платформ. Сначала небольшой целостный набор, затем расширение покрытия.

### 4.6. HTTPS-загрузчик и управление установками — M

libcurl Linux / WinHTTP Windows за общим интерфейсом: прогресс, отмена, timeout/retry, корректные HTTP failures, проверка TLS, checksum и trusted manifest policy. Временные файлы, безопасная распаковка, проверка путей, атомарная установка, rollback, dependency/version conflicts; обновление запущенного приложения через отдельный updater при необходимости. Проверить редиректы и работу без сети.

### 4.7. Zephyra Hub — M

На готовом catalog/downloader/install backend: список версий движка и проектов → установка/обновление/удаление движков → build plugins с совместимостью host/target → ассеты с preview/license → прогресс/отмена/ошибки/retry → выбор версии движка для проекта и rollback. Не смешивать обновление engine installation с миграцией проекта; preview миграции и резервная копия перед изменением проекта.

### 4.8. Полная CI/CD-матрица — M

Объединить уже действующие тесты: CPU, headless OpenGL 3.3 (проверять реальное исполнение, не считать skip успехом покрытия), ASAN/UBSAN и доступные thread checks, Release Linux/Windows, компиляция Switch, smoke export/pack/unpack/migrations, сборка плагинов и верификация индекса. При каждом push — доступная автоматическая матрица с кэшем. Hardware Switch/GPU проверки — отдельный явно обозначенный gate с устройством/runner; компиляция не заменяет их. Артефакты, логи, third-party notices и воспроизводимые версии toolchains.

### 4.9. Совместимость 1.x.x и выпуск — M

Создать оригинальную иконку Zephyra Engine к релизу: редактируемый векторный исходник, PNG нескольких размеров и многоразмерный ICO. Подключить к окнам редактора и Hub, исполняемым файлам Windows и desktop entries Linux; проверить читаемость малых размеров и отображение в панели задач. Иконка движка и пользовательская иконка игры из Project Settings — отдельные ресурсы; зафиксировать лицензию исходников.

Version fields и migrations для проектов, сцен, prefab, графов и всех asset formats; тесты fixtures 1.0.0 на последующих 1.x.x. Сохранять неизвестные расширения где возможно, выдавать понятную ошибку при неподдерживаемой major version, не перезаписывать исходник неудачной миграцией. Обещание: проект 1.0.0 открывается в более новой 1.x.x через поддерживаемые миграции; обратное исполнение новых возможностей в старой версии не гарантируется. Для 1.1.0 дополнительно запланирован режим совместимого сохранения/экспорта общего подмножества под 1.0.0 с проверкой настоящим старым движком; новые возможности нельзя молча удалять при понижении (5.2). Зафиксировать также роль importer versions и автоматическую перестройку Library.

Release candidate → проверка end-to-end проектов на целевых платформах → замеры пустой и нагруженных 2D/3D сцен, размеров игры/SDK и peak RAM/VRAM → устранение блокеров → документация/примеры/лицензии → tag 1.0.0 и публикация пакетов.

### Критерий закрытия этапа 4

Редактор, Hub, экспорты и плагины устанавливаются и работают на заявленных host/target combinations; доступна полная CI-матрица, описаны аппаратные проверки, совместимость и ограничения. Нет незакрытых блокеров релиза, нет функций, объявленных проверенными только по mock/compile-тестам.

## Этап 5. Версия 1.1.0 — OpenXR и закрытие недоделок

Статус: **только план, реализация не начата**. Вход — выпущенный и проверенный 1.0.0 после 4.9. Версия движка 1.1.0 не означает обязательное изменение major version всех asset formats. Работы идут в порядке 5.1–5.8; этапы 3–4 не пропускаются. Критические ошибки/нарушения обещанной совместимости остаются блокерами 1.0.0; перенос в 1.1.0 допустим для явно описанных расширений, не для сокрытия невыполненных release gates.

### 5.1. Аудит результата 1.0.0 и реестр недоделок — M

Сверить каждый пункт этапов 2–4 с фактическим кодом, документацией, тестами и аппаратными проверками. Создать единый реестр: исходный номер пункта → что уже работает → конкретный остаток → зависимость → критерий завершения → тест/замер → статус. Включить все «ограничения», «не заявляется», «нужна аппаратная проверка» и обнаруженные дефекты, в том числе из 3.5/3.6 и 3.7–3.8 / будущих 4.1–4.9. Не удалять исторические ограничения из roadmap, пока нет проверенного замещения. Зафиксировать baseline 1.0.0: проекты/файлы, публичный API, размеры, CPU/GPU/memory, платформы и known issues.

### 5.2. Совместимость проектов 1.0.0 ↔ 1.1.0 — L, обязательный gate

1. Проект 1.0.0 открывается и работает в 1.1.0 с сохранением stable IDs, ссылок, сцен/prefabs/графов, анимаций, настроек и исходных ассетов. Миграция требуется только при реальной необходимости: предварительный отчёт, резервная копия, транзакционная запись, rollback при ошибке/отмене. Library пересобирается отдельно от исходников.
2. Для проектов, использующих возможности 1.0.0, сохранить режим **совместимого сохранения/экспорта для 1.0.0**. Общие данные должны проверяться открытием настоящим редактором/player 1.0.0 после сохранения в 1.1.0; версию совместимости выбирать на уровне проекта. Новые необязательные данные хранить расширениями/отдельными ассетами с capability/version tags и сохранением неизвестных полей там, где это допускает формат.
3. Новые функции 1.1.0, включая VR, не считать исполняемыми движком 1.0.0. Для передачи такого проекта в 1.0.0 выдавать точный список несовместимых функций и делать отдельную совместимую копию только с явно выбранным fallback/bake. Не удалять неизвестные ноды/компоненты/настройки и не понижать форматы молча. При невозможности без потерь — отказ с сохранением оригинала.
4. Старые сцены по умолчанию остаются обычными desktop-сценами: XR выключен, их управление, камеры и рендер не меняются при обновлении. Наличие XR-конфига не должно делать старый проект зависимым от установленного XR runtime.
5. В CI держать неизменяемые fixtures релиза 1.0.0 и проверять open → save → reopen → export/run в 1.1.0, а для общего подмножества ещё reopen/run в 1.0.0. Покрыть `.zproject`, сцены, scene sets, prefabs/variants, материалы/шейдеры, `.zgraph`, animation/rigs, ввод, UI/шрифты/локализацию, level assets, loose/`.zpak` и source/Library rebuild. Двоичную ABI SDK проверять отдельно от совместимости проектов; изменения C API сопровождать adapters/deprecation.

Готово: обновление проекта 1.0.0 подтверждено end-to-end без потери данных; совместимая копия для 1.0.0 проверена старым движком; несовместимые возможности имеют понятную диагностику и не повреждают исходник.

### 5.3. OpenXR: изолированный backend и жизненный цикл VR — L

Основа — [официальный стандарт OpenXR](https://www.khronos.org/openxr/) и [loader contract](https://registry.khronos.org/OpenXR/specs/1.1/loader.html). Перед реализацией зафиксировать проверенные версии headers/loader, поддержанные runtime/OS/graphics bindings и лицензии. Поддержка приложения через OpenXR не равна разработке собственного XR runtime или заявлению о его conformance.

Optional XR module за C API: discovery runtime/extensions → instance/system → graphics requirements → session → reference spaces (view/local/stage при доступности) → swapchains → session-state events. Реализовать wait/begin/end frame, predicted display time, locate views/poses и tracking validity, focus/session loss, pause/resume, остановку и повторный запуск. Runtime должен сообщать требуемую версию/привязку OpenGL: не предполагать, что любой OpenXR runtime принимает текущий GL 3.3. При несовместимости — понятный desktop fallback/диагностика, без падения и навязывания нового backend всем играм.

Начальная цель — доступные Windows/Linux desktop VR runtime; точный support matrix определяется реальными устройствами. Standalone Android XR, AR/passthrough, eye tracking и vendor extensions оформлять отдельными проверяемыми подзадачами по capabilities; наличие OpenXR само по себе их не обещает. Switch не объявлять XR-target без отдельного подтверждённого стека.

### 5.4. XR rig, Input Actions и взаимодействие — L

Компоненты XR origin/head/left/right hands → единицы в метрах и система координат → tracking origin/recenter и смена пространства → pose/grip/aim actions, buttons/axes и interaction profiles → корректные released при потере фокуса/tracking → существующие карты действий/remap/haptics через XR adapter. Не смешивать аппаратные tracked poses с физическим перемещением actor/root motion.

Подготовить teleport по navmesh, snap/smooth turn с comfort settings, grab/interact, выбор лучом и контроллером, UI pointer и world-space UI. Передать положение головы существующему spatial audio listener; исключить двойное применение вращения/HRTF. Hand tracking/дополнительные haptics подключать только при наличии соответствующих extensions, с fallback на контроллеры. Проверить правую/левую руку, смену interaction profile, hot-plug, seated/standing и потерю tracking. Сохранить desktop управление в том же проекте.

### 5.5. Stereo render graph и качество VR — L

Два view/projection и swapchain images от runtime → acquire/wait/render/release → composition layers и mirror в desktop окне. Совместить HDR, depth, shadows, transparent/post passes с каждым глазом; сохранять отдельные temporal histories/previous poses, корректные aspect/viewport/цветовое пространство и near/far. Совместное освещение/shadow preparation выполнять один раз там, где это корректно; culling должен учитывать оба глаза. Не применять обычную desktop-камеру или одиночный TAA history к stereo кадру.

Проверить MSAA/TAA/FXAA, screen-space SSR/AO, DoF/motion blur, fog/LUT на stereo и движении головы; сделать XR quality defaults и отключаемые эффекты по измеренной цене/комфорту. Сначала корректный двухпроходный stereo; multiview/instanced stereo/foveation — только при capabilities и сравнении с эталоном. Compositor reprojection/distortion остаются ответственностью runtime. Измерять CPU/GPU время относительно реального refresh rate устройства, missed frames и задержку; не объявлять 90/120 FPS по desktop mirror.

### 5.6. XR в редакторе, сборщике и примерах — M

Project Settings XR enable/runtime capabilities/rig → XR Play с mirror, безопасным Stop и восстановлением editor input → диагностика poses/controllers/session state → GPU/CPU frame timing для XR. Build backend включает optional XR dependency только в XR-профилях; обычная игра/редактор без XR runtime запускаются автономно. Добавить проверку недоступного runtime и неподдерживаемой graphics binding до начала Play/сборки, если это можно определить заранее.

Пример проекта должен запускаться как desktop и как VR: передвижение/взаимодействие, hands/controllers, world-space локализованный UI, 3D audio, сохранение настроек. Указать реально проверенные headsets/runtime/драйверы и способ воспроизведения. Подготовить инструкции установки runtime, сборки и fallback; не включать закрытые vendor SDK/драйверы в поставку без прав.

### 5.7. Доработка всех незакрытых частей этапов 2–4 — L

Реестр 5.1 обязателен целиком; ниже — уже известные группы, которые уточняются по фактическому состоянию 1.0.0. Порядок внутри группы: данные/API → runtime → editor → export/миграции → тесты/профилирование. Каждый остаток получает свой проверяемый критерий, а не общий пункт «оптимизировать всё».

- **Анимация/ИИ:** развитие distance-weighted 2D blends, автоматизация retarget/reference mapping и foot placement; dynamic nav carving/streaming tiles, визуальные off-mesh links и behavior authoring, игровые условия переходов. Сохранить единственного владельца движения между crowd/physics/root motion.
- **Аудио/ввод/UI:** измеренные лицензированные HRIR/HRTF и субъективные проверки; недостающий streaming codec coverage; проверка native IME и реальных контроллеров/rumble по реестру; снятие legacy text limits, расширение plural/message formatting, variable/color fonts и accessibility. Не ломать существующие `.zfont`/`.zloc`/actions/audio events.
- **Ассеты/Content Browser:** оставшиеся ограничения импортёров и converter coverage, font collections/variable axes и неподдержанные ICO variants; полнота dependency tracking для бинарных исходников, recovery/performance больших баз и переносы сложных связанных ассетов. Точный список — из документации 3.1/3.2 и аудита релиза.
- **Сцены/Undo/prefabs:** property-level и structural/nested prefab patches/rebase; полная reflection multi-edit; планирование независимых physics/nav/scripts при additive gameplay; GPU resource prewarming и корректный unload; расширение journal/Undo на оставшиеся native file operations без неявного отката внешних изменений.
- **Инструменты уровня:** точная/convex mesh collision, дополнительные modeling/UV операции; transport-frame/banked spline sweeps; per-layer normal/roughness и GPU/tiled terrain updates; local dirty rectangles и regional nav для загруженных данных/area IDs/off-mesh links; continuous foliage paint/erase, компактные instanced assets, persistent spline/surface bindings и controlled regeneration; безопасный GC/version budget с учётом сохранённых сцен/prefabs/Undo, отмена и фоновый bake крупных геометрий.
- **Редактор/визуальные графы/диагностика:** все остатки 3.5–3.8, которые будут обнаружены после их реализации, включая полноту authoring/track/node libraries, настройки/инструменты и реальные profiling coverage. Остатки 3.7–3.8 сверять с BUILD_DIAGNOSTICS.md; платформенные gates по-прежнему закрываются в этапе 4.
- **Поставка/платформы:** не закрытые после 1.0.0 расширения Hub/catalog/downloader/cross-build plugins/CI, размеры и холодный старт, CPU/GPU memory budgets, hardware-specific качество. Обещанные в 1.0.0 платформенные release gates должны быть закрыты в этапе 4, а не перенесены сюда задним числом.

Готово: у каждого остатка есть реализация, документация и воспроизводимое подтверждение. Отдельно видны неподдерживаемые возможности и аппаратные ограничения; они не исчезают из списка без решения.

### 5.8. Модульные статические библиотеки runtime — L

Разделить runtime на общий core и независимые статические библиотеки `libzephyra_2d.a` и `libzephyra_3d.a` (на Windows — соответствующие `.lib`). Сборщик анализирует сцены, Actor/графы, зависимости ассетов и явно указанные динамические загрузки; автоматически линкует только нужную подсистему. Для смешанного проекта подключаются обе; для неопределимых динамических зависимостей — явный override Auto / 2D / 3D / Mixed с диагностикой, без тихого исключения нужных функций. Общие Input/UI/audio/asset/script API и сериализация не дублируются; регистрация сгенерированных скриптов не должна затягивать все подсистемы через единую таблицу символов. Согласовать с OpenXR и плагинами кросс-сборки.

Сохранять загрузку проектов/сцен/Actor/графов 1.0.0 в 1.1.0 без ручной переработки; выбор библиотек — настройка сборки, не несовместимое изменение контента. Проверить 2D-only / 3D-only / Mixed, runtime APIs и динамические загрузки, Linux/Windows/Switch, Debug/Release, архивы/loose assets. Измерить размер executable/архивов, холодный старт и RAM относительно 1.0.0; linker map должен подтвердить отсутствие ненужной подсистемы. Обратный экспорт использует правила совместимости 5.2.

### 5.9. Проверки совместимости, аппаратный VR gate и выпуск 1.1.0 — M

Расширить матрицу этапа 4: обычные CPU/headless GL/sanitizers/export/migrations плюс XR module on/off, runtime отсутствует, session errors/focus/tracking loss, stereo image correctness и memory/resource lifetime. Mocks/validation помогают тестировать контракт, но не заменяют реальный headset/runtime и не считаются аппаратным прохождением.

Прогнать проекты 1.0.0 на 1.1.0 и совместимые сохранения 1.1.0 на настоящем 1.0.0, включая Windows/Linux и остальные обещанные flat targets. На доступных VR устройствах проверить весь пример, контроллеры/haptics, UI/audio, длительную сессию, reconnection и performance budgets. Сравнить flat FPS/frame times, размеры игры/редактора и RAM/VRAM с baseline 1.0.0; XR выключен — без обязательных XR зависимостей и регрессий обычных проектов.

Закрыть реестр 5.1, migration/export issues и аппаратные gates → release candidate 1.1.0 → changelog/known limits/инструкция обновления и возврата к backup → tag и выпуск. **Этап 5 завершён, когда OpenXR проверен на заявленных конфигурациях, недоделки обработаны по реестру, а совместимость 1.0.0/1.1.0 подтверждена тестами и реальными сборками.**

## Как возвращаться к этому плану

При следующей команде начать с первого незавершённого пункта текущего этапа. После каждого законченного пункта дописывать сюда краткий статус, ссылки на примеры/тесты, измерения и оставшиеся ограничения. Пункты 2.1–2.5 завершены в документированных пределах. По последующим командам владельца завершены 3.1 и 3.2; по окончании 3.2 работа была остановлена. 3.3/3.4 выполнены по отдельным командам, 3.5/3.6 — общим пакетом с проверками после реализации 3.6. По отдельной команде выполнен пакет 3.7–3.8 с доработкой Actor и общими проверками после реализации. Этап 4 не начинать без новой команды. Этап 5 добавлен только в план: к нему переходить после релиза 1.0.0, без прыжков между этапами. Новые пожелания по Actor/наследованию, настройкам и preview аудио добавлены в этап 3 и не меняют порядок этапов.

## Проверки пакета 2.1–2.2

- Обычная сборка ядра, редактора и примеров: успешно.
- Полный CTest: 35 CPU-тестов успешно; все семь OpenGL-тестов отдельно выполнены на реальном контексте Mesa/SVGA3D OpenGL 3.3, без skip.
- ASAN/UBSAN: все 35 CPU-тестов успешно (включая сгенерированные C-скрипты); новый GL-тест анимации также успешно. Leak detection отдельно не заявляется.
- SDL2 virtual controller: настоящий динамический адаптер, подключение/кнопки/стики/disconnect/reconnect — успешно. Это не аппаратная проверка rumble.
- CPU/GPU skinning сравниваются по изображению; root motion проходит через physics и останавливается перед статической стеной.
- В прогретом графе проверено отсутствие вызовов allocator на кадр; есть замер времени оценки и пример на двух ригах.
- Скопированная сцена имеет независимый runtime; старые сцены и 2D-контроллеры сохраняют прежний путь.
- Экспорт Release с `.zpak`, запуск готовой игры и штатное закрытие: успешно. Editor smoke с inspector и screenshot: успешно.
- Подготовленные libnx input adapter/device modules компилируются установленным devkitA64; полного Switch target на этом этапе нет.
- Дополнительно устранены обнаруженные санитайзером нулевые memcpy в копировании сцены и неверная длина строкового fixture в старом тесте настроек; script harness принимает CFLAGS/LDFLAGS для проверки sanitizer-сборок.


## Проверки пакета 2.3–2.4

- Ядро, редактор, примеры и стандартный экспорт: собраны. C API остаётся C11; Recast/Detour добавляет изолированный C++ backend и C++ runtime при линковке (экспорт обновлён).
- 37 CPU-тестов проходят; 7 OpenGL-тестов выполнены на реальном Mesa/SVGA3D GL 3.3, без skip. ASAN/UBSAN: все 37 CPU-тестов проходят. Два новых теста также проходят LeakSanitizer вне sandbox (внутри sandbox LSAN недоступен из-за ptrace).
- `ai_polygon_navigation`: overlapping floors, tiled paths, unreachable/partial rejection, area costs/flags, отключение/включение off-mesh link, `.znav` round trip, reactive abort, бюджеты/sequence/parallel, LOS через стену, память слуха/зрения, scene component round trip и стандартный runtime.
- Толпа: сцена с двумя перекрывающимися этажами и островом, связь 77; 600 обновлений по 1/30 сек. На этой Linux VM в RelWithDebInfo: 16 агентов ~0.109 мс/update / 224792 байта Detour allocations; 32 ~0.269 мс / 252760 байт; 64 ~0.581 мс / 308696 байт; 128 ~0.836 мс / 420568 байт. На остров за 20 секунд пришли 16/16, 32/32, 58/64 и 73/128: общий переход и общая цель создают очередь. Это замер crowd update, не FPS игры. Тайлы navmesh — 12356 байт; отдельно остаются query pools, wrapper structs, allocator overhead и build scratch. В тесте после освобождения всех mesh/query/crowd live Detour allocations равны нулю.
- `audio_advanced`: real/virtual priority и транспорт, устаревшие handles, HRTF ITD/энергия каналов, hierarchy/EQ/snapshot/reverb tail, WAV из zpak, OGG 44.1k->48k, seek, события/cooldown/concurrency, overload очереди, копирование сцены и shutdown при заполненной очереди. В mixer подтверждено отсутствие engine allocator вызовов.
- Музыкальный ring: 65536 байт на stream, до 8 stream; отдельно codec state/worker stack. Статическое состояние микшера (очередь/голоса/FX) ~2.16 МиБ BSS, независимо от длительности музыки; короткие clips/events используют декодированный clip cache. Минутная музыка в примере читается потоково.
- Пример `ai_audio_example`: генератор полноценного проекта, 24 агента, overlapping floors/off-mesh island, 60-секундная музыка, события прибытия и слуха. Настоящее окно GL и аудиоустройство: запуск/90 кадров/штатный выход. Редактор открывает сцену и показывает её корректно; screenshot smoke выполнен.
- Сборщик создал стандартную Release-игру с `.zpak`; настоящий player открыл окно, отрисовывал сцену и штатно закрылся с кодом 0. Все новые runtime-ассеты доступны через существующий asset IO.
- Исправлен UB signed overflow в hashPos2 vendored DetourCrowd, отмечено как локальный patch в third_party/recast/README.zephyra.md; остальные upstream implementation files сохранены. Лицензия Zlib сохранена.
- Более точный измеренный/персонализированный HRTF, middleware bank compatibility, live navmesh carving и полноценные визуальные редакторы не объявляются реализованными. Пределы и правила владения описаны в examples/ai_audio/README.md.


## Проверки пакета 2.5

- Сборка ядра, редактора, Unicode-тестов и общего `runtime_ui_example` выполняется автономно из vendored исходников. Export включает license notices HarfBuzz/SheenBidi/libunibreak.
- `ui_runtime_unicode`: shaping/fallback Latin/кириллица/CJK/Arabic, bidi-кластеры, combining marks, переносы, trailing newline, caret/hit testing, пустые/повреждённые UTF-8 строки; flex min/max freezing, shrink/wrap/scale/picking, кэш, binding types/lifetime/feedback, style inheritance/cycles/overrides, навигация, transitions/layout invalidation, scene round-trip, IME preedit/commit и caret-follow scroll, plural/format/rollback загрузки.
- В прогретом цикле 2000 обновлений layout/binding/text проверяется отсутствие engine `z_alloc/z_realloc`. Замер на Linux VM RelWithDebInfo ~0.00062 мс/update для маленькой CPU-fixture, без рендера; это не FPS игры и не большой UI benchmark.
- `ui_unicode_gl`: реальный FBO-рендер Latin/кириллица, CJK и арабского текста; проверка видимых пикселей и неизменности изображения после добавления глифов в атласы. Skip не считается исполненным GL-покрытием.
- Общий пример объединяет 24 AI-агента/navmesh, streaming music, анимированный glTF-персонаж и локализованное меню. Проверены окна 1280×720 и 800×720, русский и арабский UI; узкое окно использует перенос и scroll. Сцена открывается в редакторе, flex-параметры видны в инспекторе; контрольные кадры просмотрены.
- Font CPU cache меню ~17.37 МБ (исходные font bytes, три RGBA atlas backing pages и glyph records); GPU atlas pages дополнительно ~12 МиБ. На прогоне 800×720 Arabic / 120 кадров общий runtime update AI/animation/UI ~0.416 мс, средний кадр с рендером/swap ~41.658 мс (включая холодный старт). При 1280×720 во время параллельных регрессий: ~0.448 мс update / ~63.568 мс frame; это не чистый performance benchmark. Локальная VM Mesa/SVGA3D GL 3.3, VSync включён; FPS пустой игры этим не измерялся. `sizeof(ZUI)` — 1240 байт на этой ABI.
- ASAN выявил недопустимый zero-length вызов libunibreak при пустом IME preedit: адаптер пропускает пустые массивы и передаёт только проверенные UTF-32 codepoints; upstream не изменён. Добавлены пустые строки, все одиночные high-byte последовательности и детерминированные malformed UTF-8 fixtures.

- Итоговая обычная сборка: успешно; CTest **46/46**, включая **8** выполненных OpenGL-тестов, без skip. ASAN/UBSAN: **38/38** CPU-тестов успешно; новый Unicode OpenGL-тест отдельно также прошёл под ASAN/UBSAN. LeakSanitizer: четыре UI/localization-теста прошли отдельно вне sandbox ptrace-ограничений.
- Итоговый стандартный Release-export с `.zpak` собран; настоящий player открыл окно, отрисовывал сцену и штатно закрылся через WM_DELETE_WINDOW с кодом 0. Кириллица, CJK и Arabic рендерятся из упакованных font assets. Редакторный smoke и отдельные кадры русского/арабского UI выполнены и просмотрены.
- Общий runtime этапа 2 закрыт в указанных пределах. Подтверждение native IME на реальных сервисах, Windows/Switch и физических контроллерах остаётся явно обозначенным платформенным gate этапа 4. На момент завершения 2.5 по указанию владельца работа была остановлена; этап 3 тогда не начинался. Последующая команда на 3.1 отражена выше.
