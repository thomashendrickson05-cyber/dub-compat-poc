// SPDX-License-Identifier: AGPL-3.0-only
//
// T-FUZZ target fuzz_base64_lfo (P5): the Base64 and LFO paths.
//  1. The input as Base64 text: the strict decoder (src/core/codec.cpp) must agree
//     with base64DecodedSize, and for every string it accepts, the JUCE 6.0.5-derived
//     shim decoder (the one upstream LoadSave uses) must produce exactly the same
//     bytes. A disagreement aborts (it would break the loader's guarantee).
//  2. The input spliced into a minimal preset as /settings/lfos/0: readPreset
//     validates it; if accepted, the upstream LineGenerator loads and renders it,
//     as buildEngine does, and the rendered buffer is checked for finiteness.
#include "JuceHeader.h"
#include "line_generator.h"

#include "codec.h"
#include "document.h"
#include "finite_check.h"
#include "json_bridge.h"
#include "vcompat/preset.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {
  unsigned long long gBase64Accepted = 0, gLfoAccepted = 0, gLfoNonFinite = 0;

  void checkBase64(const std::string& text) {
    std::vector<std::uint8_t> strict;
    const auto status = vcompat::decodeBase64Strict(text, strict, 1u << 20);
    size_t predicted = 0;
    const bool sized = vcompat::base64DecodedSize(text, predicted);
    if (status != vcompat::Base64Status::Ok) return;
    ++gBase64Accepted;
    if (!sized || predicted != strict.size()) {
      std::fprintf(stderr, "base64DecodedSize disagrees with decodeBase64Strict\n");
      std::abort();
    }
    MemoryOutputStream shim;
    if (!Base64::convertFromBase64(shim, text) || shim.getDataSize() != strict.size() ||
        (!strict.empty() && std::memcmp(shim.getData(), strict.data(), strict.size()) != 0)) {
      std::fprintf(stderr, "strict Base64 accepted a string the JUCE-derived decoder decodes differently\n");
      std::abort();
    }
  }

  void checkLfo(const std::uint8_t* data, size_t size) {
    static const std::string head = "{\"synth_version\":\"1.0.6\",\"settings\":{\"lfos\":[";
    static const std::string tail = "]}}";
    std::string text = head;
    text.append(reinterpret_cast<const char*>(data), size);
    text += tail;
    vcompat::ImportReport report;
    auto document = vcompat::readPreset(reinterpret_cast<const std::uint8_t*>(text.data()), text.size(), report);
    if (!document) return;
    const auto& loadable = vcompat::DocumentAccess::get(*document).loadable;
    const auto* settings = loadable.find("settings");
    const auto* lfos = settings ? settings->find("lfos") : nullptr;
    if (!lfos || !lfos->isArray() || lfos->size() == 0) return;
    ++gLfoAccepted;
    LineGenerator line;
    line.jsonToState(vcompat::toEngineJson(lfos->items()[0]));
    line.render();
    if (!vcompat::finiteFloatBuffer(line.getBuffer(), line.resolution()) && ++gLfoNonFinite <= 5)
      std::fprintf(stderr, "FUZZ_NONFINITE accepted LFO rendered a non-finite buffer\n");
  }
}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, size_t size) {
  checkBase64(std::string(reinterpret_cast<const char*>(data), size));
  checkLfo(data, size);
  return 0;
}

extern "C" void vcompatFuzzSummary() {
  std::printf("fuzz_base64_lfo: base64 accepted %llu, LFOs accepted %llu, non-finite LFO buffers %llu\n",
              gBase64Accepted, gLfoAccepted, gLfoNonFinite);
}
