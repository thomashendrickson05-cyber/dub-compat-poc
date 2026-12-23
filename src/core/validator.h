// SPDX-License-Identifier: AGPL-3.0-only
//
// PresetValidator: schema, type, range, decoded-size, finiteness and resource checks
// for a parsed .vital document. Runs twice: on the document as read (before the
// upstream version upgrader touches it) and again on the upgraded document (before
// anything reaches the engine). Every failure becomes an Error with a JSON path;
// see docs/DESIGN.md "P3 validation rules" for the full table.
#pragma once

#include <set>
#include <string>

#include "json_value.h"
#include "version.h"
#include "vcompat/import_report.h"
#include "vcompat/preset.h"

namespace vcompat {

  enum class ValidationPhase {
    Original,  // as read; may be in a pre-1.0.6 format that the upgrader converts
    Upgraded   // what the builder will load: must be in the 1.0.6 format
  };

  struct ValidationOptions {
    ValidationPhase phase = ValidationPhase::Original;
    const char* stage = "validate";
    Version version;                       // parsed synth_version
    const std::set<std::string>* extraKnownSettings = nullptr;  // e.g. 1.6 keys (reported elsewhere)
  };

  // Checks the top level only: object, synth_version string in strict form,
  // settings object, metadata strings. Fills `version` on success.
  bool validateTopLevel(const json::Value& root, ImportReport& report, const LoadLimits& limits,
                        const char* stage, Version& version);

  // Full check. Returns true if it added no Error.
  bool validateDocument(const json::Value& root, ImportReport& report, const LoadLimits& limits,
                        const ValidationOptions& options);

  // Estimated peak memory, in bytes, that building this document would allocate
  // for samples and audio-file wavetable sources (decoded data, band-limited copies
  // and transient decode buffers). Exposed for tests.
  size_t estimateMemory(const json::Value& root, ValidationPhase phase, const Version& version);

} // namespace vcompat
