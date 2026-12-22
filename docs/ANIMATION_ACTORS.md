# Анимационные инструменты и Actor-классы (3.5–3.6)

Открыть **Window → Animation Tools / Actor Classes**. Окно закрыто по умолчанию;
при открытии имеет размер 620×720 и поддерживает docking. `.zanim3d`, `.zskel2d`
и `.zactor` открываются двойным кликом в Content Browser. Изменения документов,
костей, анимационных каналов, весов и свойств сцены участвуют в общей ограниченной
истории редактора. Save/Export пишет внешний файл; Undo возвращает документ в памяти,
для изменения уже сохранённого файла нужно снова выполнить Save/Export.

## Timeline и камеры

Старые номера типов дорожек и ключи `.ztimeline` сохранены. Добавлены отдельные
Position 3D / Rotation 3D / Scale 3D (XYZ, вращение Euler в градусах), Camera FOV,
Light Intensity, Animator Parameter, Event и Camera Blend. Сохраняются четыре
числовых канала и текст ключа. Для Animator Parameter имя параметра задаётся
текстом первого ключа дорожки. Нельзя менять имя параметра между ключами одной дорожки.

В Curve editor выбрать канал, ключ и перетаскивать его время/значение. Кривая
сэмплируется тем же `z_timeline_sample`, что используется runtime: Linear, Step,
Smooth (smoothstep). Scrubbing не испускает звук и события; Reset восстанавливает
сцену до preview. Пользовательские Bezier-тангенты не являются частью runtime-формата.
Звук и запуск анимации используют существующие дорожки. Event вызывает функцию графа
с совпадающим именем на целевом объекте; `Event Value` возвращает числовое значение
ключа, и при генерации C используется тот же контракт. Нативному клиенту доступен
`ZTimelineEventHook`. Timeline runtime временно устанавливает свой hook на время update.

Camera Blend: target дорожки — выходная камера, text ключа — имя исходной камеры,
v0 — длительность входящего blend. Первый ключ задаёт начальную камеру; следующий
смешивает предыдущую и новую с момента своего времени. Источники должны быть отдельными
камерами, выходная камера не должна одновременно служить источником.
`z_camera_blend` смешивает мировые position/Euler rotation и параметры объектива,
учитывая parent выходной камеры. Режим perspective переключается на середине blend.

Inspector перспективной камеры: Follow, XY/Z offsets, Follow Speed, Look At,
Look damping и Collision clearance. Collision использует raycast по Collider 3D от
цели к желаемой позиции и отступ вдоль луча; это не sphere sweep. Look At предназначен
для камер без повёрнутого parent. 2D camera rig сохраняет прежнее поведение.

## Animator 3D, retargeting и скелеты

Animator 3D редактирует настоящий `ZAnim3DAsset`: parameters/defaults/triggers,
clip/Blend1D/Blend2D nodes и child coordinates, states, transitions/conditions,
exit time/duration/interruption, events, additive/override layers и bone masks,
two-bone/FABRIK chains и angular limits. Диаграммы показывают states/transitions и
связи blend tree; числовые поля под ними меняют ссылки на узлы. Ошибочные ссылки,
циклы, параметры и лимиты блокируют сохранение через runtime validator. Assign saved
controller назначает файл выбранному Mesh Renderer; Play использует обычный runtime.
Preview времени в Skeleton показывает clip/retarget pose, а не отдельную копию
исполнителя state machine. Состояния controller проверяются через Play и Inspector.

Skeleton 3D загружает независимую CPU-копию `.gltf`/`.glb` или создаёт оригинальный
трёхкостный skinned cube. Можно выбирать кости в списке/preview, добавлять child bone,
редактировать bind TRS, пересчитать inverse bind, создавать clips и записывать TRS-ключи
выбранной кости в cursor time. Повторная запись в тот же timestamp заменяет ключ.
Существующие STEP/LINEAR/CUBICSPLINE каналы сохраняются; при добавлении кубического
ключа его новые тангенты равны нулю. Quaternion ключа нормализуется в UI.

Preview показывает кости и skinned vertices; orbit yaw/pitch и zoom дают ортографический
3D-вид. Цвет вершины показывает вес выбранной кости. Кисть Paint selected bone
нормализует четыре influence; Shift уменьшает вес. Paint действует на все попавшие в
экранную кисть вершины, включая скрытые (режим X-ray). Новый influence заменяет самый
маленький. Нет отдельного GPU paint compute-pass или surface visibility buffer.

Retarget: загрузить source model, сопоставить имена, исправить пары source/target,
root scale и сохранить `.zretarget`. Preview mapped source animation использует
`z_retarget3d_pose`. Это existing runtime mapping, не автоматический humanoid solver.

Export glTF сохраняет nodes/TRS/skins/inverse bind/четыре веса, геометрию, нормали/UV,
animation channels, material factors, double-sided, emissive factors и исходные
base-color/normal images. Буфер и изображения встроены в один `.gltf`; в Assets он
проходит обычный import/cook через Library и попадает в standalone build.
Это экспорт поддерживаемой движком glTF-модели, а не без потерь редактор всех glTF
extensions: morph targets, дополнительные PBR texture slots, custom attributes,
внешние cameras/lights/extensions не входят в текущую модель импорта/экспорта.
Работать с копией исходника. Лимиты runtime: до 256 nodes и до 64 joints на skin;
добавляемые кости присоединяются к первому skin, пока в нём есть место.

Skeleton 2D загружает `.zskel2d` или создаёт quad rig; редактирует кости и bind pose,
добавляет child bones/clips и ключи выбранной кости, рисует нормализованные веса,
показывает CPU skinning и сохраняет существующие meshes/skins/slots/UV/indices/keys.
Текстура нового quad должна указывать на настоящий проектный ассет. Этот инструмент
не импортирует коммерческий формат Spine и не заменяет редактор topology/UV.

## Actor-классы и наследование графов

`.zactor` — отдельный тип ассета класса с тем же стабильным scene/prefab encoding.
Actor — root Transform с дочерними component entities: Static/Skeletal Mesh,
colliders, audio, lights, scripts. Двойной клик открывает самостоятельный Actor Editor
с отдельными component tree, viewport preview и graph. Размещение выполняется
перетаскиванием из Content Browser на Scene, не открытием ассета. Подробный workflow
и типизированные переменные описаны в обновлении ниже.
ПКМ Content Browser → Actor Class создаёт пустой класс.

Parent Actor class задаёт единственного родителя. Общий механизм prefab refresh
сопоставляет components по source IDs, добавляет изменения базы и сохраняет
component-group overrides. Apply существующего класса сохраняет его parent.
Циклы и слишком глубокие parent chains отклоняются. Inherited component нельзя
удалить из Inspector, уничтожить как отдельный child или переподчинить через Hierarchy:
нужно изменить базу либо явно Unpack экземпляр. Значения inherited components можно
override/revert. Весь экземпляр Actor можно удалить. Это редакторское ограничение,
не запрет программному gameplay API уничтожать entities.

Файлы Actor class, prefab variant и instance имеют разные роли, но используют одну
модель композиции/refresh/overrides. Granularity overrides остаётся component-group,
как в 3.3; property-level structural patch format не вводился. Для наследования script
поведения назначить child `.zgraph` с Parent graph. Actor parent не автоматически
создаёт новый script graph — класс может наследовать неизменённый script целиком.

`parent "Assets/.../Base.zgraph"` — необязательное поле `.zgraph`. Редактор показывает
унаследованные variables/functions read-only. Override default создаёт локальную
переменную того же имени; переменные объединяются по имени, локальные pins remapятся.
Локальный event заменяет соответствующий parent event; key events различаются key code.
Локальная функция того же имени переопределяет родительскую. `Call Parent` принимает
`on_start`, `on_update`, `on_key_pressed_<числовой key code>` или имя функции.
Родитель должен иметь переопределяемое тело. Вызов выполняется перед продолжением exec.
Внутренние имена с `@` зарезервированы resolver. Цепочка ограничена 16 уровнями,
итоговые лимиты — 512 nodes и 16 named typed variables. Цикл/переполнение/неразрешимый
Call Parent блокирует исполнение/экспорт с диагностикой. Старые graphs без parent
сохраняют IDs узлов. Play и C generator используют один resolver.

Exposed properties (включая typed overrides) задаются по именам на экземпляре Script и сохраняются
отдельными `exposed` строками сцены/класса. Runtime сначала применяет class defaults,
затем instance values, затем OnStart. Значит OnStart может намеренно изменить свойство.
Переименование файла родителя/класса через Content Browser обновляет ссылки и сохраняет
asset ID. Переименование самой переменной вручную требует обновить exposed name.

## Ноды и настройки runtime

Добавлены To Integer (точные целые в диапазоне float ±2²⁴), Floor/Ceil/Atan2/Modulo;
четыре numeric array по 32 значения на экземпляр, Get/Set/Clear с проверкой индексов.
Для array index pins требуется Integer; float подключается через To Integer.
Старые float/bool связи по-прежнему допустимы. Текст остаётся существующими именованными
text variables (64-byte values), а не произвольными C pointers в pins.

Read Project Text / Read User Text / Write User Text используют path и имя text variable.
Project storage read-only, user storage доступен на запись. Relative paths проверяются
на `..`, абсолютные пути и уход через существующие symlinks. Low-level read/write API
ограничен 1 MiB, graph text values — 63 UTF-8 bytes. Это файловый API текущей файловой
системы, не API чтения всех элементов `.zpak` и не sandbox для недоверенного native кода.
В editor Play user root — `Saves` проекта; в player — каталог игры пользователя.

Set/Get Render Setting использует единый проверяемый API. Ключи: `aa` (0 none, 1 FXAA,
2 TAA, 3 MSAA), `msaa_samples` (2/4/8), `shadows`, `ssao`, `dof`, `fog`, `ssr`,
`motion_blur`, `bloom`, `exposure`, `focus_distance`, `focus_range`, `aperture`,
`fog_density`, `taa_weight`, `lut_strength`. Set Color LUT проверяет `.cube` до замены.
Некорректное значение оставляет прежнюю policy; MSAA ограничивается поддержкой устройства
в renderer. Targets меняются на следующем render frame, вне обхода графа пассов.
Новая policy переводит scene с external pipeline asset на собственные settings.

Save/Load User Graphics хранит `.zpipeline` относительно user storage; Save также
flush-ит обычный Save store. Set Resolution проверяет 320..7680 × 200..4320, передаёт
request host и запоминает размеры для следующего запуска после flush. Player меняет
client window size, editor Play — разрешение Game render target. Window manager может
ограничить фактический размер окна. Общие input/animation/audio/navigation/physics/UI
ноды продолжают использовать API этапа 2. Платформенные порты этапа 4 здесь не заявляются.

## Проверки и пример

[Самодостаточный пример](../examples/animation_authoring/README.md) генерирует rig, два
keyed clips, blend tree, parent/child graphs и Actor classes с instance property.
`authoring` проверяет CPU round trips, sampling, key replacement, retained images/material,
weights, timeline events, наследование/цикл, exposed properties, policy и файловые границы.
`authoring_gl` рисует экспортированный glTF и переключает AA/размер targets через настоящий
OpenGL 3.3. Content Browser проверяет перенос Actor/parent graph refs. Editor smoke
`ZEPHYRA_AUTOTEST=authoring` проверяет общий Undo/Redo bind pose и exposed properties,
сохраняет assets/scene. Полные результаты финального прогона записаны в ROADMAP.

## Обновление Actor workspace и переменных (пакет 3.7–3.8)

Двойной клик по `.zactor` открывает **Actor Editor**, без размещения экземпляра в уровне. Документы Actor имеют собственные scene/component tree, выбор, orbit preview и визуальный граф. Можно держать несколько документов вкладками, добавлять Static/Skeletal Mesh, collider, light, audio, camera и transform children; менять TRS, mesh asset и основные параметры компонентов. Внутренние Transform поля редактируются как XYZ. В Components/Preview и Graph есть отдельные Undo/Redo; до сохранения правки остаются в документе. При закрытии изменённого Actor/редактора появляется предупреждение о несохранённых данных. Расширенные параметры компонентов также доступны после размещения через обычный Inspector; отдельный workspace не заменяет все специализированные asset editors.

**Save Class + Graph** записывает класс и его граф. Сначала сохраните базовый класс; **Create Child Class** создаёт новый `.zactor` с родителем. У наследуемого графа сначала нажмите **Create child graph (inherit parent)**: это создаёт отдельный граф ребёнка, а не редактирует файл родителя. Parent events/functions, Call Parent и typed defaults используют один resolver для interpreter/C codegen. Тип наследуемой переменной менять нельзя, значение — можно. Удаление унаследованных компонентов выполняется в родителе. Неподдерживаемые структурные изменения по-прежнему ограничены prefab variant моделью.

Размещайте `.zactor` перетаскиванием из Content Browser на Scene (2D/3D), либо ПКМ → Instantiate in Scene. В 3D drop использует луч мыши и плоскость Y=0, с запасным расстоянием focus для луча без пересечения. Это одна операция обычной истории уровня. Двойной клик теперь никогда не создаёт экземпляр. Сохранение класса не принудительно перезагружает уже размещённые экземпляры; используйте существующий Refresh/Revert workflow для применения обновлений.

В Variables графа создайте переменную, задайте имя и **Type**: Float, Integer (int32), Boolean, Char (код Unicode), String (UTF-8), Actor reference, Vector3, Array, Double, Int64. Есть defaults и элементы массивов. Все значения принадлежат экземпляру Actor, не разделяются как global variables. В Inspector → Script переменные можно переопределять для экземпляра и сбрасывать в defaults класса. Тип определяется классом.

Старые `var "name" number` остаются Float. Новая запись `value` хранит тип/defaults; строки кодируются hex UTF-8 и сохраняют кавычки/переводы строк. `.zgraph` и `.zscene` читают старые данные; сохранённые новые typed fields понимает обновлённый runtime. Поддержка чтения новых данных исторической версией движка не обещается до compatibility gate 1.0.0/1.1.0.

Get/Set Variable получают типизированный пин. String/Array/Vector3/Double/Int64 между этими узлами копируются целиком, без преобразования в float. Несовместимые типы пинов не соединяются; Float/Integer/Boolean сохраняют старую числовую семантику, Integer нормализуется усечением. Арифметическая библиотека нод остаётся float; для числового чтения double/int64/компонента в арифметику используйте именованный Get Actor Variable, это явное преобразование с возможной потерей точности. Int64 defaults и typed copies сохраняют все 64 бита. Char задаётся числовым кодом Unicode, отдельного text literal пина пока нет.

### Доступ из другого Actor

1. **Find Actor by Name / Class**: в label — имя экземпляра либо путь `.zactor`; By class = true для класса, Index — номер результата. Классовый поиск включает наследников.
2. **Get All Actors Count** даёт число результатов с таким же selector. Соедините Count с Repeat, а Index цикла с Find для обхода всех.
3. **Get Actor Variable / Array Element** и **Set Actor Variable / Array Element**: Actor — результат поиска, label — имя переменной, Index — элемент массива или XYZ-компонент. Значение 0 в Actor означает Self; результат «не найден» отрицательный и не обращается к Self.
4. **Get/Set Actor String to/from Text Variable** переносит String либо элемент String[] в именованный text slot текущего скрипта. Существующие Text nodes работают с этим slot. **Copy Typed Variable to Actor** целиком копирует одноимённые либо разные переменные одинакового типа (label target, second label source на Self).
5. **Actor Array / String Length** и **Resize Actor Array** работают по имени. Resize очищает удалённые элементы. Числовые Get/Set уважают тип элемента (например, Bool[] нормализует 0/1).

Ссылки на Actor представлены runtime tokens с проверкой generation. После уничтожения ссылка недействительна и не превращается в ссылку на новый объект в том же слоте. При смене сцены таблица очищается; токены не являются persistent save IDs. Предел — 4096 различных полученных ссылок за время жизни сцены; не serializable cross-scene references.

Пределы: 16 named переменных на скрипт, 16 элементов в массиве, 63 UTF-8 bytes на String/элемент String[], 6 существующих временных text slots. Массивы одномерные, из scalar типов; nested arrays/structs/maps/sets и массивы Vector3 не представлены. Избыточные индексы/NaN не пишут память. Все скрипты получают defaults/instance overrides до первого OnStart, чтобы поиск/чтение другого Actor на старте не зависели от порядка entity slots.
