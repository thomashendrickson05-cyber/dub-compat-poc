// SPDX-License-Identifier: AGPL-3.0-only
//
// T-JUCE8 compile check (milestone P7): the public vcompat headers included BEFORE the
// JUCE 8.0.6 headers (coexistence.cpp includes them after), and both namespaces pulled
// into the global scope, as JUCE projects commonly do with `using namespace juce;`.
// Every public vcompat name is then used unqualified: if JUCE declared the same name,
// the use would be ambiguous and this file would not compile. Nothing here runs at
// build time; namesCheckSummary() is printed by the selftest so the file is linked.
#include "vcompat/engine_host.h"
#include "vcompat/import_report.h"
#include "vcompat/preset.h"

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <string>

using namespace juce;
using namespace vcompat;

std::string namesCheckSummary();

std::string namesCheckSummary() {
  // vcompat names, unqualified
  MidiEvent event = makeMidiEvent(0, 0x90, 60, 100);
  LoadStatus loadStatus = LoadStatus::Built;
  LoadOutcome outcome;
  EngineLifetimeEvent lifetime;
  ControlStatus controlStatus = ControlStatus::Queued;
  HostStats stats;
  EngineHost::Options options;
  ImportReport report;
  Severity severity = Severity::Warning;
  LoadLimits limits;
  BuildOptions buildOptions;
  ImportIssue issue;
  RenderCheck renderCheck;
  ControlInfo controlInfo;
  const PresetDocument* document = nullptr;
  const BuiltEngine* engine = nullptr;
  // JUCE names, unqualified, next to them
  String text("vcompat + JUCE 8.0.6");
  MidiMessage message = MidiMessage::noteOn(1, 60, static_cast<uint8>(100));
  AudioBuffer<float> buffer(2, 16);
  MemoryOutputStream stream;
  (void) outcome;
  (void) lifetime;
  (void) stats;
  (void) options;
  (void) limits;
  (void) buildOptions;
  (void) report;
  (void) severity;
  (void) buffer;
  (void) stream;
  (void) issue;
  (void) renderCheck;
  (void) controlInfo;
  (void) document;
  (void) engine;
  return text.toStdString() + ": unqualified names compile (" + toString(loadStatus) + ", " + toString(controlStatus) +
         ", event size " + std::to_string(event.size) + ", JUCE message size " + std::to_string(message.getRawDataSize()) + ")";
}
