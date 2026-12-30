# Rich script data and built-in interface languages

## Compatibility

Rich graphs are written as `ZGRAPH 2`; legacy graphs remain `ZGRAPH 1` and both versions are readable. A graph uses version 2 when it declares function scopes, new value types or new nodes. Existing source projects remain readable. Binary player/AOT SDKs must be rebuilt: script ABI 3, desktop module ABI 10 (Linux) / 11 (MinGW). Package ABI remains 3.

## References and widgets

Actor and widget tokens are non-owning, process-lifetime monotonically issued identities. Access checks the runtime table, live entity generation and persistent identity; queued destruction also invalidates access. Scene changes clear the runtime table without restarting the process token sequence. Exhaustion returns null rather than recycling an identity. Null is -1; 0 retains the legacy Self convention.

Actor Class is a typed path value with an Actor asset picker and Content Browser drag-and-drop; class tests use the existing Actor inheritance resolver. Create Widget instantiates a UI-root prefab, returns its reference, and assigns additive-scene ownership. Attach Widget rejects cycles and cross-owner parenting. Remove Widget defers destruction safely and invalidates access immediately. Only null/Self reference defaults are persistable; live runtime tokens cannot be exported as asset defaults.

## Functions

Variables can be Global, Input, Output or Local and declare an owning function. The graph-wide storage limit remains 16 variables. A call supports four typed inputs and two typed outputs. Outputs are assigned through scoped variables before the body ends. Calls restore all scoped slots on return while ordinary functions retain explicit global mutations. Function call ports show declared parameter names/types. Stored named bindings survive parameter reordering and local renames; removed or incompatible inherited parameters require an explicit reconnect. Inherited signatures retain their order and types; defaults may be overridden. Unconnected opaque inputs use the declared default. Wide/composite outputs use bounded transient copies rather than float conversion.

Pure Function calls require a function marked Pure. Validation rejects execution side effects, global assignments, foreign scoped variables and random-number mutation. Both interpreters and generated C11 use the shared call-frame implementation. Calls are bounded to 16 nested frames; transient typed results are bounded to 1024 per dispatch. Existing parameterless function/event graphs remain valid.

## Struct and Enum

Content Browser creates `.zstruct` and `.zenum` assets in the current folder. Asset Properties provides structured member editing, source validation, history and Save All integration. `ZTYPE 1` JSON records stable type identity, monotonically allocated member IDs and explicit enum values. Display-name changes preserve identity. Removed enumerators and incompatible field type changes fail explicit migration; they do not silently become another value.

Structs have at most 16 fields, including nested Structs, Vector3, Enum and array-valued fields. Typed arrays preserve scalar/reference/Vector3/enum/Struct elements and are bounded to 16 entries. Nested values use inline CBOR with an interned schema/identity dictionary in the existing `ZValue` buffer: 1024 encoded bytes, eight levels and 128 value nodes. They add no owning pointers or persistent per-value allocations. Recursive by-value schemas and arrays of arrays are rejected. Oversized edits/migrations fail transactionally instead of truncating values. Enum values retain signed 64-bit integers. Typed variables, function frames and copies preserve metadata. Get Struct Member / With Struct Member and Enum Equal share runtime helpers in interpreted and generated graphs. The property editor recursively edits typed fields and elements. Declared schemas propagate through member/array/function nodes into pin validation and the member picker. The asset coordinator discovers and rewrites flat and TREE-encoded asset paths in graph/scene/type defaults during reference transactions. Type dependencies are included in graph validation; dirty dependencies must be saved first.

## Interface catalog

Editor and Hub share the built-in English/Russian/Japanese catalog through `z_interface_text`. Every registered row has a permanent `ui.NNNN` key; legacy English lookups remain supported during migration. Missing keys and invalid language selections fall back to English. Game localization, serialized node keys and user asset names remain separate.

Localized ImGui captions retain a `###` identity based on the original label so language changes preserve widget/window IDs. Static and rendered diagnostic strings use the same catalog. Rendered-template substitution copies captured filenames and values as text; it never executes them as format strings. Technical diagnostic reports and external OS/compiler output retain their original wording for copying to issue reports. The compact licensed font subset covers every catalog codepoint when merged with Roboto; arbitrary CJK user content can require a project font. The shared platform bridge displays composition text, positions IME candidates at the input caret on Windows and supplies XIM spot coordinates on Linux. Committed characters remain a separate event path to prevent duplication.

## Hub recovery

Atomic metadata replacement uses `MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH)` on Windows. Recovery includes nested native AOT kit transactions as well as target SDKs. Package lifecycle tests cover patch replacement, parallel minor versions, rollback, corrupt/missing local archives, cancellation and retry. Network failures preserve the previous catalog and installed version.

## Validation

The common acceptance batch passed 73/73 Linux CPU/OpenGL tests, 61/61 Windows CPU tests plus the render-pipeline OpenGL regression under Wine, and 4/4 Hub catalog/package/recovery/UX fixtures on each host. It covers C11/interpreter parity, nested serialization/migration and encoded-reference moves. Script parity includes widget creation, string/int64 multi-output returns, typed arrays of Struct parameters/results, chained member reads and identical execution-budget termination. The data regression covers 4096 entity-slot reuses, scene reset, explicit migrations, recursive-schema rejection, transactional budget failures, named parameter bindings and catalog placeholders.

The built-in catalog contains 1,399 English/Russian/Japanese rows. Font inspection reports zero missing catalog codepoints across the merged interface fonts. Opt-in `ZEPHYRA_AUTOTEST=interface` (editor, isolated `ZEPHYRA_EDITOR_CONFIG`) and `--smoke-interface` (native Hub) exercise actual bundled glyphs, expanded captions and Cyrillic/Japanese composition/commit events in all three languages. Editor configuration reload and fresh Hub library instances verify language persistence.

Native Windows input-method candidates, physical Switch and platform accessibility/visual review remain hardware acceptance in 5.18. Synthetic composition/commit tests do not claim validation of an installed Japanese IME. Complete matching engine/Hub packages are required after the ABI changes. No stable release is published by this work.
