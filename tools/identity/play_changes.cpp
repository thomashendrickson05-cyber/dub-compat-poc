// SPDX-License-Identifier: AGPL-3.0-only
// Plays a text script through EngineHost, presets changing on the way, and writes interleaved 32-bit floats.
//   play_changes SCRIPT OUTPUT [BLOCK]     48 kHz, deterministic seeds
//   L frame file    load a preset; the host takes it at the start of the block that contains the frame
//   E frame status data1 data2             one MIDI event
//   END frame
// Not part of the build (tools/identity/after_change.py says how to compile it).
#include "vcompat/engine_host.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  struct Item { long at; bool load; std::string file; int status, a, b; };
  std::vector<Item> items;
  long end = 0;
  const long block = argc > 3 ? std::atol(argv[3]) : 128;
  std::ifstream script(argv[1]);
  for (std::string line; std::getline(script, line);) {
    std::istringstream in(line);
    std::string kind;
    long at = 0;
    in >> kind >> at;
    if (kind == "END") end = at;
    if (kind == "L") { Item i{at, true, "", 0, 0, 0}; in >> i.file; items.push_back(i); }
    if (kind == "E") { Item i{at, false, "", 0, 0, 0}; in >> i.status >> i.a >> i.b; items.push_back(i); }
  }
  std::stable_sort(items.begin(), items.end(), [](const Item& x, const Item& y) { return x.at < y.at; });
  vcompat::EngineHost::Options options;
  options.deterministicSeeds = true;
  vcompat::EngineHost host(options);
  if (block < 1 || !host.prepare(48000, static_cast<int>(block))) return 2;
  std::vector<float> left(static_cast<size_t>(block)), right(left), out;
  float* channels[2] = {left.data(), right.data()};
  size_t next = 0;
  for (long at = 0; at < end; at += block) {
    std::vector<vcompat::MidiEvent> events;
    for (; next < items.size() && items[next].at < at + block; ++next) {
      const Item& i = items[next];
      if (!i.load) {
        events.push_back(vcompat::makeMidiEvent(static_cast<int>(i.at - at), static_cast<std::uint8_t>(i.status), static_cast<std::uint8_t>(i.a), static_cast<std::uint8_t>(i.b)));
        continue;
      }
      std::ifstream file(i.file, std::ios::binary);
      host.requestLoad(std::vector<std::uint8_t>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()));
      host.waitForBuilds();
      for (const auto& outcome : host.takeLoadOutcomes())
        if (outcome.status != vcompat::LoadStatus::Built) { std::printf("not built: %s\n", i.file.c_str()); return 3; }
    }
    host.process(channels, static_cast<int>(block), events.data(), static_cast<int>(events.size()));
    for (size_t k = 0; k < left.size(); ++k) { out.push_back(left[k]); out.push_back(right[k]); }
    host.serviceRetired();
  }
  std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size() * sizeof(float)));
}
