// SPDX-License-Identifier: AGPL-3.0-only
#include "vcompat/preset.h"
#include "document.h"
#include "codec.h"
#include "classify.h"
#include "validator.h"
#include "normalizer.h"
#include "upgrade.h"
#include <exception>
#include <cmath>
#include "float_bits.h"
namespace vcompat {
bool validBuildRate(double rate) {
  return bits::isFinite(rate) && rate >= 1000 && rate <= 384000 && std::floor(rate) == rate;
}
PresetDocument::PresetDocument() : impl_(std::make_unique<Impl>()) {}
PresetDocument::~PresetDocument() = default;
std::unique_ptr<PresetDocument> readPreset(const std::uint8_t* data, size_t size,
                                         ImportReport& report, const LoadLimits& limits) {
  report = ImportReport{};
  report.sizeBytes = size;
  try {
    if (size > limits.maxFileBytes) {
      report.add(Severity::Error, "file.too_large", "", "preset exceeds the file-size limit", "read");
      return nullptr;
    }
    if (!data && size) {
      report.add(Severity::Error, "file.invalid_buffer", "", "null input buffer", "read");
      return nullptr;
    }
    const char* bytes = data ? reinterpret_cast<const char*>(data) : "";
    report.sha256 = sha256Hex(bytes, size);
    auto result = DocumentAccess::create();
    auto& d = DocumentAccess::get(*result);
    json::ParseError error;
    if (!json::parse(bytes, size, d.original, error, {limits.maxJsonDepth, limits.maxJsonValues})) {
      report.add(Severity::Error, error.code, "", error.message, "read");
      return nullptr;
    }
    if (!validateTopLevel(d.original, report, limits, "validate", d.sourceVersion)) return nullptr;
    report.sourceVersion = d.original.find("synth_version")->asString();
    auto classification = classify(d.original, d.sourceVersion, report);
    report.tier = classification.tier;
    report.tierReason = classification.reason;
    if (classification.refuse) return nullptr;
    ValidationOptions validation;
    validation.version = d.sourceVersion;
    if (!validateDocument(d.original, report, limits, validation)) return nullptr;
    d.loadable = d.original;
    if (classification.legacyUpgrade && !upgradeLegacy(d.loadable, d.sourceVersion, report)) return nullptr;
    if (classification.compat1x) {
      report.add(Severity::Warning, "version.provisional_rules", "/synth_version",
                 "1.5/1.6 conversions are provisional; not independently verified against retail presets", "upgrade");
      apply1xLayer(d.loadable, d.sourceVersion, report, report.tier, report.tierReason);
    }
    auto extra = known1xSettings(*d.loadable.find("settings"));
    validation.phase = ValidationPhase::Upgraded;
    validation.stage = "validate_upgraded";
    validation.extraKnownSettings = classification.compat1x ? &extra : nullptr;
    if (!validateDocument(d.loadable, report, limits, validation)) return nullptr;
    if (classification.compat1x && report.tier < 3 &&
        (report.hasCode("modulation.unknown_source") || report.hasCode("modulation.unknown_destination"))) {
      report.tier = 3;
      report.tierReason = "modulation endpoints unavailable in the 1.0.6 engine are skipped";
    }
    normalize(d.loadable, report);
    reportStubFeatures(d.loadable, report);
    d.tier = report.tier;
    const auto* sample = d.loadable.find("settings")->find("sample");
    d.hasSample = sample && sample->isObject();
    return result;
  } catch (const std::exception& e) {
    report.add(Severity::Error, "read.failed", "", e.what(), "read");
  } catch (...) {
    report.add(Severity::Error, "read.failed", "", "unknown exception", "read");
  }
  return nullptr;
}
std::string originalDocumentJson(const PresetDocument& d) {
  return json::writeCanonical(DocumentAccess::get(d).original);
}
std::string loadableDocumentJson(const PresetDocument& d) {
  return json::writeCanonical(DocumentAccess::get(d).loadable);
}
}
