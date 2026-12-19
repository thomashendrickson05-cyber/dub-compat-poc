# src/core — P3 preset loader (WORK IN PROGRESS, NOT BUILT)

**Status: unfinished.** Nothing in this directory or in `include/vcompat/` is wired into
CMake yet, so CI does not compile it. Every `.cpp` here passes
`g++`/`clang++ -std=c++17 -fsyntax-only -Wall -Wextra -Werror -Iinclude -Isrc/core`
(log: `docs/evidence/p3-wip/syntax-check.log`), but none of it has been linked, run or
tested. See `HANDOFF.md` (repository root), sections 6 and 7, for the exact state of
each file and the remaining work.

| File | State |
|---|---|
| `float_bits.h` | Done (bit-level finiteness tests; immune to fast-math) |
| `json_value.h/.cpp` | Done, untested (strict RFC 8259 parser, canonical writer) |
| `codec.h/.cpp` | Done, untested (strict Base64, SHA-256) |
| `import_report.cpp` | Done, untested |
| `version.h/.cpp` | Done, untested |
| `validator.h/.cpp` | Written, untested; depends on `catalog.h` (not implemented) |
| `classify.h/.cpp` | Written, untested (tier classifier, 1.x layer, stub-feature warnings) |
| `catalog.h` | Interface only; implementation `engine/catalog.cpp` not written |
| `document.h` | Internal `PresetDocument` definition |
| normalizer, preset reader pipeline | **Not written** |
| `engine/` (catalog, json bridge, upgrade, builder, dump, default document, render check) | **Not written** (directory empty) |

Build rule to implement (see HANDOFF.md 5.3): everything directly in `src/core/` is the
"safe half", compiled **without** fast-math and without any upstream or nlohmann
header; `src/core/engine/` is the only part that includes upstream headers and is
compiled with upstream's flags.
