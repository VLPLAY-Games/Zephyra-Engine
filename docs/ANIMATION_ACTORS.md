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
colliders, audio, lights, scripts. Вкладка Actor Classes создаёт root, размещает класс,
добавляет component children и сохраняет выбранное дерево как класс. Hierarchy,
Inspector и Scene viewport редактируют и показывают рабочий экземпляр. Удобно держать
его в отдельной authoring-сцене; отдельный скрытый игровой мир для class preview не создаётся.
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
итоговые лимиты — 512 nodes и 16 numeric variables. Цикл/переполнение/неразрешимый
Call Parent блокирует исполнение/экспорт с диагностикой. Старые graphs без parent
сохраняют IDs узлов. Play и C generator используют один resolver.

Exposed numeric properties задаются по именам на экземпляре Script и сохраняются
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
