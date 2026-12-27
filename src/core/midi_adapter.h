// SPDX-License-Identifier: GPL-3.0-or-later
/* Copyright 2013-2019 Matt Tytel
 * Adapted from MidiManager::processMidiMessage, processPitchBend, processPressure,
 * processSlide, processSustain, processSostenuto, processAllNotesOff,
 * processAllSoundsOff and toHighResolutionValue (src/common/midi_manager.cpp) at
 * upstream 636ca0ef517a4db087a6a08a6a8a5e704e21f836, non-MPE branches only.
 * Held-note/controller replay for engine swaps is project code (AGPL-compatible
 * contribution under the same GPL-3.0-or-later terms as this file).
 * This program is free software under the GNU General Public License, version 3
 * or (at your option) any later version, without any warranty. See
 * third_party/vital/LICENSE and SOURCE_PROVENANCE.md.
 */
// Converts raw MIDI bytes into SoundEngine calls. A template over the engine type
// so a recording mock can stand in for vital::SoundEngine (T-MIDI). Never
// allocates, never locks, no listener callbacks, no MIDI learn.
#pragma once

#include <cstdint>
#include <cstring>

namespace vcompat {

  struct MidiCounters {
    std::uint64_t noteOn = 0;
    std::uint64_t noteOff = 0;            // includes note-on with velocity 0
    std::uint64_t polyAftertouch = 0;
    std::uint64_t channelPressure = 0;    // includes CC 0x66 (pressure LSB)
    std::uint64_t pitchBend = 0;
    std::uint64_t modWheel = 0;
    std::uint64_t slide = 0;              // CC74 and CC 0x6A (slide LSB)
    std::uint64_t sustain = 0;
    std::uint64_t sostenuto = 0;
    std::uint64_t allNotesOff = 0;        // CC123 and CC121 (upstream maps both)
    std::uint64_t allSoundsOff = 0;
    // Ignored exactly as upstream ignores them:
    std::uint64_t ignoredProgramChange = 0;
    std::uint64_t ignoredBankOrFolderSelect = 0;  // CC0 / CC32
    std::uint64_t ignoredSoftPedal = 0;           // CC67 (upstream "TODO")
    // Not supported (upstream sends these to MIDI learn only, which this engine
    // does not implement). Reported, never approximated:
    std::uint64_t unsupportedController = 0;
    std::uint64_t unsupportedSystem = 0;          // 0xF0..0xFF status bytes
    std::uint64_t malformed = 0;                  // bad length / data byte >= 0x80 / no status
  };

  template <class Engine>
  class MidiAdapter {
    public:
      static constexpr int kChannels = 16;
      static constexpr int kNotes = 128;
      // upstream midi_manager.cpp: kControlMax and kHighResolutionMax
      static constexpr float kControlMax = (1 << 7) - 1.0f;
      static constexpr float kHighResolutionMax = (1 << 14) - 1.0f;

      MidiAdapter() { reset(); }

      static float toHighResolutionValue(int msb, int lsb) {
        if (lsb < 0)
          return msb / kControlMax;
        return ((msb << 7) + lsb) / kHighResolutionMax;
      }

      // Expected size of a channel message for its status byte (0 = not a channel message).
      static int channelMessageSize(std::uint8_t status) {
        switch (status & 0xf0) {
          case 0x80: case 0x90: case 0xa0: case 0xb0: case 0xe0: return 3;
          case 0xc0: case 0xd0: return 2;
          default: return 0;
        }
      }

      void reset() {
        handover_ = starting_ = false;
        struckCount_ = lateCount_ = 0;
        now_ = 0;
        for (int c = 0; c < kChannels; ++c) {
          msbPressure_[c] = 0;
          lsbPressure_[c] = -1;
          msbSlide_[c] = 0;
          lsbSlide_[c] = -1;
          pitch_[c] = 0.0f;
          modWheel_[c] = 0.0f;
          pressureSent_[c] = slideSent_[c] = pitchSent_[c] = modSent_[c] = false;
          sustain_[c] = sostenuto_[c] = false;
          for (int n = 0; n < kNotes; ++n) {
            held_[c][n] = 0;
            sustained_[c][n] = 0;
            struck_[c][n] = 0;
            late_[c][n] = 0;
            recent_[c][n] = 0;
            struckAt_[c][n] = 0;
          }
        }
      }

      const MidiCounters& counters() const { return counters_; }

      // One message. `size` must be the message length; running status is the
      // caller's (MIDI file parser's) job.
      void process(Engine& engine, const std::uint8_t* data, int size, int sample) {
        if (size < 1 || !(data[0] & 0x80)) {
          ++counters_.malformed;
          return;
        }
        const std::uint8_t status = data[0];
        if (status >= 0xf0) {
          ++counters_.unsupportedSystem;
          return;
        }
        if (size != channelMessageSize(status) || (data[1] & 0x80) || (size == 3 && (data[2] & 0x80))) {
          ++counters_.malformed;
          return;
        }
        const int channel = status & 0x0f;
        const int d1 = data[1];
        const int d2 = size == 3 ? data[2] : 0;

        switch (status & 0xf0) {
          case 0xc0:
            ++counters_.ignoredProgramChange;
            return;
          case 0x90:
            if (d2) {
              ++counters_.noteOn;
              held_[channel][d1] = static_cast<std::uint8_t>(d2);
              sustained_[channel][d1] = 0;
              struckAt_[channel][d1] = now_ + static_cast<std::uint32_t>(sample);
              clearLate(channel, d1);
              if (handover_)
                noteStruck(channel, d1);
              else
                engine.noteOn(d1, d2 / kControlMax, sample, channel);
            }
            else
              noteOff(engine, channel, d1, d2, sample);
            return;
          case 0x80:
            noteOff(engine, channel, d1, d2, sample);
            return;
          case 0xa0:
            ++counters_.polyAftertouch;
            engine.setAftertouch(d1, d2 / kControlMax, sample, channel);
            return;
          case 0xd0:
            ++counters_.channelPressure;
            msbPressure_[channel] = d1;
            sendPressure(engine, channel, sample);
            return;
          case 0xe0: {
            ++counters_.pitchBend;
            const float percent = (d1 | (d2 << 7)) / kHighResolutionMax;
            const float value = 2 * percent - 1.0f;
            pitch_[channel] = value;
            pitchSent_[channel] = true;
            engine.setZonedPitchWheel(value, channel, channel);
            return;
          }
          case 0xb0:
            controller(engine, channel, d1, d2, sample);
            return;
          default:
            ++counters_.malformed;
            return;
        }
      }

      // The engine that plays is being faded out and another one takes over with replay().
      // Until then process() goes on talking to the old engine, except that a struck note is
      // only remembered: it sounds in the new engine alone.
      // An engine takes one event for a voice in each chunk, so a release in the chunk that
      // strikes the note would cancel it. The release of a remembered note therefore waits
      // for finishHandover() if it comes during the fade or in the new engine's first chunk,
      // whether the key or a pedal ends the note.
      // The same goes for a note that sounds now and was struck in the last `recentFrames`:
      // the old engine has hardly played it. Older ones that end during the fade are over.
      void beginHandover(int recentFrames) {
        handover_ = true;
        starting_ = false;
        forgetStruck();
        for (int c = 0; c < kChannels; ++c)
          for (int n = 0; n < kNotes; ++n)
            recent_[c][n] = (held_[c][n] || sustained_[c][n]) && now_ - struckAt_[c][n] <= static_cast<std::uint32_t>(recentFrames);
      }

      // The audio time that has passed; belongs after every chunk.
      void advance(int frames) { now_ += static_cast<std::uint32_t>(frames); }

      // True from replay() until finishHandover(), which belongs before the new engine's
      // second chunk (or before the next hand-over, if that comes first).
      bool starting() const { return starting_; }
      void finishHandover(Engine& engine) {
        starting_ = false;
        forgetStruck();
        for (int c = 0; c < kChannels && lateCount_; ++c)
          for (int n = 0; n < kNotes && lateCount_; ++n)
            if (late_[c][n]) {
              const int lift = late_[c][n] - 1;
              clearLate(c, n);
              releaseNote(c, n);
              engine.noteOff(n, lift / kControlMax, 0, c);
            }
      }

      // Re-strike held notes and restore controller state on a freshly published
      // engine, at in-chunk sample 0 (spec 4.10 rule 4). Deterministic order:
      // per channel: pitch, mod wheel, pressure, slide; then held and
      // pedal-sustained notes; then notes struck since beginHandover(), in the order in
      // which they were first struck; then pedals; then note-offs for notes that are only
      // sounding because of a pedal (the new engine then sustains them). The note-off of a
      // note that must not be lost waits for finishHandover(): the pedal may be lifted before.
      void replay(Engine& engine) {
        for (int c = 0; c < kChannels; ++c) {
          if (pitchSent_[c]) engine.setZonedPitchWheel(pitch_[c], c, c);
          if (modSent_[c]) engine.setModWheel(modWheel_[c], c);
          if (pressureSent_[c]) engine.setChannelAftertouch(c, toHighResolutionValue(msbPressure_[c], lsbPressure_[c]), 0);
          if (slideSent_[c]) engine.setChannelSlide(c, toHighResolutionValue(msbSlide_[c], lsbSlide_[c]), 0);
        }
        for (int c = 0; c < kChannels; ++c)
          for (int n = 0; n < kNotes; ++n)
            if (!struck_[c][n]) strikeIfSounding(engine, c, n);
        for (int k = 0; k < struckCount_; ++k)
          strikeIfSounding(engine, struckOrder_[k] / kNotes, struckOrder_[k] % kNotes);
        for (int c = 0; c < kChannels; ++c) {
          if (sustain_[c]) engine.sustainOn(c);
          if (sostenuto_[c]) engine.sostenutoOn(c);
        }
        for (int c = 0; c < kChannels; ++c)
          for (int n = 0; n < kNotes; ++n)
            if (!held_[c][n] && sustained_[c][n]) {
              if (handover_ && isNew(c, n))
                endLater(c, n);
              else
                engine.noteOff(n, 0.0f, 0, c);
            }
        starting_ = handover_;
        handover_ = false;
      }

      int heldNoteCount() const {
        int count = 0;
        for (int c = 0; c < kChannels; ++c)
          for (int n = 0; n < kNotes; ++n)
            count += held_[c][n] || sustained_[c][n];
        return count;
      }

    private:
      void releaseNote(int channel, int note) {
        if (held_[channel][note] && (sustain_[channel] || sostenuto_[channel]))
          sustained_[channel][note] = held_[channel][note];
        held_[channel][note] = 0;
      }

      void noteOff(Engine& engine, int channel, int note, int lift, int sample) {
        ++counters_.noteOff;
        if (late_[channel][note]) return;  // released already; its release is on its way
        const bool pedal = sustain_[channel] || sostenuto_[channel];
        if (isNew(channel, note) && held_[channel][note] && (starting_ || !pedal)) {
          setLate(channel, note, lift);
          if (handover_ && !struck_[channel][note]) engine.noteOff(note, lift / kControlMax, sample, channel);
          return;
        }
        releaseNote(channel, note);
        engine.noteOff(note, lift / kControlMax, sample, channel);
      }

      void forgetStruck() {
        for (int k = 0; k < struckCount_; ++k)
          struck_[struckOrder_[k] / kNotes][struckOrder_[k] % kNotes] = 0;
        struckCount_ = 0;
        std::memset(recent_, 0, sizeof(recent_));
      }

      // Struck during the hand-over or just before it: must be heard in the new engine.
      bool isNew(int channel, int note) const { return struck_[channel][note] || recent_[channel][note]; }

      // Sounds because of a pedal only: ends with finishHandover(), or then goes on because of it.
      void endLater(int channel, int note) {
        held_[channel][note] = sustained_[channel][note];
        sustained_[channel][note] = 0;
        setLate(channel, note, 0);
      }

      void noteStruck(int channel, int note) {
        if (struck_[channel][note]) return;  // so the list cannot overflow
        struck_[channel][note] = 1;
        struckOrder_[struckCount_++] = static_cast<std::uint16_t>(channel * kNotes + note);
      }

      // The pedal that held them is up: the released notes end.
      void releasePedalNotes(int channel) {
        for (int n = 0; n < kNotes; ++n) {
          if (handover_ && isNew(channel, n) && sustained_[channel][n] && !held_[channel][n])
            endLater(channel, n);
          sustained_[channel][n] = 0;
        }
      }

      void setLate(int channel, int note, int lift) {
        if (late_[channel][note]) return;
        late_[channel][note] = static_cast<std::uint8_t>(lift + 1);
        ++lateCount_;
      }

      void clearLate(int channel, int note) {
        if (late_[channel][note]) --lateCount_;
        late_[channel][note] = 0;
      }

      void strikeIfSounding(Engine& engine, int channel, int note) const {
        const std::uint8_t velocity = held_[channel][note] ? held_[channel][note] : sustained_[channel][note];
        if (velocity) engine.noteOn(note, velocity / kControlMax, 0, channel);
      }

      void clearAllNotes() {
        for (int c = 0; c < kChannels; ++c)
          for (int n = 0; n < kNotes; ++n)
            held_[c][n] = sustained_[c][n] = late_[c][n] = 0;
        lateCount_ = 0;
        forgetStruck();
      }

      void sendPressure(Engine& engine, int channel, int sample) {
        pressureSent_[channel] = true;
        engine.setChannelAftertouch(channel, toHighResolutionValue(msbPressure_[channel], lsbPressure_[channel]), sample);
      }

      void sendSlide(Engine& engine, int channel, int sample) {
        slideSent_[channel] = true;
        engine.setChannelSlide(channel, toHighResolutionValue(msbSlide_[channel], lsbSlide_[channel]), sample);
      }

      void controller(Engine& engine, int channel, int number, int value, int sample) {
        switch (number) {
          case 0x4a:  // slide MSB (CC74)
            ++counters_.slide;
            msbSlide_[channel] = value;
            sendSlide(engine, channel, sample);
            return;
          case 0x66:  // pressure LSB
            ++counters_.channelPressure;
            lsbPressure_[channel] = value;
            sendPressure(engine, channel, sample);
            return;
          case 0x6a:  // slide LSB
            ++counters_.slide;
            lsbSlide_[channel] = value;
            sendSlide(engine, channel, sample);
            return;
          case 0x40:  // sustain
            ++counters_.sustain;
            if (value >= 64) {
              sustain_[channel] = true;
              engine.sustainOn(channel);
            }
            else {
              sustain_[channel] = false;
              if (!sostenuto_[channel]) releasePedalNotes(channel);
              engine.sustainOff(sample, channel);
            }
            return;
          case 0x42:  // sostenuto
            ++counters_.sostenuto;
            if (value >= 64) {
              sostenuto_[channel] = true;
              engine.sostenutoOn(channel);
            }
            else {
              sostenuto_[channel] = false;
              if (!sustain_[channel]) releasePedalNotes(channel);
              engine.sostenutoOff(sample, channel);
            }
            return;
          case 0x43:
            ++counters_.ignoredSoftPedal;
            return;
          case 0x01: {
            ++counters_.modWheel;
            const float percent = (1.0f * value) / kControlMax;
            modWheel_[channel] = percent;
            modSent_[channel] = true;
            engine.setModWheel(percent, channel);
            return;
          }
          case 0x7b:  // all notes off
          case 0x79:  // reset all controllers: upstream treats as all notes off
            ++counters_.allNotesOff;
            // Upstream SoundEngine::allNotesOff(sample, channel) releases every
            // channel (docs/DESIGN.md, P4 finding H1); mirror that in the state.
            clearAllNotes();
            engine.allNotesOff(sample, channel);
            return;
          case 0x78:
            ++counters_.allSoundsOff;
            clearAllNotes();
            engine.allSoundsOff();
            return;
          case 0x00:
          case 0x20:
            ++counters_.ignoredBankOrFolderSelect;
            return;
          default:
            ++counters_.unsupportedController;
            return;
        }
      }

      MidiCounters counters_;
      int msbPressure_[kChannels];
      int lsbPressure_[kChannels];
      int msbSlide_[kChannels];
      int lsbSlide_[kChannels];
      float pitch_[kChannels];
      float modWheel_[kChannels];
      bool pressureSent_[kChannels];
      bool slideSent_[kChannels];
      bool pitchSent_[kChannels];
      bool modSent_[kChannels];
      bool sustain_[kChannels];
      bool sostenuto_[kChannels];
      std::uint8_t held_[kChannels][kNotes];
      std::uint8_t sustained_[kChannels][kNotes];
      // Only for a hand-over (beginHandover ... replay ... finishHandover).
      bool handover_;
      bool starting_;
      std::uint32_t now_;  // in frames; wraps around
      int struckCount_;
      int lateCount_;
      std::uint8_t struck_[kChannels][kNotes];
      std::uint8_t late_[kChannels][kNotes];  // release velocity + 1, or 0
      std::uint8_t recent_[kChannels][kNotes];
      std::uint32_t struckAt_[kChannels][kNotes];
      std::uint16_t struckOrder_[kChannels * kNotes];
  };

} // namespace vcompat
