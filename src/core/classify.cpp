// SPDX-License-Identifier: AGPL-3.0-only
#include "classify.h"

#include <cmath>
#include <string>
#include <vector>

#include "catalog.h"
#include "float_bits.h"

namespace vcompat {
namespace {

  using json::childPath;
  using json::Value;

  const char* kStage = "upgrade";

  bool integralValue(const Value& v, long long& out) {
    if (!v.isNumber())
      return false;
    double d = v.asDouble();
    if (!bits::isFinite(d) || std::floor(d) != d || d < -1.0e9 || d > 1.0e9)
      return false;
    out = static_cast<long long>(d);
    return true;
  }

  bool startsWith(const std::string& s, const char* prefix) {
    return s.compare(0, std::char_traits<char>::length(prefix), prefix) == 0;
  }

  bool endsWith(const std::string& s, const char* suffix) {
    size_t n = std::char_traits<char>::length(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
  }

  // modulation_<1..64>_ramp_up / _ramp_down
  bool isModulationRampKey(const std::string& name) {
    if (!startsWith(name, "modulation_"))
      return false;
    const char* suffix = endsWith(name, "_ramp_up") ? "_ramp_up" : endsWith(name, "_ramp_down") ? "_ramp_down" : nullptr;
    if (suffix == nullptr)
      return false;
    std::string number = name.substr(11, name.size() - 11 - std::char_traits<char>::length(suffix));
    if (number.empty() || number.size() > 2)
      return false;
    for (char ch : number) {
      if (ch < '0' || ch > '9')
        return false;
    }
    int n = std::stoi(number);
    return n >= 1 && n <= 64;
  }

  bool isSpectralMorphPhaseKey(const std::string& name) {
    return name == "osc_1_spectral_morph_phase" || name == "osc_2_spectral_morph_phase" ||
           name == "osc_3_spectral_morph_phase";
  }

  bool isV16Key(const std::string& name) {
    return name == "custom_warps" || name == "random_values" || isModulationRampKey(name) ||
           isSpectralMorphPhaseKey(name);
  }

  void raise(int& tier, std::string& reason, const std::string& why) {
    if (tier < 3) {
      tier = 3;
      reason = "post-1.0.6 feature used: " + why;
    }
  }

  std::string joinNames(const std::vector<std::string>& names) {
    std::string out;
    for (size_t i = 0; i < names.size() && i < 8; ++i)
      out += (i ? ", " : "") + names[i];
    if (names.size() > 8)
      out += ", ...";
    return out;
  }

} // namespace

  Classification classify(const json::Value& root, const Version& version, ImportReport& report) {
    Classification c;
    const Value* settings = root.find("settings");
    bool sub_octave = settings && settings->isObject() && settings->has("sub_octave");
    std::string v = versionString(version);

    if (version.major >= 2) {
      c.tier = 4;
      c.refuse = true;
      c.reason = "saved by " + v + "; 2.x and later use an unknown format";
      report.add(Severity::Error, "version.unsupported_future", "/synth_version",
                 "presets from " + v + " (2.0 or later) are refused: their format is unknown", "classify");
      return c;
    }

    int feature = compareFeatureVersions(version, kEngineVersion);
    if (feature <= 0) {
      c.tier = 1;
      c.legacyUpgrade = compareVersions(version, kEngineVersion) < 0 || sub_octave;
      c.reason = "saved by " + v + " (<= 1.0.x): the same code path as the 1.0.6 engine";
      if (compareVersions(version, kEngineVersion) > 0)
        report.add(Severity::Info, "version.newer_patch", "/synth_version",
                   "saved by " + v + ", a newer 1.0 patch release; upstream 1.0.6 loads it without conversion and so does this loader",
                   "classify");
      if (c.legacyUpgrade)
        report.add(Severity::Info, "version.legacy_upgrade", "/synth_version",
                   "saved by " + v + "; converted with upstream LoadSave::updateFromOldVersion", "classify");
      return c;
    }

    c.compat1x = true;
    c.tier = 2;
    if (version.major == 1 && (version.minor == 5 || version.minor == 6)) {
      c.reason = "saved by " + v + "; loaded through the 1.x compatibility layer";
      report.add(Severity::Info, "version.compat_1x", "/synth_version",
                 "saved by " + v + "; the upstream 1.0.6 loader refuses this version, the 1.x layer converts it", "classify");
    }
    else {
      c.tier = 3;
      c.reason = "saved by " + v + "; no information about this 1.x format, loaded approximately";
      report.add(Severity::Warning, "version.unknown_1x", "/synth_version",
                 "saved by " + v + ", a 1.x version this loader has no information about; loaded approximately through the 1.x layer",
                 "classify");
    }
    return c;
  }

  std::set<std::string> known1xSettings(const json::Value& settings) {
    std::set<std::string> keys;
    for (const Value::Member& m : settings.members()) {
      if (isV16Key(m.first))
        keys.insert(m.first);
    }
    return keys;
  }

  void apply1xLayer(json::Value& root, const Version& version, ImportReport& report, int& tier,
                    std::string& tierReason) {
    Value* settings = root.find("settings");
    if (settings == nullptr || !settings->isObject())
      return;
    Version v15;
    v15.major = 1;
    v15.minor = 5;

    // 1. Unison stack styles were renumbered in 1.5.0 (SLOPPY 2ab38d4): index 4 is
    //    the new "Octave + 7"; 1.0.6's 4..10 moved to 5..11; 12 is "Sub Harmonics".
    if (compareVersions(version, v15) >= 0) {
      for (int osc = 1; osc <= 3; ++osc) {
        std::string key = "osc_" + std::to_string(osc) + "_stack_style";
        Value* value = settings->find(key);
        if (value == nullptr)
          continue;
        std::string path = childPath("/settings", key);
        long long index = 0;
        if (!integralValue(*value, index)) {
          report.add(Severity::Warning, "feature.unison_unknown", path,
                     "non-integer unison stack style; reset to the default (Normal)", kStage);
          settings->set(key, Value::number(0.0));
          raise(tier, tierReason, key);
          continue;
        }
        if (index <= 3)
          continue;
        if (index == 4) {
          report.add(Severity::Warning, "feature.unison_octave_plus_7", path,
                     "1.5+ stack style \"Octave + 7\" has no 1.0.6 equivalent; approximated with \"Octave\" (3)", kStage);
          settings->set(key, Value::number(3.0));
          raise(tier, tierReason, key + " = Octave + 7");
        }
        else if (index <= 11) {
          report.add(Severity::Info, "upgrade.unison_renumbered", path,
                     "stack style " + std::to_string(index) + " (1.5+ numbering) mapped to " +
                     std::to_string(index - 1) + " (1.0.6 numbering)", kStage);
          settings->set(key, Value::number(static_cast<double>(index - 1)));
        }
        else if (index == 12) {
          report.add(Severity::Warning, "feature.unison_sub_harmonics", path,
                     "1.5+ stack style \"Sub Harmonics\" has no 1.0.6 equivalent; approximated with \"Normal\" (0)", kStage);
          settings->set(key, Value::number(0.0));
          raise(tier, tierReason, key + " = Sub Harmonics");
        }
        else {
          report.add(Severity::Warning, "feature.unison_unknown", path,
                     "unknown stack style " + std::to_string(index) + "; reset to the default (Normal)", kStage);
          settings->set(key, Value::number(0.0));
          raise(tier, tierReason, key);
        }
      }
    }

    // 2. Settings added by 1.6 (SLOPPY 2ab38d4). Kept in the document, ignored by
    //    the 1.0.6 engine; a non-default value means a feature the engine lacks.
    std::vector<std::string> v16;
    for (const Value::Member& m : settings->members()) {
      if (isV16Key(m.first))
        v16.push_back(m.first);
    }
    if (!v16.empty())
      report.add(Severity::Warning, "version.v16_keys", "/settings",
                 std::to_string(v16.size()) + " setting(s) introduced after 1.0.6 are kept in the document but not used by the engine: " +
                 joinNames(v16), kStage);
    for (const std::string& key : v16) {
      const Value& value = *settings->find(key);
      std::string path = childPath("/settings", key);
      bool non_default = false;
      std::string what;
      if (key == "custom_warps") {
        non_default = !(value.isNull() || ((value.isArray() || value.isObject()) && value.size() == 0));
        what = "custom spectral warps";
      }
      else if (key == "random_values") {
        what = "seeded random values";
        if (!value.isArray())
          non_default = true;
        else {
          for (const Value& item : value.items()) {
            const Value* seed = item.isObject() ? item.find("seed") : nullptr;
            long long s = 0;
            if (seed == nullptr || !integralValue(*seed, s) || s != 4 || item.size() != 1)
              non_default = true;
          }
        }
      }
      else if (isModulationRampKey(key)) {
        what = "modulation ramp time";
        non_default = !(value.isNumber() && value.asDouble() == -10.0);
      }
      else if (isSpectralMorphPhaseKey(key)) {
        what = "spectral morph phase";
        non_default = !(value.isNumber() && value.asDouble() == 0.5);
      }
      if (non_default) {
        report.add(Severity::Warning, "feature.v16_non_default", path,
                   what + " is set to a non-default value; the 1.0.6 engine has no such feature and ignores it", kStage);
        raise(tier, tierReason, key);
      }
    }

    // 3. Choices outside the 1.0.6 list (for example spectral morphs added in 1.5.1)
    //    are reset to the default. view_* settings only affect the editor: silent.
    for (const catalog::ControlSpec& spec : catalog::controls()) {
      if (!spec.indexed)
        continue;
      Value* value = settings->find(spec.name);
      if (value == nullptr || !value->isNumber())
        continue;
      if (value->asDouble() >= spec.min && value->asDouble() <= spec.max)
        continue;
      if (startsWith(spec.name, "view_")) {
        settings->set(spec.name, Value::number(spec.defaultValue));
        continue;
      }
      report.add(Severity::Warning, "feature.unknown_choice", childPath("/settings", spec.name),
                 "choice " + json::formatDouble(value->asDouble()) + " does not exist in 1.0.6 (valid: " + json::formatDouble(spec.min) +
                 " to " + json::formatDouble(spec.max) + "); reset to the default " + json::formatDouble(spec.defaultValue),
                 kStage);
      const auto original = json::formatDouble(value->asDouble());
      settings->set(spec.name, Value::number(spec.defaultValue));
      raise(tier, tierReason, spec.name + " = " + original);
    }
  }

  void reportStubFeatures(const json::Value& root, ImportReport& report) {
    const Value* settings = root.find("settings");
    if (settings == nullptr || !settings->isObject())
      return;
    // FormantFilter::kVocalTract (style 2 of the Formant model, 5) is a stub in the
    // public 1.0.6 source.
    const char* filters[] = { "filter_1", "filter_2", "filter_fx" };
    for (const char* filter : filters) {
      const Value* model = settings->find(std::string(filter) + "_model");
      const Value* style = settings->find(std::string(filter) + "_style");
      long long m = 0, s = 0;
      if (model && style && integralValue(*model, m) && integralValue(*style, s) && m == 5 && s == 2)
        report.add(Severity::Warning, "feature.formant_vocal_tract_stub", childPath("/settings", std::string(filter) + "_style"),
                   "the Formant filter's vocal-tract style is a stub in the public 1.0.6 source; the result may differ from retail Vital",
                   "classify");
    }
  }

} // namespace vcompat
