// SPDX-License-Identifier: AGPL-3.0-only
// Splits one host block into engine chunks of at most `chunk` frames and delivers
// sorted MIDI events at their in-chunk sample offsets (handoff 4.9 "Timing"):
//   for each chunk: begin(start, size); deliver(event, offset - start) for every
//   event with start <= offset < start + size; render(start, size).
// Offsets outside [0, numSamples) are clamped (counted); an offset smaller than the
// previous one is delivered at the previous offset (counted). Header-only, shared by
// EngineHost and the T-MIDI mock tests so both exercise the same code. Never allocates.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "vcompat/engine_host.h"

namespace vcompat {

  struct ChunkEventCounts {
    std::uint64_t clamped = 0;
    std::uint64_t outOfOrder = 0;
    std::uint64_t chunks = 0;
  };

  template <class Begin, class Deliver, class Render>
  void scheduleChunks(int numSamples, const MidiEvent* events, int numEvents, int chunk,
                      ChunkEventCounts& counts, Begin&& begin, Deliver&& deliver, Render&& render) {
    int eventIndex = 0;
    int lastOffset = 0;
    for (int start = 0; start < numSamples; start += chunk) {
      const int size = std::min(chunk, numSamples - start);
      const int end = start + size;
      begin(start, size);
      while (eventIndex < numEvents) {
        const MidiEvent& e = events[eventIndex];
        int offset = e.sampleOffset;
        if (offset < 0 || offset >= numSamples) {
          ++counts.clamped;
          offset = std::min(std::max(offset, 0), numSamples - 1);
        }
        if (offset < lastOffset) {
          ++counts.outOfOrder;
          offset = lastOffset;
        }
        if (offset >= end) break;
        lastOffset = offset;
        deliver(e, offset - start);
        ++eventIndex;
      }
      render(start, size);
      ++counts.chunks;
    }
    // Only possible when numSamples == 0: nothing can be delivered.
    counts.clamped += static_cast<std::uint64_t>(numEvents - eventIndex);
  }

  // Equal-power crossfade gains: table[k] = sin(pi/2 * k / length), k = 0..length;
  // fade-in gain = table[k], fade-out gain = table[length - k] (= cos), so
  // in^2 + out^2 = 1 at every k. Exact 0 and 1 at the ends.
  template <class Float>
  void equalPowerTable(Float* table, int length) {
    const double halfPi = 1.57079632679489661923;
    for (int k = 0; k <= length; ++k)
      table[k] = static_cast<Float>(std::sin(halfPi * k / length));
    table[0] = 0;
    table[length] = 1;
  }

  // Fade-out before another engine takes over: a raised cosine from exactly 1 to exactly 0.
  // Nothing else sounds meanwhile, so equal power does not matter; both ends are flat, and
  // that is what keeps a fade this short from clicking.
  template <class Float>
  void fadeOutTable(Float* table, int length) {
    const double pi = 3.14159265358979323846;
    for (int k = 0; k <= length; ++k)
      table[k] = static_cast<Float>(0.5 + 0.5 * std::cos(pi * k / length));
    table[0] = 1;
    table[length] = 0;
  }

} // namespace vcompat
