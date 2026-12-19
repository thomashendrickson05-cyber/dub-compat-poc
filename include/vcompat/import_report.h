// SPDX-License-Identifier: AGPL-3.0-only
//
// Public: the report produced while importing a .vital preset. Uses only standard
// types; no upstream (Vital) or nlohmann type appears in any public header.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace vcompat {

  enum class Severity { Info, Warning, Error };

  const char* severityName(Severity severity);

  struct ImportIssue {
    Severity severity = Severity::Info;
    std::string code;      // stable, machine-readable, e.g. "lfo.num_points_range"
    std::string jsonPath;  // RFC 6901 pointer into the document, e.g. "/settings/lfos/2/num_points"
    std::string message;   // human-readable explanation
    std::string stage;     // read | validate | classify | upgrade | validate_upgraded | normalize | build
  };

  struct ImportReport {
    std::string sha256;         // of the original bytes
    size_t sizeBytes = 0;
    std::string sourceVersion;  // synth_version as found ("" if missing)
    int tier = 0;               // 1..4, see docs/DESIGN.md "Fidelity tiers"; 0 = not classified
    std::string tierReason;
    std::vector<std::string> upgradeSteps;  // upstream updateFromOldVersion steps that applied
    std::vector<ImportIssue> issues;

    bool ok() const;                       // no Error issue
    size_t count(Severity severity) const;
    bool hasCode(const std::string& code) const;
    const ImportIssue* firstError() const;

    void add(Severity severity, std::string code, std::string jsonPath, std::string message,
             std::string stage);

    // Canonical JSON (sorted keys) for machine consumption and golden files.
    std::string toJson() const;
  };

} // namespace vcompat
