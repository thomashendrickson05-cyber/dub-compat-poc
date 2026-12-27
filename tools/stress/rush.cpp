// SPDX-License-Identifier: AGPL-3.0-only
// Everything at once, on purpose: several EngineHosts, each with its own audio thread, take a new preset every 5 to 400 ms of
// sound while notes of one sample to a second and a half, up to 40 keys at once, both pedals, wheels and controls are played.
//   rush FOLDER_WITH_PRESETS QUIET_PRESET HOSTS SECONDS [SEED]
// QUIET_PRESET: a sound with a short release and no effects. Each host ends with it while keys and pedals are still down; all
// are let go, and then nothing may sound. Fails if process() allocates or frees memory (not with -DRUSH_NO_COUNT, for
// sanitizers), if a sample is not finite or if something still sounds. Not part of the build: tools/stress/README.md.
#include "vcompat/engine_host.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <new>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {
thread_local bool inProcess = false;
std::atomic<long> memoryCalls{0};
}
#ifndef RUSH_NO_COUNT
void* operator new(std::size_t n) { if (inProcess) ++memoryCalls; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return operator new(n); }
void* operator new(std::size_t n, std::align_val_t a) {
  if (inProcess) ++memoryCalls;
  const auto align = std::max(sizeof(void*), static_cast<std::size_t>(a));
  void* p = nullptr;
  if (posix_memalign(&p, align, n ? n : 1) != 0) throw std::bad_alloc();
  return p;
}
void* operator new[](std::size_t n, std::align_val_t a) { return operator new(n, a); }
void operator delete(void* p) noexcept { if (inProcess && p != nullptr) ++memoryCalls; std::free(p); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }
void operator delete(void* p, std::align_val_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::align_val_t) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { operator delete(p); }
#endif

namespace {
using Bytes = std::vector<std::uint8_t>;
struct Result { long changes = 0, refused = 0, notes = 0, shortNotes = 0, bad = 0, frames = 0; std::size_t keys = 0; float peak = 0, after = 0; bool failed = false; };

Bytes read(const std::filesystem::path& p) { std::ifstream f(p, std::ios::binary); return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); }

Result play(const std::vector<Bytes>& presets, const Bytes& quiet, double seconds, unsigned seed) {
  Result r;
  std::mt19937 random(seed);
  const auto upTo = [&](int n) { return std::uniform_int_distribution<int>(0, n - 1)(random); };
  constexpr int rates[] = {44100, 48000, 88200, 96000};
  const int rate = rates[seed % 4];
  constexpr int most = 1024;
  vcompat::EngineHost host;
  if (!host.prepare(rate, most)) { r.failed = true; return r; }
  std::vector<float> left(most), right(most);
  float* out[2] = {left.data(), right.data()};
  struct Key { long off; int note; };
  std::vector<Key> keys;
  std::vector<vcompat::MidiEvent> events;
  events.reserve(4096);
  long now = 0, nextChange = 0;
  const auto load = [&](const Bytes& b) {
    host.requestLoad(b);
    host.waitForBuilds();
    for (const auto& o : host.takeLoadOutcomes()) { if (o.status == vcompat::LoadStatus::Built) ++r.changes; else ++r.refused; }
  };
  const auto block = [&](int n) {
    inProcess = true;
    host.process(out, n, events.data(), static_cast<int>(events.size()));
    inProcess = false;
    events.clear();
    float peak = 0;
    for (int i = 0; i < n; ++i) for (const float v : {left[static_cast<std::size_t>(i)], right[static_cast<std::size_t>(i)]}) { if (!std::isfinite(v)) ++r.bad; else peak = std::max(peak, std::abs(v)); }
    now += n;
    host.serviceRetired();
    return peak;
  };
  const auto add = [&](int offset, int status, int a, int b) { events.push_back(vcompat::makeMidiEvent(offset, static_cast<std::uint8_t>(status), static_cast<std::uint8_t>(a), static_cast<std::uint8_t>(b))); };

  const auto start = std::chrono::steady_clock::now();
  while (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < seconds) {
    if (now >= nextChange) {
      load(presets[static_cast<std::size_t>(upTo(static_cast<int>(presets.size())))]);
      nextChange = now + rate * (upTo(3) == 0 ? 5 + upTo(15) : 20 + upTo(380)) / 1000;   // a third of them during the change before
    }
    const int n = upTo(4) == 0 ? 1 + upTo(most) : 64 << upTo(4);
    for (int at = 0; at < n; at += 1 + upTo(rate / 100)) {
      for (std::size_t k = 0; k < keys.size();) {
        if (keys[k].off > now + at) { ++k; continue; }
        add(at, 0x80, keys[k].note, 64);
        keys[k] = keys.back();
        keys.pop_back();
      }
      const int what = upTo(20);
      if (what < 9 && keys.size() < 40) {
        const int note = 24 + upTo(80), kind = upTo(10);
        if (std::any_of(keys.begin(), keys.end(), [&](const Key& k) { return k.note == note; })) continue;
        const long length = kind < 4 ? 1 + upTo(200) : kind < 7 ? 1 + upTo(rate * 3 / 100) : 1 + upTo(rate * 3 / 2);
        add(at, 0x90, note, 1 + upTo(127));
        if (at + length < n && kind < 4) { add(at, 0x80, note, 64); events.back().sampleOffset = at; }  // on and off on one sample
        else keys.push_back({now + at + length, note});
        ++r.notes;
        r.shortNotes += kind < 7;
        r.keys = std::max(r.keys, keys.size());
      } else if (what == 9) add(at, 0xb0, 64, upTo(2) * 127);       // sustain
      else if (what == 10) add(at, 0xb0, 66, upTo(2) * 127);        // sostenuto
      else if (what == 11) add(at, 0xb0, 1, upTo(128));
      else if (what == 12) add(at, 0xe0, upTo(128), upTo(128));
      else if (what == 13) add(at, 0xd0, upTo(128), 0);
      else if (what == 14 && upTo(20) == 0) add(at, 0xb0, upTo(2) ? 123 : 120, 0);
    }
    r.peak = std::max(r.peak, block(n));
  }
  load(quiet);                                                      // keys and pedals are still down
  for (int i = 0; i < 40; ++i) block(512);
  for (const auto& k : keys) add(0, 0x80, k.note, 0);
  add(0, 0xb0, 64, 0);
  add(0, 0xb0, 66, 0);
  for (long until = now + rate * 3; now < until;) block(512);
  for (long until = now + rate / 2; now < until;) r.after = std::max(r.after, block(512));
  r.frames = now;
  r.failed = r.bad > 0 || r.after > 1.0e-5f || r.changes < 2;
  return r;
}
} // namespace

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  std::vector<Bytes> presets;
  std::vector<std::filesystem::path> files;
  for (const auto& e : std::filesystem::directory_iterator(argv[1])) if (e.path().extension() == ".vital") files.push_back(e.path());
  std::sort(files.begin(), files.end());
  for (const auto& f : files) presets.push_back(read(f));
  const auto quiet = read(argv[2]);
  const int hosts = std::atoi(argv[3]);
  const unsigned seed = argc > 5 ? static_cast<unsigned>(std::atoi(argv[5])) : 1;
  std::vector<Result> results(static_cast<std::size_t>(hosts));
  std::vector<std::thread> threads;
  for (int h = 0; h < hosts; ++h) threads.emplace_back([&, h] { results[static_cast<std::size_t>(h)] = play(presets, quiet, std::atof(argv[4]), seed + static_cast<unsigned>(h)); });
  for (auto& t : threads) t.join();
  bool failed = false;
  for (const auto& r : results) {
    std::printf("changes %ld, refused %ld, notes %ld (short %ld), keys at once %zu, not finite %ld, peak %.2f, left over %.2g%s\n", r.changes, r.refused, r.notes, r.shortNotes, r.keys, r.bad,
                static_cast<double>(r.peak), static_cast<double>(r.after), r.failed ? "  FAILED" : "");
    failed = failed || r.failed;
  }
#ifdef RUSH_NO_COUNT
  std::printf("memory in process(): not counted in this build\n");
#else
  std::printf("memory taken or given back in process(): %ld\n", memoryCalls.load());
#endif
  std::printf("%s\n", failed || memoryCalls > 0 ? "FAILED" : "PASSED");
  return failed || memoryCalls > 0 ? 1 : 0;
}
