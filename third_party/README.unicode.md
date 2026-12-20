# Runtime Unicode dependencies

Pinned source distributions; compiled into `libzephyra.a`, with no host package
or network required by CMake or exported games. Original source notices retained.

* HarfBuzz **8.3.0**, `https://github.com/harfbuzz/harfbuzz/archive/refs/tags/8.3.0.tar.gz`.
  `src/` and `COPYING`; MIT-style permission in COPYING. Unity build
  `src/harfbuzz.cc`, OpenType shapers, bundled Unicode tables. No FreeType,
  Graphite, ICU, platform font lookup, font subsetting or runtime file lookup.
  Rasterization uses the engine's existing stb_truetype implementation. HB is
  configured for single-threaded host UI (`HB_NO_MT`); do not concurrently call
  the font/text APIs. We do not expose HarfBuzz in the public C API.
* SheenBidi **2.6**, `https://github.com/Tehreer/SheenBidi/archive/refs/tags/v2.6.tar.gz`.
  `Headers/`, `Source/`, Apache **2.0** LICENSE. Unity build with SB_CONFIG_UNITY.
  Unicode bidi paragraph embedding levels and visual line runs, before shaping.
* libunibreak **6.1**, `https://github.com/adah1972/libunibreak/archive/refs/tags/libunibreak_6_1.tar.gz`.
  C sources/headers and zlib-style LICENCE. Unicode grapheme boundaries and line
  break opportunities; scripts/tests are not run or needed during builds.

The original implementation sources are unmodified. Integration/build options
are maintained in `engine/CMakeLists.txt`. FriBidi was evaluated but is **not**
vendored or linked. These dependencies introduce no LGPL component.

Export copies these three license notices to `Build/licenses`. Font assets have
separate licenses; the runtime UI example ships the original fonts and notices
inside Assets/Fonts. Distribution audits of other dependencies remain in 4.1.
