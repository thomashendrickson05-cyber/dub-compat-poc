// SPDX-License-Identifier: AGPL-3.0-only
//
// Test-only (milestone P7): writes the T-SHIM reference vectors computed by the JUCE 6.0.5
// bundled with upstream Vital 1.0.6, the JUCE version the shim (compat/shim) imitates.
// The generator itself is tests/juce8/shim_vectors.cpp, shared with the T-JUCE8 executable
// (JUCE 8.0.6). Never shipped or installed; see reference/README.md.
#include <juce_core/juce_core.h>

#include <cstdio>
#include <fstream>
#include <string>

std::string makeShimVectors(const std::string& source, const std::string& generatedBy);

int main(int argc, char** argv) {
  if (argc != 2) {
    std::printf("usage: juce605-vectors OUT_FILE\n");
    return 2;
  }
  const std::string text = makeShimVectors(
      "JUCE 6.0.5 bundled with upstream Vital 636ca0ef517a4db087a6a08a6a8a5e704e21f836 (third_party/JUCE tree "
      "e69f34748a866249360a6b3134d151a90179c9c9), via reference/prepare_refa.sh",
      "juce605-vectors tests/juce_vectors/juce605_shim_vectors.tsv");
  std::ofstream out(argv[1], std::ios::binary);
  out << text;
  std::printf("wrote %zu bytes of T-SHIM reference vectors to %s\n", text.size(), argv[1]);
  return out ? 0 : 1;
}
