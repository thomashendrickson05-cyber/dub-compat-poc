// SPDX-License-Identifier: AGPL-3.0-only
#include "export_merge.h"

#include <cmath>
#include <string>

#include "version.h"

namespace vcompat {

  namespace {
    using json::Value;

    struct Merger {
      ImportReport& report;
      size_t kept = 0;
      size_t droppedKeys = 0;
      size_t droppedEntries = 0;

      // Keys upstream's stateToJson writes only sometimes, at this path.
      static bool omittedOnPurpose(const std::string& path, const std::string& key) {
        static const std::string kModulations = "/settings/modulations/";
        if (key == "line_mapping" && path.compare(0, kModulations.size(), kModulations) == 0 &&
            path.find('/', kModulations.size()) == std::string::npos)
          return true;
        return key == "samples_stereo" && path == "/settings/sample";
      }

      Value merge(const Value& original, const Value& state, const std::string& path) {
        if (state.isObject()) {
          Value result = state;
          if (!original.isObject()) return result;
          for (const Value::Member& m : original.members()) {
            const std::string childPath = json::childPath(path, m.first);
            if (const Value* written = state.find(m.first)) {
              result.set(m.first, merge(m.second, *written, childPath));
            }
            else if (omittedOnPurpose(path, m.first)) {
              ++droppedKeys;
              report.add(Severity::Info, "export.dropped_omitted_key", childPath,
                         "the engine omits this key in its current state (as upstream's save does); not copied",
                         "export");
            }
            else {
              ++kept;
              result.set(m.first, m.second);
              report.add(Severity::Info, "export.kept_unknown_key", childPath,
                         "key not used by this engine; kept verbatim from the source document", "export");
            }
          }
          return result;
        }
        if (state.isArray()) {
          if (!original.isArray()) return state;
          Value result = Value::array();
          const auto& written = state.items();
          const auto& source = original.items();
          for (size_t i = 0; i < written.size(); ++i)
            result.push(i < source.size() ? merge(source[i], written[i], json::childPath(path, i)) : written[i]);
          if (source.size() > written.size()) {
            droppedEntries += source.size() - written.size();
            report.add(Severity::Info, "export.dropped_entries", path,
                       std::to_string(source.size() - written.size()) +
                           " source entries beyond the engine's " + std::to_string(written.size()) + " were not copied",
                       "export");
          }
          return result;
        }
        return state;
      }
    };
  } // namespace

  void pcm16FromFloats(const float* data, size_t count, std::vector<std::int16_t>& out, size_t& inexact) {
    constexpr float kScale = 32767.0f;
    out.resize(count);
    for (size_t i = 0; i < count; ++i) {
      const float f = data[i];
      double scaled = static_cast<double>(f) * static_cast<double>(kScale);
      if (!(scaled == scaled)) scaled = 0.0;  // NaN never reaches here (validated), but stay defined
      if (scaled > 32767.0) scaled = 32767.0;
      if (scaled < -32768.0) scaled = -32768.0;
      const long rounded = std::lround(scaled);
      const auto pcm = static_cast<std::int16_t>(rounded);
      out[i] = pcm;
      if (static_cast<float>(pcm) * (1.0f / kScale) != f) ++inexact;  // upstream's decode expression
    }
  }

  json::Value mergeIntoOriginal(const json::Value& original, const json::Value& state, ImportReport& report) {
    const Value* sourceVersion = original.isObject() ? original.find("synth_version") : nullptr;
    const std::string from = sourceVersion && sourceVersion->isString() ? sourceVersion->asString() : "";
    Merger merger{report};
    Value result = merger.merge(original, state, "");
    if (from != "1.0.6") {
      Version parsed, current;
      const bool newer = parseVersion(from, parsed) && parseVersion("1.0.6", current) &&
                         compareVersions(parsed, current) > 0;
      report.add(newer ? Severity::Warning : Severity::Info, "export.version_relabelled", "/synth_version",
                 "source synth_version \"" + from + "\" written as \"1.0.6\", the engine's format" +
                     (newer ? std::string("; keys of the newer version are kept verbatim but were not used by this "
                                          "engine, and how newer readers treat them in a 1.0.6 file is untested")
                            : std::string("; the engine upgraded it on load, as upstream does before saving")),
                 "export");
    }
    report.add(Severity::Info, "export.summary", "",
               std::to_string(merger.kept) + " unknown key(s) kept, " + std::to_string(merger.droppedKeys) +
                   " omitted key(s) dropped, " + std::to_string(merger.droppedEntries) + " extra entries dropped",
               "export");
    return result;
  }

} // namespace vcompat
