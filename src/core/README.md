# src/core — P3 preset loader

Implemented and built as `vcompat_core` (C++17). Public API:
`include/vcompat/{preset,import_report}.h`. The CLI is `vcompat-preset`.

The files directly in this directory form the safe half: strict JSON, codecs,
reports, version classification, validation, normalization, immutable original /
loadable documents and out-of-line finite checks. They include no upstream,
nlohmann or shim headers; they explicitly disable fast-math and LTO.

Only `engine/` sees upstream headers. Its catalog, DOM bridge, legacy conversion,
fresh-engine builder, actual state dumps, default export and render smoke check
use upstream's compile definitions and arithmetic flags. Shim paths remain private.
Every accept/reject or rendered-buffer finite check runs in the safe half.

Read `docs/DESIGN.md` section 10 for ranges, tiers, deviations and the distinction
between format compatibility, finite rendering and unmeasured sound reproduction.
`HANDOFF.md` and `PROGRESS.md` record current verification and remaining work.
