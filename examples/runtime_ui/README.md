# Runtime UI and localization (2.5)

This completes the common runtime portion of stage 2. Stage 3 editor tools have
not begun. Existing anchored Canvas scenes and `.zloc` v1 files remain readable.
The existing inspector additionally exposes the new flex fields.

## Run the combined stage-2 example

Build `runtime_ui_example`, then run **from an empty project directory**:

```sh
/path/to/build/runtime_ui_example --generate
/path/to/build/runtime_ui_example             # interactive standalone host
/path/to/build/runtime_ui_example 120 ar 800 720
```

The generator writes Assets and Runtime-UI.zproject in the current directory;
use a dedicated directory, because generated paths are replaced. The executable
uses the preceding AI/audio fixture plus the original animated Character rig.
It contains tiled polygon navigation, a crowd, streaming music, an animated AI
character, flex settings, editable Unicode text, and English/Russian/Arabic/Chinese.
The AI sets the rig's Speed parameter. The Wave action triggers the animation.

Mouse operates buttons and slider. Tab/Shift-Tab changes focus, Enter activates;
the Input Actions UI.Up/Down/Left/Right/Submit/Cancel are mapped to D-pad/A/B.
Arrow keys are also UI actions; a focused slider adjusts in 5% steps. Text-input
Left/Right stay inside the field and do not move focus. Narrow windows wrap the language column
below the controls; wheel scrolls the containing view and focus scrolls its
control into view. Remap Wave waits for a new key/button and writes
Bindings.override in the sample directory. Close the window to quit.
A physical controller and a running native input method are optional; they are
not simulated by merely rendering translated text.

The normal editor Build Game/CLI export also loads this generated project from
its `.zpak`. Its language/audio buttons and slider use existing compiled visual
scripts and its gamepad UI actions come from Assets/input.zinput. The two custom
C host buttons (Remap and Wave) are disabled in that export fixture. They are
active in runtime_ui_example, which demonstrates application C callbacks;
exporting arbitrary custom host code is not part of this package.

## Text

`text.h` provides owned/reference-counted `ZTextLayout` objects; balance every
`z_text_layout` with `z_text_free`, including cache hits. Fonts remain owned by
the font cache. Release layouts before clearing fonts or changing fallback chains.
All text/UI APIs use the single host thread.

* UTF-8 decoding, Unicode bidi paragraphs/visual runs (SheenBidi), OpenType
  shaping (HarfBuzz), grapheme and line breaks (libunibreak).
* Script/direction/font runs preserve original UTF-8 byte clusters. Combining
  marks stay with their base font. Fallback uses matching em scale/baseline.
* Arabic joining, mixed LTR/RTL, ligatures, CJK wrap, explicit newlines and
  trailing empty lines. Caret/hit testing snaps to grapheme/shaping clusters;
  internal positions inside a ligature are deliberately not offered.
* TTF/OTF and TTC face 0 through stb_truetype; 6..128 pixel primary height.
  Runtime layouts are cached in a 64-entry LRU. A live caller-owned layout
  survives cache eviction. Layout input is bounded to 16,384 UTF-8 bytes.
* Lazy, non-moving glyph atlases: up to eight 1024² RGBA pages and 8,192 glyph
  rasters per cached font, up to 64 font/size objects. Only dirty pages upload.
  CPU backing pages are retained; each allocated page is 4 MiB CPU plus 4 MiB
  GPU. No eviction/repacking invalidates a prepared layout's UVs. Exceeding the
  raster budget skips further glyphs; size/font choices should respect budgets.
* Fonts are engine assets, not silently selected from the operating system.
  Unsupported characters use font glyph 0. No color emoji, variable-axis UI,
  rich text, selection editor or OS accessibility bridge is claimed.

Use a font chain in each ZUI.font (or z_font_get):

```text
ZFONT 1
font "Assets/Fonts/Roboto-Medium.ttf"
font "Assets/Fonts/NotoSansArabic-Regular.ttf"
font "Assets/Fonts/DroidSansFallbackFull.ttf"
```

Paths are project/VFS paths. Up to eight fallback files; missing fallbacks are
skipped. A missing primary font fails loading. Rebuild/clear font cache after
changing a font asset. `.zfont` is version 1 and contains no generated atlas.

Text inputs now insert at their caret, support Home/End, logical Left/Right,
Delete/Backspace by complete shaping cluster, and pointer hit testing. Existing
ZUI.text capacity remains 128 bytes (127 payload), not 127 Unicode characters;
max_chars adds a codepoint limit. IME preedit is transient and underlined, separate
from committed scene text. ZInput exposes composition/cursor/change events;
committing with Enter does not also submit the form. X11 negotiates XIM preedit
callbacks with a PreeditNothing fallback; Win32 receives IMM preedit and normal
WM_CHAR commits. Native IME candidate windows remain the input method's UI.
Native XIM/IMM composition with actual IME services and Windows runtime still
need platform/hardware coverage; mock composition is tested here.

## Flex, scale and invalidation

`Z_LAYOUT_FLEX_ROW` / `Z_LAYOUT_FLEX_COLUMN` opt in; old layouts are unchanged.
Children use size or positive flex_basis, nonnegative flex_grow/flex_shrink,
min_size/max_size (zero max is unbounded), symmetric X/Y margin, wrapping,
spacing as row/column gap, symmetric parent padding, start/center/end/
space-between/space-around justify, start/center/end/stretch cross alignment
and align_self override. Shrink is weighted by basis and constraints freeze
iteratively. The existing scroll/clipping hierarchy applies to flex content.

This is a fixed-pixel CSS-inspired subset: no percentage sizes, DOM/CSS parser,
absolute/flex mixtures, intrinsic-content measurement, auto margins, baseline
alignment, reverse directions or align-content. Nested flex and anchored roots
compose through the existing scene hierarchy.

z_ui_set_scale(.25..8) sets host display scale for logical geometry, fonts,
picking and scroll ranges. The host chooses the desired DPI scale; OS automatic
per-monitor DPI negotiation is not claimed. Existing scenes default to scale 1.

z_ui_layout_prepare detects geometry/hierarchy edits and resizes, invalidates the
retained geometry cache, and leaves hover/colors/text out of geometry hashes.
Call it before batches of direct rectangle queries; render/pick/runtime do this
automatically. z_ui_layout_invalidate is available after bulk changes. Only one
scene's geometry is cached at a time; switching scenes is safe. Geometry checks
are linear in scene slots; unchanged rectangles avoid layout recomputation.
Wrapped flex line construction allocates only when geometry is recomputed.

## Runtime styles, data and animation

ZRuntime owns a ZUIRuntime (rt.ui), reset on scene replacement. Direct C hosts
may create their own with z_ui_runtime_create/free. Runtime styles/models are C
application state, not editor-authored assets in this package.

Register ZUIStyle values with z_ui_style_set; parent styles must exist and cycles
are rejected. Style names inherit through UI ancestors. Explicit field masks
select color/font/size/fill; ZUI.style_overrides preserves local values. Normal,
hover/focus, pressed and disabled colors transition with smoothstep. Register
fonts through .zfont for multilingual styles. A theme is a set of these styles;
replace their definitions at runtime to change theme. Existing explicit colors
remain the default if no style is assigned.

Properties own copied strings and use generation-checked handles. A binding
links an entity handle and a field (text, numeric value, checked, interactable)
to a type-compatible property. Property writes set dirty flags; only dirty
bindings apply, without searching arbitrary game objects. Two-way feedback
publishes edited widget values after pointer/text handling. Destroying a property
removes its bindings; destroyed/reused entities cannot receive stale writes.
The current bounds are 128 properties, 256 bindings and 64 styles per context;
property strings have a 511-byte limit, widget text its smaller legacy limit.

```c
ZUIProperty volume = z_ui_property_create(rt.ui,
    (ZUIValue){.type=Z_UI_NUMBER, .number=.5});
z_ui_bind(rt.ui, slider, Z_UI_BIND_VALUE, volume, true);
// After z_runtime_update: read the model, apply to the audio bus when changed.
```

z_ui_animate supports value, width/height, X/Y offset and alpha; linear,
smoothstep and ease-out easing, replacement/cancellation and entity lifetime
checks, up to 64 active transitions. Color/alpha/value animation leaves geometry
cached; dimensions/offsets dirty geometry through normal change detection.
Bindings and animations targeting the same field need an application-selected
owner. No general animation graph/UI timeline editor is introduced here.

Navigation is available independently with z_ui_navigate, or automatically via
ZRuntime keyboard/optional Input Map named UI.* actions. Applications should
use the Input Actions context/consumption API from 2.1 to separate focused menu
controls from gameplay actions. Spatial navigation and scene-order tabbing skip
disabled/inactive/destroyed controls, and focused controls are highlighted.

## Localization

`.zloc` **v1** remains the table format. Load is transactional: unsupported
headers/malformed quoted fields preserve the previous table. Language changes
increment z_loc_revision and update text bindings. Region tags fall back to their
base language (ru-RU → ru); missing translations fall back to the first table
language, then the key. Unbound labels beginning with # resolve during drawing.
There are at most 12 languages per loaded table and 15 bytes per language name.

Plural variants are ordinary keys: items.zero/one/two/few/many/other. Use
z_loc_plural(key, integer_count), or z_loc_format with named {arguments}; {{/}}
escape braces. Bounded output reports missing arguments/truncation. Integer
rules cover en/de/es/it, fr/pt, ru/uk/be, pl, cs/sk, ar, zh/ja/ko; other languages
use one/other. This is not a full ICU MessageFormat/CLDR decimal, date, currency
or locale-specific numeric formatting implementation. Supply formatted string
arguments from the application where needed.

## Font provenance and notices

Original font binaries are included, not generated from unlicensed samples:
Roboto-Medium.ttf is copied from the repository's existing editor font (Google,
Apache 2.0); NotoSansArabic-Regular.ttf is the system Noto core distribution
(Google, SIL OFL 1.1); DroidSansFallbackFull.ttf is the system Android Droid
fallback (Google, Apache 2.0). Their original Debian package copyright/license
records and Apache-2.0.txt accompany them. Noto-COPYRIGHT also identifies Debian
packaging separately; only the font binary is copied. Geometry, sounds and rig
come from the original stage-2 fixtures. Unicode source/version/license details:
[third_party/README.unicode.md](../../third_party/README.unicode.md).

## Validation

CPU tests cover mixed shaping/fallback, Arabic visual clusters, combining marks,
CJK wrap, trailing newlines, caret/hit testing, malformed UTF-8, flex freeze/
wrap/scale/picking, cache reuse, binding types/lifetimes/two-way feedback,
theme inheritance/cycle rejection, animation invalidation, navigation,
scene round-trip, input preedit, plural formatting and transactional load.
On GNU-compatible ELF builds, a warmed 2,000-iteration layout/binding/text loop
asserts no engine z_alloc/z_realloc calls. This does not claim that every engine
or vendor allocation is intercepted.

The OpenGL test actually renders Latin/Cyrillic, CJK and Arabic into an FBO,
checks ink in each band and stable output after additional atlas glyph uploads.
It is separate from CPU tests and reports skip when no GL context is available;
a skip is not treated as actual GPU coverage. Release export and native window
smoke checks are recorded in ROADMAP.md, including platform limitations and
measurements. Build sizes and performance are machine/configuration specific.
