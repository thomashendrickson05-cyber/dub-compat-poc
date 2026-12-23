// SPDX-License-Identifier: AGPL-3.0-only
//
// PresetValidator. Built without fast-math (see src/core/CMakeLists.txt) and makes
// every finiteness decision with the bit tests of float_bits.h, so the checks hold
// in the final linked program whatever flags other translation units use.
//
// Ranges: "safe" bounds are hard limits (Error outside); "typical" bounds are the
// ones upstream's editor allows (Warning outside, value kept). Where a value feeds
// an integer conversion, an array index or a loop count upstream, the safe bound is
// what keeps that conversion defined and the index in range; the reason is noted at
// each rule. The full table is in docs/DESIGN.md, "P3 validation rules".
#include "validator.h"

#include <cmath>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include "catalog.h"
#include "codec.h"
#include "float_bits.h"

namespace vcompat {
namespace {

  using json::childPath;
  using json::Value;

  struct Range {
    double lo;
    double hi;
  };

  constexpr Range kAny = { -1.0e30, 1.0e30 };

  // Bound on every number the pre-1.0.6 upgrader converts to int or float: keeps
  // upstream's float->int conversions defined (UB_REPORT F9).
  constexpr double kLegacyNumberBound = 1.0e7;

  // Estimated bytes per frame and channel that Sample::loadSample allocates
  // (play and loop copies at 2x upsampling plus the downsampled levels, about
  // 8 floats) plus the transient base64 / PCM / float decode buffers.
  constexpr std::uint64_t kSampleBytesPerFrame = 40;
  // FileSource: decoded PCM, float copy, cubic-interpolation buffer, transients.
  constexpr std::uint64_t kAudioFileBytesPerSample = 16;

  const char* const kComponentTypes[] = {
    "Wave Source", "Line Source", "Audio File Source", "Shepard Tone Source", "Phase Shift",
    "Wave Window", "Frequency Filter", "Slew Limiter", "Wave Folder", "Wave Warp"
  };

  const char* const kStructuralSettings[] = { "modulations", "sample", "wavetables", "lfos", "wave_tables" };

  const char* const kKnownTopLevel[] = {
    "synth_version", "settings", "preset_name", "author", "comments", "preset_style",
    "license", "macro1", "macro2", "macro3", "macro4"
  };

  bool isIntegral(const Value& v) {
    if (!v.isNumber())
      return false;
    if (v.numberKind() != json::NumberKind::Float)
      return true;
    double d = v.asDouble();
    return bits::isFinite(d) && std::floor(d) == d;
  }

  std::string describe(const Value& v) {
    switch (v.type()) {
      case json::Type::Null: return "null";
      case json::Type::Bool: return "a boolean";
      case json::Type::Number: return "a number";
      case json::Type::String: return "a string";
      case json::Type::Array: return "an array";
      case json::Type::Object: return "an object";
    }
    return "unknown";
  }

  std::string num(double d) { return json::formatDouble(d); }

  std::uint64_t saturatingAdd(std::uint64_t a, std::uint64_t b) {
    return a > std::numeric_limits<std::uint64_t>::max() - b ? std::numeric_limits<std::uint64_t>::max() : a + b;
  }

  std::uint64_t saturatingMul(std::uint64_t a, std::uint64_t b) {
    if (a != 0 && b > std::numeric_limits<std::uint64_t>::max() / a)
      return std::numeric_limits<std::uint64_t>::max();
    return a * b;
  }

  class Checker {
    public:
      Checker(ImportReport& report, const LoadLimits& limits, const char* stage, bool emitNonErrors)
          : report_(report), limits_(limits), stage_(stage), emit_non_errors_(emitNonErrors) { }

      void error(const std::string& code, const std::string& path, const std::string& message) {
        report_.add(Severity::Error, code, path, message, stage_);
        ++errors_;
      }

      void warning(const std::string& code, const std::string& path, const std::string& message) {
        if (emit_non_errors_)
          report_.add(Severity::Warning, code, path, message, stage_);
      }

      void info(const std::string& code, const std::string& path, const std::string& message) {
        if (emit_non_errors_)
          report_.add(Severity::Info, code, path, message, stage_);
      }

      size_t errors() const { return errors_; }
      const LoadLimits& limits() const { return limits_; }
      bool emitsNonErrors() const { return emit_non_errors_; }

      const Value* member(const Value& object, const char* key, const std::string& path,
                          const std::string& area, bool required) {
        const Value* v = object.find(key);
        if (v == nullptr && required)
          error(area + ".missing_field", childPath(path, key), std::string("required field \"") + key + "\" is missing");
        return v;
      }

      // A number that is finite and does not overflow when upstream stores it as float.
      bool number(const Value& v, const std::string& path, const std::string& area) {
        if (!v.isNumber()) {
          error(area + ".field_type", path, "expected a number, found " + describe(v));
          return false;
        }
        double d = v.asDouble();
        if (!bits::isFinite(d)) {
          error(area + ".non_finite", path, "number is NaN or infinite");
          return false;
        }
        if (!bits::fitsFloat(d)) {
          error(area + ".out_of_float_range", path, "number " + num(d) + " overflows a 32-bit float");
          return false;
        }
        return true;
      }

      bool floatField(const Value& object, const char* key, bool required, Range safe, Range typical,
                      const std::string& path, const std::string& area) {
        const Value* v = member(object, key, path, area, required);
        if (v == nullptr)
          return !required;
        std::string p = childPath(path, key);
        if (!number(*v, p, area))
          return false;
        double d = v->asDouble();
        if (d < safe.lo || d > safe.hi) {
          error(area + ".field_range", p, "value " + num(d) + " is outside the accepted range [" +
                num(safe.lo) + ", " + num(safe.hi) + "]");
          return false;
        }
        if (d < typical.lo || d > typical.hi)
          warning(area + ".outside_typical_range", p, "value " + num(d) + " is outside the editor's range [" +
                  num(typical.lo) + ", " + num(typical.hi) + "]; kept as is");
        return true;
      }

      bool intField(const Value& object, const char* key, bool required, std::int64_t lo, std::int64_t hi,
                    const std::string& path, const std::string& area) {
        const Value* v = member(object, key, path, area, required);
        if (v == nullptr)
          return !required;
        std::string p = childPath(path, key);
        if (!v->isNumber()) {
          error(area + ".field_type", p, "expected an integer, found " + describe(*v));
          return false;
        }
        if (!isIntegral(*v)) {
          error(area + ".not_integer", p, "expected an integer, found " + num(v->asDouble()));
          return false;
        }
        if (!v->isIntegerIn(lo, hi)) {
          error(area + ".field_range", p, "value " + num(v->asDouble()) + " is outside [" +
                std::to_string(lo) + ", " + std::to_string(hi) + "]");
          return false;
        }
        return true;
      }

      bool boolField(const Value& object, const char* key, bool required, const std::string& path,
                     const std::string& area) {
        const Value* v = member(object, key, path, area, required);
        if (v == nullptr)
          return !required;
        if (!v->isBool()) {
          // nlohmann's bool conversion throws for anything but a JSON boolean.
          error(area + ".field_type", childPath(path, key), "expected a boolean, found " + describe(*v));
          return false;
        }
        return true;
      }

      bool stringField(const Value& object, const char* key, bool required, const std::string& path,
                       const std::string& area) {
        const Value* v = member(object, key, path, area, required);
        if (v == nullptr)
          return !required;
        std::string p = childPath(path, key);
        if (!v->isString()) {
          error(area + ".field_type", p, "expected a string, found " + describe(*v));
          return false;
        }
        if (v->asString().size() > limits_.maxMetadataStringBytes) {
          error("metadata.too_long", p, "string of " + std::to_string(v->asString().size()) +
                " bytes exceeds the limit of " + std::to_string(limits_.maxMetadataStringBytes));
          return false;
        }
        return true;
      }

      // Strict base64 with an exact or maximum decoded size. Decodes into `out`.
      bool base64(const Value& v, const std::string& path, const std::string& area, size_t expected,
                  bool exact, std::vector<std::uint8_t>& out) {
        if (!v.isString()) {
          error(area + ".field_type", path, "expected a base64 string, found " + describe(v));
          return false;
        }
        size_t size = 0;
        if (!base64DecodedSize(v.asString(), size)) {
          error(area + ".base64_invalid", path, "malformed base64 (length or padding)");
          return false;
        }
        if (exact && size != expected) {
          error(area + ".decoded_length", path, "decodes to " + std::to_string(size) +
                " bytes; exactly " + std::to_string(expected) + " are required");
          return false;
        }
        if (!exact && size > expected) {
          error(area + ".decoded_length", path, "decodes to " + std::to_string(size) +
                " bytes; at most " + std::to_string(expected) + " are allowed");
          return false;
        }
        Base64Status status = decodeBase64Strict(v.asString(), out, expected);
        if (status != Base64Status::Ok) {
          error(area + ".base64_invalid", path, std::string("malformed base64: ") + base64StatusName(status));
          return false;
        }
        return true;
      }

      // Every 32-bit float in `bytes` (little-endian, as JUCE and Vital write them on
      // every supported platform) is finite and within `bound`.
      bool floats(const std::vector<std::uint8_t>& bytes, double bound, const std::string& path,
                  const std::string& area) {
        size_t count = bytes.size() / 4;
        for (size_t i = 0; i < count; ++i) {
          std::uint32_t u = static_cast<std::uint32_t>(bytes[4 * i]) |
                            (static_cast<std::uint32_t>(bytes[4 * i + 1]) << 8) |
                            (static_cast<std::uint32_t>(bytes[4 * i + 2]) << 16) |
                            (static_cast<std::uint32_t>(bytes[4 * i + 3]) << 24);
          float f;
          std::memcpy(&f, &u, sizeof(f));
          if (!bits::isFinite(f)) {
            error(area + ".embedded_non_finite", path, "embedded float #" + std::to_string(i) +
                  " is NaN or infinite");
            return false;
          }
          if (!bits::isFiniteWithin(static_cast<double>(f), bound)) {
            error(area + ".embedded_out_of_range", path, "embedded float #" + std::to_string(i) +
                  " (" + num(f) + ") exceeds the accepted magnitude " + num(bound));
            return false;
          }
        }
        return true;
      }

      // LineGenerator (LFO shapes, modulation line mappings, line wavetables).
      // Upstream reads points[2i], points[2i+1] and powers[i] for i < min(100,
      // powers.size()) without bounds checks, so the sizes must match exactly.
      bool line(const Value& v, const std::string& path) {
        size_t before = errors_;
        if (!v.isObject()) {
          error("line.not_object", path, "expected a line shape object, found " + describe(v));
          return false;
        }
        const Value* num_points = member(v, "num_points", path, "line", true);
        const Value* points = member(v, "points", path, "line", true);
        const Value* powers = member(v, "powers", path, "line", true);
        stringField(v, "name", false, path, "line");
        boolField(v, "smooth", false, path, "line");
        if (num_points == nullptr || points == nullptr || powers == nullptr)
          return false;

        int max_points = catalog::maxLinePoints();
        if (!num_points->isNumber() || !num_points->isIntegerIn(1, max_points)) {
          error("line.num_points_range", childPath(path, "num_points"),
                "num_points must be an integer in [1, " + std::to_string(max_points) + "]");
          return false;
        }
        size_t n = static_cast<size_t>(num_points->asDouble());
        if (!points->isArray()) {
          error("line.points_not_array", childPath(path, "points"), "points must be an array");
          return false;
        }
        if (!powers->isArray()) {
          error("line.powers_not_array", childPath(path, "powers"), "powers must be an array");
          return false;
        }
        if (points->size() != 2 * n) {
          error("line.points_length", childPath(path, "points"), "points has " + std::to_string(points->size()) +
                " numbers; num_points " + std::to_string(n) + " requires exactly " + std::to_string(2 * n));
          return false;
        }
        if (powers->size() != n) {
          error("line.powers_length", childPath(path, "powers"), "powers has " + std::to_string(powers->size()) +
                " numbers; num_points " + std::to_string(n) + " requires exactly " + std::to_string(n));
          return false;
        }

        double last_x = 0.0;
        for (size_t i = 0; i < n; ++i) {
          const Value& x = points->items()[2 * i];
          const Value& y = points->items()[2 * i + 1];
          std::string xp = childPath(childPath(path, "points"), 2 * i);
          std::string yp = childPath(childPath(path, "points"), 2 * i + 1);
          if (!number(x, xp, "line") || !number(y, yp, "line"))
            return false;
          double xd = x.asDouble();
          double yd = y.asDouble();
          if (xd < 0.0 || xd > 1.0) {
            error("line.x_range", xp, "point x " + num(xd) + " is outside [0, 1]");
            return false;
          }
          if (i > 0 && xd < last_x) {
            error("line.x_order", xp, "point x values must not decrease (" + num(xd) + " after " + num(last_x) + ")");
            return false;
          }
          last_x = xd;
          // Rendered shapes are used as modulation values; bound them so that
          // downstream scaling stays finite.
          if (yd < -16.0 || yd > 16.0) {
            error("line.y_range", yp, "point y " + num(yd) + " is outside the accepted range [-16, 16]");
            return false;
          }
          if (yd < 0.0 || yd > 1.0)
            warning("line.y_outside_typical_range", yp, "point y " + num(yd) + " is outside the editor's range [0, 1]");
        }
        for (size_t i = 0; i < n; ++i) {
          const Value& power = powers->items()[i];
          std::string pp = childPath(childPath(path, "powers"), i);
          if (!number(power, pp, "line"))
            return false;
          double d = power.asDouble();
          // powerScale computes exp(power); |power| <= 50 keeps exp() far from float overflow.
          if (d < -50.0 || d > 50.0) {
            error("line.power_range", pp, "power " + num(d) + " is outside the accepted range [-50, 50]");
            return false;
          }
          if (d < -20.0 || d > 20.0)
            warning("line.power_outside_typical_range", pp, "power " + num(d) + " is outside the editor's range [-20, 20]");
        }
        return errors_ == before;
      }

    private:
      ImportReport& report_;
      const LoadLimits& limits_;
      const char* stage_;
      bool emit_non_errors_;
      size_t errors_ = 0;
  };

  bool isStructuralSetting(const std::string& name) {
    for (const char* s : kStructuralSettings) {
      if (name == s)
        return true;
    }
    return false;
  }

  bool isComponentType(const std::string& type) {
    for (const char* t : kComponentTypes) {
      if (type == t)
        return true;
    }
    return false;
  }

  bool versionBefore(const Version& v, int major, int minor, int patch) {
    Version other;
    other.major = major;
    other.minor = minor;
    other.patch = patch;
    return compareVersions(v, other) < 0;
  }

  // ------------------------------------------------------------------ settings

  void checkControls(Checker& c, const Value& settings, const ValidationOptions& options, bool legacy) {
    const std::string base = "/settings";
    for (const Value::Member& m : settings.members()) {
      const std::string& name = m.first;
      const Value& v = m.second;
      if (isStructuralSetting(name))
        continue;
      std::string path = childPath(base, name);
      bool known = catalog::findControl(name) != nullptr || catalog::isParameter(name);

      if (known) {
        if (!v.isNumber()) {
          c.error("control.not_number", path, "control value must be a number, found " + describe(v));
          continue;
        }
        if (!c.number(v, path, "control"))
          continue;
        if (legacy && !bits::isFiniteWithin(v.asDouble(), kLegacyNumberBound))
          c.error("upgrade.implausible_value", path, "value " + num(v.asDouble()) +
                  " exceeds the bound " + num(kLegacyNumberBound) + " accepted for pre-1.0.6 presets");
        continue;
      }

      if (legacy) {
        // The upgrader reads old keys (sub_octave, osc_1_filter_routing, ...) as numbers.
        if (v.isNumber() && c.number(v, path, "control") &&
            !bits::isFiniteWithin(v.asDouble(), kLegacyNumberBound))
          c.error("upgrade.implausible_value", path, "value " + num(v.asDouble()) +
                  " exceeds the bound " + num(kLegacyNumberBound) + " accepted for pre-1.0.6 presets");
        continue;
      }

      if (options.phase == ValidationPhase::Upgraded) {
        if (options.extraKnownSettings && options.extraKnownSettings->count(name))
          continue;
        if (v.isNumber() && !bits::isFinite(v.asDouble()))
          c.error("control.non_finite", path, "number is NaN or infinite");
        else
          c.info("settings.unknown_key", path, "unknown setting; kept in the document, not used by the engine");
      }
    }

    if (legacy) {
      // decodeFloatToOrder (upgrade step 0.3.4) indexes an array with code % n:
      // a negative code would index before the array.
      const Value* order = settings.find("effect_chain_order");
      if (order && order->isNumber() && versionBefore(options.version, 0, 3, 4) &&
          (order->asDouble() < 0.0 || order->asDouble() > 2147483647.0))
        c.error("upgrade.effect_chain_order_range", childPath(base, "effect_chain_order"),
                "effect_chain_order must be in [0, 2^31) for presets older than 0.3.4");
    }

    if (options.phase == ValidationPhase::Upgraded) {
      std::vector<std::string> missing;
      for (const catalog::ControlSpec& spec : catalog::controls()) {
        if (!settings.has(spec.name))
          missing.push_back(spec.name);
      }
      if (!missing.empty()) {
        std::string list;
        for (size_t i = 0; i < missing.size() && i < 12; ++i)
          list += (i ? ", " : "") + missing[i];
        if (missing.size() > 12)
          list += ", ...";
        c.info("controls.defaulted", base, std::to_string(missing.size()) +
               " engine control(s) are absent and take their default value, as upstream does: " + list);
      }
    }
  }

  void checkModulations(Checker& c, const Value& settings, const ValidationOptions& options) {
    const Value* modulations = settings.find("modulations");
    if (modulations == nullptr || modulations->isNull())
      return;
    const std::string path = "/settings/modulations";
    if (!modulations->isArray()) {
      c.error("modulations.not_array", path, "modulations must be an array, found " + describe(*modulations));
      return;
    }
    int max = catalog::maxModulations();
    if (modulations->size() > static_cast<size_t>(max)) {
      // loadModulations indexes the 64-entry bank with atIndex(index) unchecked.
      c.error("modulations.too_many", path, std::to_string(modulations->size()) +
              " modulations; the engine has " + std::to_string(max) + " slots");
      return;
    }
    for (size_t i = 0; i < modulations->size(); ++i) {
      const Value& m = modulations->items()[i];
      std::string p = childPath(path, i);
      if (!m.isObject()) {
        c.error("modulation.not_object", p, "modulation must be an object, found " + describe(m));
        continue;
      }
      // Upstream reads both with const operator[], which is undefined for a missing key.
      bool has_source = c.stringField(m, "source", true, p, "modulation");
      bool has_destination = c.stringField(m, "destination", true, p, "modulation");
      if (const Value* mapping = m.find("line_mapping"))
        c.line(*mapping, childPath(p, "line_mapping"));

      if (options.phase != ValidationPhase::Upgraded || !has_source || !has_destination)
        continue;
      const std::string& source = m.find("source")->asString();
      const std::string& destination = m.find("destination")->asString();
      if (!source.empty() && !catalog::isModulationSource(source))
        c.warning("modulation.unknown_source", childPath(p, "source"),
                  "source \"" + source + "\" does not exist in the 1.0.6 engine; this modulation is skipped (as upstream does)");
      if (!destination.empty() && !catalog::isModulationDestination(destination))
        c.warning("modulation.unknown_destination", childPath(p, "destination"),
                  "destination \"" + destination + "\" does not exist in the 1.0.6 engine; this modulation is skipped (as upstream does)");
      if (source.empty() != destination.empty())
        c.info("modulation.half_empty", p, "only one end of this modulation is set; it is skipped (as upstream does)");
    }
  }

  void checkLfos(Checker& c, const Value& settings) {
    const Value* lfos = settings.find("lfos");
    if (lfos == nullptr || lfos->isNull())
      return;
    const std::string path = "/settings/lfos";
    if (!lfos->isArray()) {
      c.error("lfos.not_array", path, "lfos must be an array, found " + describe(*lfos));
      return;
    }
    int max = catalog::numLfos();
    if (lfos->size() > static_cast<size_t>(max)) {
      // loadLfos calls getLfoSource(i) for every entry; index 8 is past the array.
      c.error("lfos.too_many", path, std::to_string(lfos->size()) + " LFO shapes; the engine has " + std::to_string(max));
      return;
    }
    for (size_t i = 0; i < lfos->size(); ++i)
      c.line(lfos->items()[i], childPath(path, i));
  }

  void checkSample(Checker& c, const Value& settings, const ValidationOptions& options, bool legacy) {
    const Value* sample = settings.find("sample");
    const std::string path = "/settings/sample";
    if (sample == nullptr || sample->isNull()) {
      if (options.phase == ValidationPhase::Upgraded)
        c.warning("sample.missing", path, "no sample in the preset; the engine keeps its default sample "
                  "(upstream would throw a JSON type error here)");
      return;
    }
    if (!sample->isObject()) {
      c.error("sample.not_object", path, "sample must be an object, found " + describe(*sample));
      return;
    }
    const LoadLimits& limits = c.limits();
    c.stringField(*sample, "name", false, path, "sample");
    bool length_ok = c.intField(*sample, "length", true, 1, limits.maxSampleFrames, path, "sample");
    c.intField(*sample, "sample_rate", true, limits.minSampleRate, limits.maxSampleRate, path, "sample");
    const Value* samples = c.member(*sample, "samples", path, "sample", true);
    const Value* stereo = sample->find("samples_stereo");
    if (!length_ok)
      return;

    size_t length = static_cast<size_t>(sample->find("length")->asDouble());
    // Pinned upstream Sample::loadSample(mono) limits the loaded frame count;
    // report the correction while retaining the complete original document.
    constexpr size_t kEngineMonoSampleLimit = 1764000;
    if (!stereo && length > kEngineMonoSampleLimit)
      c.warning("sample.mono_truncated", childPath(path, "length"),
                "the mono sample has " + std::to_string(length) +
                " frames; the 1.0.6 engine loads only the first " +
                std::to_string(kEngineMonoSampleLimit) + "; the original document is retained");
    // Before 0.3.7 the sample was stored as 32-bit floats; upgrade step 0.3.7 converts
    // it to 16-bit PCM (convertBufferToPcm).
    bool float_format = legacy && versionBefore(options.version, 0, 3, 7);
    size_t bytes_per_frame = float_format ? 4 : 2;
    std::vector<std::uint8_t> decoded;
    if (samples && c.base64(*samples, childPath(path, "samples"), "sample", length * bytes_per_frame, true, decoded) &&
        float_format)
      c.floats(decoded, 1.0e6, childPath(path, "samples"), "sample");
    if (stereo && c.base64(*stereo, childPath(path, "samples_stereo"), "sample", length * bytes_per_frame, true, decoded) &&
        float_format)
      c.floats(decoded, 1.0e6, childPath(path, "samples_stereo"), "sample");
  }

  // ---------------------------------------------------------------- wavetables

  void checkFileSource(Checker& c, const Value& component, const std::string& path) {
    const size_t before = c.errors();
    const LoadLimits& limits = c.limits();
    const std::string a = "wavetable";
    c.boolField(component, "normalize_gain", true, path, a);
    c.boolField(component, "normalize_mult", false, path, a);
    // window_size divides start_position (getNormalizationScale) and sets the read span.
    bool window_ok = c.floatField(component, "window_size", true, { 1.0e-3, 1.0e6 }, { 1.0, 9999.9 }, path, a);
    c.intField(component, "fade_style", false, 0, 3, path, a);   // FileSource::kNumFadeStyles = 4
    c.intField(component, "phase_style", false, 0, 2, path, a);  // FileSource::kNumPhaseStyles = 3
    c.intField(component, "random_seed", false, std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), path, a);
    c.intField(component, "audio_sample_rate", false, limits.minSampleRate, limits.maxSampleRate, path, a);

    const Value* audio = c.member(component, "audio_file", path, a, true);
    size_t audio_samples = 0;
    if (audio) {
      std::vector<std::uint8_t> decoded;
      std::string ap = childPath(path, "audio_file");
      size_t max_bytes = static_cast<size_t>(limits.maxAudioFileSamples) * 2;
      if (c.base64(*audio, ap, a, max_bytes, false, decoded)) {
        if (decoded.size() % 2 != 0)
          c.error("wavetable.audio_file_odd_length", ap, "16-bit PCM data must have an even number of bytes");
        audio_samples = decoded.size() / 2;
        const Value* normalize = component.find("normalize_gain");
        // getNormalizationScale reads buffer[size - 1] whenever data is present.
        if (audio_samples == 0 && normalize && normalize->isBool() && normalize->asBool())
          c.error("wavetable.audio_file_empty", ap, "normalize_gain is on but the audio file is empty");
        else if (audio_samples == 0)
          c.warning("wavetable.audio_file_empty", ap, "the audio file is empty; the component renders silence");
      }
    }

    const Value* keyframes = component.find("keyframes");
    if (keyframes == nullptr || !keyframes->isArray())
      return;
    double component_window = window_ok ? component.find("window_size")->asDouble() : 0.0;
    for (size_t k = 0; k < keyframes->size(); ++k) {
      const Value& keyframe = keyframes->items()[k];
      if (!keyframe.isObject())
        continue;  // reported by the generic keyframe check
      std::string kp = childPath(childPath(path, "keyframes"), k);
      // start_position >= 0: renderWaveBlend computes start_index % 2048 and writes
      // time_domain[start_index + i]; a negative index would write before the array.
      bool start_ok = c.floatField(keyframe, "start_position", true, { 0.0, 1.0e8 }, kAny, kp, a);
      c.floatField(keyframe, "window_fade", true, { 0.0, 1.0 }, { 0.0, 1.0 }, kp, a);
      const Value* fade = keyframe.find("window_fade");
      const Value* style = component.find("fade_style");
      if ((!style || (style->isNumber() && style->asDouble() == 0)) && fade && fade->isNumber() &&
          fade->asDouble() >= 1.0 / 2048 && fade->asDouble() < 2.0 / 2048)
        c.error("wavetable.fade_singularity", childPath(kp, "window_fade"),
                "this fade produces one sample and divides by zero in upstream rendering");
      bool kwindow_ok = c.floatField(keyframe, "window_size", true, { 1.0e-3, 1.0e6 }, { 1.0, 9999.9 }, kp, a);
      if (!start_ok)
        continue;
      double start = keyframe.find("start_position")->asDouble();
      // int start_index = start / (window / 2048) + window / 2 + 1024 must fit an int.
      double windows[2] = { component_window, kwindow_ok ? keyframe.find("window_size")->asDouble() : 0.0 };
      for (double window : windows) {
        if (window <= 0.0)
          continue;
        double index = start * 2048.0 / window + window / 2.0 + 1024.0 + 2048.0;
        if (index >= 2147483647.0) {
          c.error("wavetable.file_source_index_overflow", childPath(kp, "start_position"),
                  "start_position " + num(start) + " with window_size " + num(window) +
                  " overflows upstream's integer sample index");
          break;
        }
      }
    }
    // Check interpolated fades at every rendered integer frame as well.
    if (c.errors() == before && keyframes->size() > 1) {
      const Value* style = component.find("fade_style");
      const Value* interpolation = component.find("interpolation_style");
      if ((!style || style->asDouble() == 0) && (!interpolation || interpolation->asDouble() == 1)) {
        std::vector<const Value*> ordered;
        for (const auto& k : keyframes->items()) {
          const Value* position = k.find("position");
          if (!position || !position->isIntegerIn(0, 256)) return;
          ordered.push_back(&k);
        }
        std::sort(ordered.begin(), ordered.end(), [](auto a, auto b) {
          return a->find("position")->asDouble() < b->find("position")->asDouble();
        });
        for (size_t i = 1; i < ordered.size(); ++i) {
          int from = static_cast<int>(ordered[i - 1]->find("position")->asDouble());
          int to = static_cast<int>(ordered[i]->find("position")->asDouble());
          float a = static_cast<float>(ordered[i - 1]->find("window_fade")->asDouble());
          float b = static_cast<float>(ordered[i]->find("window_fade")->asDouble());
          for (int frame = from + 1; frame < to; ++frame) {
            float t = (frame - from) / static_cast<float>(to - from);
            float samples = (a + t * (b - a)) * 2048;
            // Cover fused/unfused rounding at the integer boundary.
            if (samples > 0.9999f && samples < 2.0001f) {
              c.error("wavetable.fade_singularity", childPath(path, "keyframes"),
                      "interpolated fade can divide by zero at frame " + std::to_string(frame));
              return;
            }
          }
        }
      }
    }
  }

  void checkComponent(Checker& c, const Value& component, const std::string& path, const Version& wavetable_version) {
    const LoadLimits& limits = c.limits();
    const std::string a = "wavetable";
    if (!component.isObject()) {
      c.error("wavetable.component_not_object", path, "component must be an object, found " + describe(component));
      return;
    }
    const Value* type = c.member(component, "type", path, a, true);
    if (type == nullptr)
      return;
    if (!type->isString()) {
      c.error("wavetable.field_type", childPath(path, "type"), "component type must be a string");
      return;
    }
    const std::string& t = type->asString();
    if (!isComponentType(t)) {
      // WavetableComponentFactory::createComponent returns nullptr for unknown names,
      // which upstream then dereferences.
      c.error("wavetable.unknown_component_type", childPath(path, "type"), "unknown wavetable component type \"" + t + "\"");
      return;
    }
    c.intField(component, "interpolation_style", false, 0, 2, path, a);
    const Value* interpolation = component.find("interpolation_style");
    if (interpolation && interpolation->isNumber() && interpolation->asDouble() == 2 &&
        t != "Wave Source" && t != "Shepard Tone Source")
      c.warning("wavetable.cubic_modifier_stub", childPath(path, "interpolation_style"),
                "upstream does not implement cubic interpolation for this component; its stored values are kept");

    // Keyframes (common part).
    const Value* keyframes = component.find("keyframes");
    std::string kpath = childPath(path, "keyframes");
    if (keyframes && !keyframes->isNull()) {
      if (!keyframes->isArray()) {
        c.error("wavetable.keyframes_not_array", kpath, "keyframes must be an array");
        keyframes = nullptr;
      }
      else if (keyframes->size() > static_cast<size_t>(limits.maxKeyframesPerComponent)) {
        c.error("wavetable.too_many_keyframes", kpath, std::to_string(keyframes->size()) + " keyframes; at most " +
                std::to_string(limits.maxKeyframesPerComponent) + " are accepted");
        keyframes = nullptr;
      }
    }
    else
      keyframes = nullptr;

    std::set<std::int64_t> positions;
    int max_position = catalog::numWaveFrames() - 1;
    if (keyframes) {
      for (size_t k = 0; k < keyframes->size(); ++k) {
        const Value& keyframe = keyframes->items()[k];
        std::string kp = childPath(kpath, k);
        if (!keyframe.isObject()) {
          c.error("wavetable.keyframe_not_object", kp, "keyframe must be an object");
          continue;
        }
        const Value* position = c.member(keyframe, "position", kp, a, true);
        if (position == nullptr)
          continue;
        if (!position->isNumber() || !isIntegral(*position) || !position->isIntegerIn(0, max_position)) {
          c.error("wavetable.keyframe_position_range", childPath(kp, "position"),
                  "keyframe position must be an integer in [0, " + std::to_string(max_position) + "]");
          continue;
        }
        std::int64_t pos = static_cast<std::int64_t>(position->asDouble());
        if (!positions.insert(pos).second)
          // Equal positions make the interpolation weight 0/0.
          c.error("wavetable.keyframe_position_duplicate", childPath(kp, "position"),
                  "two keyframes share position " + std::to_string(pos));
      }
    }

    auto eachKeyframe = [&](auto&& check) {
      if (!keyframes)
        return;
      for (size_t k = 0; k < keyframes->size(); ++k) {
        const Value& keyframe = keyframes->items()[k];
        if (keyframe.isObject())
          check(keyframe, childPath(kpath, k));
      }
    };

    if (t == "Wave Source" || t == "Shepard Tone Source") {
      c.intField(component, "interpolation", true, 0, 1, path, a);
      size_t expected = static_cast<size_t>(catalog::waveformSize()) * sizeof(float);
      eachKeyframe([&](const Value& keyframe, const std::string& kp) {
        const Value* data = c.member(keyframe, "wave_data", kp, a, true);
        if (data == nullptr)
          return;
        std::vector<std::uint8_t> decoded;
        // memcpy of 2048 floats from the decoded buffer: shorter data is an overread.
        if (c.base64(*data, childPath(kp, "wave_data"), "wavetable.wave_data", expected, true, decoded))
          c.floats(decoded, 1.0e6, childPath(kp, "wave_data"), "wavetable.wave_data");
      });
    }
    else if (t == "Line Source") {
      if (versionBefore(wavetable_version, 0, 7, 7)) {
        c.error("wavetable.legacy_line_source_unsupported", path,
                "Line Source in a wavetable older than 0.7.7 uses a format this loader does not convert (unsupported)");
        return;
      }
      c.intField(component, "num_points", true, 1, catalog::maxLinePoints(), path, a);
      eachKeyframe([&](const Value& keyframe, const std::string& kp) {
        c.floatField(keyframe, "pull_power", false, { -50.0, 50.0 }, { 0.0, 5.0 }, kp, a);
      if (const Value* line = keyframe.find("line")) {
          c.line(*line, childPath(kp, "line"));
          const Value* n = line->find("num_points");
          const Value* expected = component.find("num_points");
          if (n && expected && n->isNumber() && expected->isNumber() && n->asDouble() != expected->asDouble())
            c.error("wavetable.line_point_count_mismatch", childPath(childPath(kp, "line"), "num_points"),
                    "all line keyframes must have the component's point count");
        }
      });
    }
    else if (t == "Audio File Source")
      checkFileSource(c, component, path);
    else if (t == "Phase Shift") {
      c.intField(component, "style", true, 0, 4, path, a);  // PhaseModifier::kNumPhaseStyles = 5
      eachKeyframe([&](const Value& keyframe, const std::string& kp) {
        c.floatField(keyframe, "phase", true, { -1.0e4, 1.0e4 }, kAny, kp, a);
        // Repeated extrapolating phase mixes can overflow before the engine's
        // wavetable output check, so constrain this gain to the editor range.
        c.floatField(keyframe, "mix", true, { 0.0, 1.0 }, { 0.0, 1.0 }, kp, a);
      });
    }
    else if (t == "Wave Window") {
      c.intField(component, "window_shape", true, 0, 4, path, a);  // kNumWindowShapes = 5
      eachKeyframe([&](const Value& keyframe, const std::string& kp) {
        c.floatField(keyframe, "left_position", true, { -1.0e3, 1.0e3 }, { 0.0, 1.0 }, kp, a);
        c.floatField(keyframe, "right_position", true, { -1.0e3, 1.0e3 }, { 0.0, 1.0 }, kp, a);
      });
    }
    else if (t == "Frequency Filter") {
      c.intField(component, "style", true, 0, 3, path, a);  // kNumFilterStyles = 4
      c.boolField(component, "normalize", true, path, a);
      eachKeyframe([&](const Value& keyframe, const std::string& kp) {
        // pow(2, cutoff) must stay finite in float.
        c.floatField(keyframe, "cutoff", true, { -100.0, 100.0 }, { 0.0, 10.0 }, kp, a);
        // Shape controls an exponential internally; extrapolation can overflow.
        c.floatField(keyframe, "shape", true, { 0.0, 1.0 }, { 0.0, 1.0 }, kp, a);
      });
    }
    else if (t == "Slew Limiter") {
      eachKeyframe([&](const Value& keyframe, const std::string& kp) {
        c.floatField(keyframe, "up_run_rise", true, { -1.0e3, 1.0e3 }, { 0.0, 1.0 }, kp, a);
        c.floatField(keyframe, "down_run_rise", true, { -1.0e3, 1.0e3 }, { 0.0, 1.0 }, kp, a);
      });
    }
    else if (t == "Wave Folder") {
      eachKeyframe([&](const Value& keyframe, const std::string& kp) {
        c.floatField(keyframe, "fold_boost", true, { -1.0e4, 1.0e4 }, { 1.0, 32.0 }, kp, a);
      });
    }
    else if (t == "Wave Warp") {
      c.boolField(component, "horizontal_asymmetric", true, path, a);
      c.boolField(component, "vertical_asymmetric", true, path, a);
      eachKeyframe([&](const Value& keyframe, const std::string& kp) {
        // highResPowerScale computes exp(power).
        c.floatField(keyframe, "horizontal_power", true, { -50.0, 50.0 }, { -20.0, 20.0 }, kp, a);
        c.floatField(keyframe, "vertical_power", true, { -50.0, 50.0 }, { -20.0, 20.0 }, kp, a);
      });
    }
  }

  void checkWavetable(Checker& c, const Value& wavetable, const std::string& path) {
    const LoadLimits& limits = c.limits();
    const std::string a = "wavetable";
    if (!wavetable.isObject()) {
      c.error("wavetable.not_object", path, "wavetable must be an object, found " + describe(wavetable));
      return;
    }
    // Upstream first tries LineGenerator::isValidJson (num_points, points and powers
    // present, points and powers arrays) and then renders the line as a wavetable.
    const Value* points = wavetable.find("points");
    const Value* powers = wavetable.find("powers");
    if (wavetable.has("num_points") && points && powers && points->isArray() && powers->isArray()) {
      c.line(wavetable, path);
      return;
    }

    const Value* version = c.member(wavetable, "version", path, a, true);
    Version wavetable_version;
    if (version == nullptr)
      return;
    if (!version->isString() || !parseVersion(version->asString(), wavetable_version)) {
      c.error("wavetable.version_malformed", childPath(path, "version"), "wavetable version must be a string MAJOR.MINOR.PATCH");
      return;
    }
    if (versionBefore(wavetable_version, 0, 3, 9)) {
      // updateJson's pre-0.3.3 branch indexes a 9-entry table with an unchecked int
      // from the file, and the 0.3.7/0.3.9 branches re-encode buffers. Not converted.
      c.error("wavetable.legacy_format_unsupported", childPath(path, "version"),
              "wavetable format " + version->asString() + " (older than 0.3.9) is not supported by this loader");
      return;
    }
    if (wavetable_version.major >= 2) {
      c.error("wavetable.unsupported_future_version", childPath(path, "version"),
              "wavetable format 2.0 or later is not supported");
      return;
    }
    c.stringField(wavetable, "name", false, path, a);
    c.stringField(wavetable, "author", false, path, a);
    c.boolField(wavetable, "remove_all_dc", false, path, a);
    c.boolField(wavetable, "full_normalize", false, path, a);

    const Value* groups = c.member(wavetable, "groups", path, a, true);
    if (groups == nullptr)
      return;
    std::string gpath = childPath(path, "groups");
    if (!groups->isArray()) {
      c.error("wavetable.groups_not_array", gpath, "groups must be an array");
      return;
    }
    if (groups->size() > static_cast<size_t>(limits.maxGroupsPerWavetable)) {
      c.error("wavetable.too_many_groups", gpath, std::to_string(groups->size()) + " groups; at most " +
              std::to_string(limits.maxGroupsPerWavetable) + " are accepted");
      return;
    }
    for (size_t g = 0; g < groups->size(); ++g) {
      const Value& group = groups->items()[g];
      std::string gp = childPath(gpath, g);
      if (!group.isObject()) {
        c.error("wavetable.group_not_object", gp, "group must be an object");
        continue;
      }
      const Value* components = group.find("components");
      if (components == nullptr || components->isNull())
        continue;
      std::string cpath = childPath(gp, "components");
      if (!components->isArray()) {
        c.error("wavetable.components_not_array", cpath, "components must be an array");
        continue;
      }
      if (components->size() > static_cast<size_t>(limits.maxComponentsPerGroup)) {
        c.error("wavetable.too_many_components", cpath, std::to_string(components->size()) + " components; at most " +
                std::to_string(limits.maxComponentsPerGroup) + " are accepted");
        continue;
      }
      for (size_t i = 0; i < components->size(); ++i)
        checkComponent(c, components->items()[i], childPath(cpath, i), wavetable_version);
    }
  }

  void checkWavetables(Checker& c, const Value& settings, const char* key) {
    const Value* wavetables = settings.find(key);
    if (wavetables == nullptr || wavetables->isNull())
      return;
    std::string path = childPath("/settings", key);
    if (!wavetables->isArray()) {
      c.error("wavetables.not_array", path, "wavetables must be an array, found " + describe(*wavetables));
      return;
    }
    int max = catalog::numOscillators();
    if (wavetables->size() > static_cast<size_t>(max)) {
      // loadWavetables calls getWavetableCreator(i) for every entry; index 3 is past the array.
      c.error("wavetables.too_many", path, std::to_string(wavetables->size()) + " wavetables; the engine has " +
              std::to_string(max) + " oscillators");
      return;
    }
    for (size_t i = 0; i < wavetables->size(); ++i)
      checkWavetable(c, wavetables->items()[i], childPath(path, i));
  }

  // ------------------------------------------------------------------ memory

  std::uint64_t base64Bytes(const Value* v) {
    size_t size = 0;
    if (v && v->isString() && base64DecodedSize(v->asString(), size))
      return size;
    return 0;
  }

} // namespace

  size_t estimateMemory(const json::Value& root, ValidationPhase phase, const Version& version) {
    std::uint64_t total = 0;
    const Value* settings = root.find("settings");
    if (settings == nullptr || !settings->isObject())
      return 0;

    const Value* sample = settings->find("sample");
    if (sample && sample->isObject()) {
      const Value* length = sample->find("length");
      if (length && length->isIntegerIn(0, std::numeric_limits<std::int32_t>::max())) {
        std::uint64_t frames = static_cast<std::uint64_t>(length->asDouble());
        std::uint64_t channels = sample->has("samples_stereo") ? 2 : 1;
        total = saturatingAdd(total, saturatingMul(saturatingMul(frames, channels), kSampleBytesPerFrame));
        if (phase == ValidationPhase::Original && versionBefore(version, 0, 3, 7))
          total = saturatingAdd(total, saturatingMul(saturatingMul(frames, channels), 8));  // float -> PCM conversion
      }
    }

    const char* keys[] = { "wavetables", "wave_tables" };
    for (const char* key : keys) {
      const Value* wavetables = settings->find(key);
      if (wavetables == nullptr || !wavetables->isArray())
        continue;
      for (const Value& wavetable : wavetables->items()) {
        const Value* groups = wavetable.isObject() ? wavetable.find("groups") : nullptr;
        if (groups == nullptr || !groups->isArray())
          continue;
        for (const Value& group : groups->items()) {
          const Value* components = group.isObject() ? group.find("components") : nullptr;
          if (components == nullptr || !components->isArray())
            continue;
          for (const Value& component : components->items()) {
            if (!component.isObject())
              continue;
            std::uint64_t samples = base64Bytes(component.find("audio_file")) / 2;
            total = saturatingAdd(total, saturatingMul(samples, kAudioFileBytesPerSample));
          }
        }
      }
    }
    return total > std::numeric_limits<size_t>::max() ? std::numeric_limits<size_t>::max() : static_cast<size_t>(total);
  }

  bool validateTopLevel(const json::Value& root, ImportReport& report, const LoadLimits& limits,
                        const char* stage, Version& version) {
    Checker c(report, limits, stage, true);
    if (!root.isObject()) {
      c.error("document.not_object", "", "the preset must be a JSON object, found " + describe(root));
      return false;
    }
    const Value* v = root.find("synth_version");
    if (v == nullptr) {
      c.error("version.missing", "/synth_version", "synth_version is missing");
    }
    else if (!v->isString()) {
      c.error("version.not_string", "/synth_version", "synth_version must be a string, found " + describe(*v));
    }
    else if (!parseVersion(v->asString(), version)) {
      c.error("version.malformed", "/synth_version",
              "synth_version \"" + v->asString().substr(0, 64) + "\" is not of the form MAJOR.MINOR.PATCH");
    }

    const Value* settings = root.find("settings");
    if (settings == nullptr)
      c.error("settings.missing", "/settings", "settings is missing");
    else if (!settings->isObject())
      c.error("settings.not_object", "/settings", "settings must be an object, found " + describe(*settings));

    const char* metadata[] = { "preset_name", "author", "comments", "preset_style", "license",
                               "macro1", "macro2", "macro3", "macro4" };
    for (const char* key : metadata)
      c.stringField(root, key, false, "", "metadata");
    return c.errors() == 0;
  }

  bool validateDocument(const json::Value& root, ImportReport& report, const LoadLimits& limits,
                        const ValidationOptions& options) {
    bool upgraded = options.phase == ValidationPhase::Upgraded;
    Checker c(report, limits, options.stage, upgraded);
    Version version;
    if (!validateTopLevel(root, report, limits, options.stage, version))
      return false;

    const Value& settings = *root.find("settings");
    // Documents older than the engine go through upstream's updateFromOldVersion
    // first; in that pass old keys are checked for what the upgrader does with them.
    bool legacy = !upgraded && compareVersions(options.version, kEngineVersion) < 0;
    if (!upgraded && settings.has("sub_octave"))
      legacy = true;

    if (upgraded) {
      for (const Value::Member& m : root.members()) {
        bool known = false;
        for (const char* k : kKnownTopLevel)
          known = known || m.first == k;
        if (!known)
          c.info("document.unknown_key", childPath("", m.first), "unknown top-level key; kept in the document");
      }
    }

    checkControls(c, settings, options, legacy);
    checkModulations(c, settings, options);
    checkLfos(c, settings);
    checkSample(c, settings, options, legacy);
    checkWavetables(c, settings, "wavetables");
    if (legacy)
      checkWavetables(c, settings, "wave_tables");  // renamed by upgrade step 0.2.1

    size_t memory = estimateMemory(root, options.phase, options.version);
    if (memory > limits.maxEstimatedMemoryBytes)
      c.error("resources.memory_budget", "/settings", "building this preset needs an estimated " +
              std::to_string(memory / (1024 * 1024)) + " MiB for samples and audio files; the limit is " +
              std::to_string(limits.maxEstimatedMemoryBytes / (1024 * 1024)) + " MiB");
    return c.errors() == 0;
  }

} // namespace vcompat
