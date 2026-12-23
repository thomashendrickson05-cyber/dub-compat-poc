// SPDX-License-Identifier: AGPL-3.0-only
//
// P6 tests (no audio thread involved):
//   T-ROUNDTRIP  every valid fixture plus tests/fixtures/roundtrip/*: load -> export (A)
//                -> reload A -> export (B). A and B must be byte-identical canonical JSON;
//                the engine dumps of the original and of A must match; unknown keys are
//                preserved verbatim; keys upstream omits on purpose are not carried over.
//   seed control resetSeedCounterForTesting / BuildOptions::deterministicSeeds: the
//                counter is set before construction, every deterministic build consumes
//                the same number of seeds, and engine state that depends on seeds is equal.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "export_merge.h"
#include "json_value.h"
#include "../test_support.h"
#include "vcompat/preset.h"

using namespace vcompat;

namespace {

std::string gFixtures;

std::vector<std::uint8_t> readBytes(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

json::Value parse(const std::string& text) {
  json::Value v;
  json::ParseError error;
  if (!json::parse(text.data(), text.size(), v, error)) std::printf("FATAL: JSON parse failed\n");
  return v;
}

// Resolves an RFC 6901 style path made of keys and array indices (no escapes needed here).
const json::Value* at(const json::Value& root, const std::string& path) {
  const json::Value* v = &root;
  size_t p = 1;
  while (v && p <= path.size() && !path.empty()) {
    const size_t q = path.find('/', p);
    const std::string token = path.substr(p, q == std::string::npos ? std::string::npos : q - p);
    if (v->isObject()) v = v->find(token);
    else if (v->isArray()) {
      const size_t index = std::stoul(token);
      v = index < v->items().size() ? &v->items()[index] : nullptr;
    }
    else v = nullptr;
    if (q == std::string::npos) break;
    p = q + 1;
  }
  return v;
}

// Paths whose values differ between two dumps (for an exact, readable failure message).
void diffPaths(const json::Value& a, const json::Value& b, const std::string& path, std::vector<std::string>& out) {
  if (out.size() > 20) return;
  if (a.isObject() && b.isObject()) {
    for (const auto& m : a.members()) {
      const json::Value* other = b.find(m.first);
      if (!other) out.push_back(json::childPath(path, m.first) + " (missing in A)");
      else diffPaths(m.second, *other, json::childPath(path, m.first), out);
    }
    for (const auto& m : b.members())
      if (!a.find(m.first)) out.push_back(json::childPath(path, m.first) + " (only in A)");
    return;
  }
  if (a.isArray() && b.isArray() && a.items().size() == b.items().size()) {
    for (size_t i = 0; i < a.items().size(); ++i) diffPaths(a.items()[i], b.items()[i], json::childPath(path, i), out);
    return;
  }
  if (a != b) out.push_back(path.empty() ? "/" : path);
}

struct Loaded {
  std::unique_ptr<PresetDocument> doc;
  std::unique_ptr<BuiltEngine> engine;
  ImportReport report;
};

bool load(const std::string& bytes, Loaded& out, const BuildOptions& options = BuildOptions()) {
  out.doc = readPreset(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), out.report);
  if (!out.doc) return false;
  out.engine = buildEngine(*out.doc, out.report, options);
  return out.engine != nullptr;
}

int countCode(const ImportReport& r, const std::string& code) {
  int n = 0;
  for (const auto& i : r.issues) n += i.code == code;
  return n;
}

void roundTrip(const std::string& name, const json::Value* expectations) {
  const auto raw = readBytes(gFixtures + "/" + name);
  const std::string original(raw.begin(), raw.end());
  Loaded o;
  CHECK_MSG(load(original, o), name + ": original did not load/build");
  if (!o.engine) return;
  const std::string dumpO = dumpEngineState(*o.engine, true);

  ImportReport exportA;
  exportA.tier = o.report.tier;
  const std::string a = exportPreset(*o.engine, *o.doc, exportA);
  CHECK_MSG(!a.empty() && exportA.ok(), name + ": export A failed");
  if (a.empty()) return;
  CHECK_MSG(json::writeCanonical(parse(a)) == a, name + ": export A is not canonical JSON");

  Loaded reloaded;
  CHECK_MSG(load(a, reloaded), name + ": A did not load/build");
  if (!reloaded.engine) return;
  const std::string dumpA = dumpEngineState(*reloaded.engine, true);
  ImportReport exportB;
  const std::string b = exportPreset(*reloaded.engine, *reloaded.doc, exportB);
  CHECK_MSG(!b.empty() && exportB.ok(), name + ": export B failed");
  CHECK_MSG(a == b, name + ": A and B differ (" + std::to_string(a.size()) + " vs " + std::to_string(b.size()) + " bytes)");

  // Engine dumps: the dump's "metadata" is the loadable document's non-settings keys;
  // its synth_version is the only field the export relabels on purpose.
  json::Value jo = parse(dumpO), ja = parse(dumpA);
  std::vector<std::string> differences;
  diffPaths(jo, ja, "", differences);
  std::vector<std::string> unexpected;
  for (const auto& d : differences)
    if (d != "/metadata/synth_version") unexpected.push_back(d);
  std::string list;
  for (const auto& d : unexpected) list += " " + d;
  CHECK_MSG(unexpected.empty(), name + ": engine dumps of original and A differ at" + list);
  // Keep the parsed documents alive while pointers into them are used (ASan found the
  // earlier version reading a destroyed temporary here).
  const json::Value po = parse(original), pa = parse(a);
  const json::Value* fromVersion = po.find("synth_version");
  const bool relabelled = fromVersion && fromVersion->isString() && fromVersion->asString() != "1.0.6";
  CHECK_MSG(relabelled == (differences.size() != unexpected.size()),
            name + ": metadata.synth_version difference does not match the version relabelling");
  CHECK_MSG(relabelled == (countCode(exportA, "export.version_relabelled") == 1),
            name + ": version relabelling not reported exactly once");

  // A's document keeps every unknown key of the original, verbatim; B (from A) too.
  if (expectations) {
    if (const json::Value* paths = expectations->find("unknown_paths")) {
      for (const auto& p : paths->items()) {
        const json::Value* before = at(po, p.asString());
        const json::Value* after = at(pa, p.asString());
        CHECK_MSG(before != nullptr, name + ": fixture lacks " + p.asString());
        CHECK_MSG(after && before && *after == *before && json::writeCanonical(*after) == json::writeCanonical(*before),
                  name + ": unknown key not preserved verbatim: " + p.asString());
      }
      CHECK_MSG(countCode(exportA, "export.kept_unknown_key") == static_cast<int>(paths->items().size()),
                name + ": kept_unknown_key count " + std::to_string(countCode(exportA, "export.kept_unknown_key")) +
                    " != " + std::to_string(paths->items().size()));
    }
    // A linear line_mapping present in the source is rewritten from the engine's state
    // (upstream would omit it and lose its name); its value must be unchanged.
    if (const json::Value* paths = expectations->find("same_value_paths"))
      for (const auto& p : paths->items()) {
        const json::Value* before = at(po, p.asString());
        const json::Value* after = at(pa, p.asString());
        CHECK_MSG(before != nullptr, name + ": fixture lacks " + p.asString());
        CHECK_MSG(after && before && *after == *before, name + ": value changed: " + p.asString());
      }
  }
  std::printf("roundtrip %-34s A==B %s (%zu bytes), dumps %s%s, kept %d unknown key(s), tier %d\n",
              name.c_str(), a == b ? "yes" : "NO", a.size(), unexpected.empty() ? "equal" : "DIFFER",
              relabelled ? " (except metadata.synth_version, relabelled)" : "", countCode(exportA, "export.kept_unknown_key"),
              o.report.tier);
}

// Export of the default-derived init fixture reproduces it (export mirrors stateToJson
// and the fixtures were generated from defaultDocumentJson, its default-engine mirror).
void initIsAFixedPoint() {
  const auto raw = readBytes(gFixtures + "/init.vital");
  const std::string original(raw.begin(), raw.end());
  Loaded o;
  CHECK(load(original, o));
  if (!o.engine) return;
  ImportReport r;
  const std::string a = exportPreset(*o.engine, *o.doc, r);
  CHECK_MSG(a == json::writeCanonical(parse(original)), "export(init.vital) differs from init.vital");
  CHECK(countCode(r, "export.kept_unknown_key") == 0);
}

// The safe merge on its own, for the cases fresh engines never produce.
void mergeRules() {
  const json::Value original = parse(
      R"({"synth_version":"1.0.6","x":1,"settings":{"modulations":[{"source":"a","destination":"b",)"
      R"("line_mapping":{"num_points":2},"y":2},{"source":"","destination":""},{"source":"c","destination":"d"}],)"
      R"("sample":{"samples":"AA==","samples_stereo":"AA==","z":3},"lfos":"not an array"}})");
  const json::Value state = parse(
      R"({"synth_version":"1.0.6","settings":{"modulations":[{"source":"e","destination":"f"},)"
      R"({"source":"","destination":""}],"sample":{"samples":"AQ=="},"lfos":[{"num_points":2}]}})");
  ImportReport r;
  const json::Value merged = mergeIntoOriginal(original, state, r);
  CHECK(json::writeCanonical(merged) ==
        json::writeCanonical(parse(R"({"synth_version":"1.0.6","x":1,"settings":{"modulations":[{"source":"e",)"
                                   R"("destination":"f","y":2},{"source":"","destination":""}],)"
                                   R"("sample":{"samples":"AQ==","z":3},"lfos":[{"num_points":2}]}})")));
  CHECK(countCode(r, "export.kept_unknown_key") == 3);      // /x, modulation y, sample z
  CHECK(countCode(r, "export.dropped_omitted_key") == 2);   // line_mapping, samples_stereo
  CHECK(countCode(r, "export.dropped_entries") == 1);       // third modulation
  CHECK(countCode(r, "export.version_relabelled") == 0);
  ImportReport older, newer;
  mergeIntoOriginal(parse(R"({"synth_version":"0.7.0"})"), parse(R"({"synth_version":"1.0.6"})"), older);
  mergeIntoOriginal(parse(R"({"synth_version":"1.6.0"})"), parse(R"({"synth_version":"1.0.6"})"), newer);
  CHECK(countCode(older, "export.version_relabelled") == 1 && older.ok());
  CHECK(countCode(newer, "export.version_relabelled") == 1);
  bool warned = false;
  for (const auto& i : newer.issues) warned = warned || (i.code == "export.version_relabelled" && i.severity == Severity::Warning);
  CHECK(warned);
  // Exact PCM inverse: every int16 decodes and re-encodes to itself, -32768 included.
  std::vector<float> floats;
  for (int v = -32768; v <= 32767; ++v) floats.push_back(static_cast<float>(v) * (1.0f / 32767.0f));
  std::vector<std::int16_t> pcm;
  size_t inexact = 0;
  pcm16FromFloats(floats.data(), floats.size(), pcm, inexact);
  bool identity = inexact == 0;
  for (size_t i = 0; i < pcm.size(); ++i) identity = identity && pcm[i] == static_cast<int>(i) - 32768;
  CHECK_MSG(identity, "pcm16FromFloats is not the exact inverse of upstream's decoder on all 65,536 values");
  const float odd[2] = {0.3f, -2.0f};
  inexact = 0;
  pcm16FromFloats(odd, 2, pcm, inexact);
  CHECK(inexact == 2 && pcm[0] == 9830 && pcm[1] == -32768);
}

void seedControl() {
  const auto raw = readBytes(gFixtures + "/random_phase.vital");
  const std::string bytes(raw.begin(), raw.end());
  resetSeedCounterForTesting(1234);
  CHECK(seedCounterForTesting() == 1234);

  BuildOptions det;
  det.deterministicSeeds = true;
  det.seedBase = 100;
  Loaded first, other, second, shifted;
  CHECK(load(bytes, first, det));
  const int used = seedCounterForTesting() - 100;
  CHECK_MSG(used > 0, "a build constructs RandomGenerators");
  CHECK(load(bytes, other));  // advances the process-wide counter (not deterministic)
  CHECK(seedCounterForTesting() > 100 + used);
  CHECK(load(bytes, second, det));
  CHECK_MSG(seedCounterForTesting() - 100 == used, "every deterministic build consumes the same seeds");
  det.seedBase = 5000;
  CHECK(load(bytes, shifted, det));
  CHECK(seedCounterForTesting() - 5000 == used);
  // Seed-dependent state built from the engine (the default sample is random noise when
  // the preset has none; random_phase has one, so compare full dumps instead).
  CHECK(dumpEngineState(*first.engine, true) == dumpEngineState(*second.engine, true));
  std::printf("seed control: a deterministic build of random_phase constructs %d RandomGenerators\n", used);
}

} // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::printf("usage: test_roundtrip FIXTURE_DIR\n");
    return 2;
  }
  gFixtures = argv[1];
  const auto manifestBytes = readBytes(gFixtures + "/manifest.json");
  const json::Value manifest = parse(std::string(manifestBytes.begin(), manifestBytes.end()));
  int count = 0;
  for (const auto& entry : manifest.find("valid")->items()) {
    roundTrip(entry.find("file")->asString(), nullptr);
    ++count;
  }
  for (const auto& entry : manifest.find("roundtrip")->items()) {
    roundTrip(entry.find("file")->asString(), &entry);
    ++count;
  }
  std::printf("T-ROUNDTRIP: %d fixtures\n", count);
  initIsAFixedPoint();
  mergeRules();
  seedControl();
  return TEST_SUMMARY("test_roundtrip");
}
