// SPDX-License-Identifier: AGPL-3.0-only
//
// T-BENCH (milestone P9): per-block processing time and resident memory of the engine,
// measured through EngineHost exactly as a plug-in would drive it.
//
// Scenarios (the specification's list; presets are built from the engine's default
// document, oversampling stays at the default 2x unless stated):
//   silence            no notes
//   note_1             one note (60)
//   chord_8            8 notes (48 51 55 58 60 63 67 70)
//   chord_8_unison_8   8 notes, oscillator 1 at 8 unison voices
//   chord_8_3osc_unison_8_fx
//                      8 notes, oscillators 1-3 on at 8 unison voices each, both filters
//                      and every effect on (chorus, compressor, delay, distortion, EQ,
//                      effects filter, flanger, phaser, reverb): the G8 scenario
//   chord_8_os_4x      8 notes, oversampling 4x
//   poly_16            16 notes at polyphony 16
//   crossfade          the G8 preset with 8 notes held, reloaded every 0.25 s: only the
//                      blocks during which two engines run (10 ms equal-power crossfade;
//                      the host replays held notes into the new engine) are counted
// at 48 and 96 kHz with host blocks of 64, 128 and 512 frames. Each run: fresh host,
// 1 s warm-up with the notes held, then the measured time. Reported per run: average,
// 99th percentile and maximum wall time per process() call, in microseconds and as a
// percentage of the block's real-time budget (frames / rate).
//
// Memory (resident set, getrusage + /proc/self/statm on Linux, mach_task_basic_info on
// macOS), measured in a fresh child process per scenario (bench_engine --memory-probe):
// first engine = resident growth from process start to one host playing the scenario for
// 2 s (includes process-wide tables); marginal = growth when a second host plays it as
// well; peak = getrusage peak minus the starting resident size.
//
// Report only: the go/no-go gates (G8: G8 scenario p99 <= 50 % and crossfade p99 <= 75 %
// at 48 kHz / 128; G9: <= 128 MiB per engine, provisional) are printed for information.
// They are judged on macos-15 ARM64 only, never under emulation or sanitizers. The exit
// status is non-zero only if a run fails (load failure, non-finite output, no crossfade).
//
// usage: bench_engine [--out FILE.json] [--seconds 5] [--warmup 1] [--quick]
//        bench_engine --memory-probe SCENARIO

#include "json_value.h"
#include "vcompat/engine_host.h"
#include "vcompat/preset.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <sys/resource.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif

namespace {

using vcompat::EngineHost;
using vcompat::MidiEvent;
using vcompat::makeMidiEvent;
using Clock = std::chrono::steady_clock;

struct Scenario {
  const char* name;
  std::vector<std::uint8_t> notes;
  std::vector<std::pair<const char*, double>> settings;
  bool crossfade = false;
};

const std::vector<std::uint8_t> kChord8 = {48, 51, 55, 58, 60, 63, 67, 70};
const std::vector<std::pair<const char*, double>> kHeavy = {
    {"osc_1_on", 1}, {"osc_2_on", 1}, {"osc_3_on", 1}, {"osc_1_unison_voices", 8}, {"osc_2_unison_voices", 8},
    {"osc_3_unison_voices", 8}, {"filter_1_on", 1}, {"filter_2_on", 1}, {"chorus_on", 1}, {"compressor_on", 1},
    {"delay_on", 1}, {"distortion_on", 1}, {"eq_on", 1}, {"filter_fx_on", 1}, {"flanger_on", 1}, {"phaser_on", 1},
    {"reverb_on", 1}};

std::vector<Scenario> scenarios() {
  std::vector<std::uint8_t> poly16;
  for (int i = 0; i < 16; ++i) poly16.push_back(static_cast<std::uint8_t>(36 + 3 * i));
  return {
      {"silence", {}, {}},
      {"note_1", {60}, {}},
      {"chord_8", kChord8, {}},
      {"chord_8_unison_8", kChord8, {{"osc_1_unison_voices", 8}}},
      {"chord_8_3osc_unison_8_fx", kChord8, kHeavy},
      {"chord_8_os_4x", kChord8, {{"oversampling", 2}}},
      {"poly_16", poly16, {{"polyphony", 16}}},
      {"crossfade", kChord8, kHeavy, true},
  };
}

// Default document with `settings` changed; `variant` changes one harmless value so two
// otherwise identical presets have different bytes (crossfade reloads).
std::vector<std::uint8_t> presetBytes(const Scenario& s, int variant = 0) {
  const std::string text = vcompat::defaultDocumentJson();
  vcompat::json::Value root;
  vcompat::json::ParseError error;
  if (!vcompat::json::parse(text.data(), text.size(), root, error)) {
    std::fprintf(stderr, "bench: default document does not parse\n");
    std::exit(4);
  }
  vcompat::json::Value* settings = root.find("settings");
  for (const auto& kv : s.settings) {
    if (!settings->find(kv.first)) {
      std::fprintf(stderr, "bench: unknown setting %s\n", kv.first);
      std::exit(4);
    }
    settings->set(kv.first, vcompat::json::Value::number(kv.second));
  }
  if (variant) settings->set("filter_1_cutoff", vcompat::json::Value::number(60.0 + variant));
  const std::string out = vcompat::json::writeCanonical(root);
  return std::vector<std::uint8_t>(out.begin(), out.end());
}

double currentRssMiB() {
#if defined(__APPLE__)
  mach_task_basic_info_data_t info;
  mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
  if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS)
    return -1;
  return double(info.resident_size) / (1024.0 * 1024.0);
#else
  std::ifstream statm("/proc/self/statm");
  long pages = 0, resident = 0;
  if (!(statm >> pages >> resident)) return -1;
  return double(resident) * double(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0);
#endif
}

double peakRssMiB() {
  rusage usage{};
  getrusage(RUSAGE_SELF, &usage);
#if defined(__APPLE__)
  return double(usage.ru_maxrss) / (1024.0 * 1024.0);  // bytes on macOS
#else
  return double(usage.ru_maxrss) / 1024.0;             // kilobytes on Linux
#endif
}

std::string cpuModel() {
#if defined(__APPLE__)
  char buf[256] = {0};
  size_t size = sizeof(buf);
  if (sysctlbyname("machdep.cpu.brand_string", buf, &size, nullptr, 0) == 0) return buf;
  return "unknown";
#else
  std::ifstream info("/proc/cpuinfo");
  std::string line;
  while (std::getline(info, line))
    if (line.rfind("model name", 0) == 0 || line.rfind("Model", 0) == 0 || line.rfind("CPU part", 0) == 0) {
      auto colon = line.find(':');
      if (colon != std::string::npos) return line.substr(colon + 2);
    }
  return "unknown";
#endif
}

const char* arch() {
#if defined(__x86_64__) || defined(_M_X64)
  return "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
  return "aarch64";
#else
  return "other";
#endif
}

struct Stereo {
  std::vector<float> l, r;
  float* ptrs[2] = {nullptr, nullptr};
  explicit Stereo(int n) : l(static_cast<size_t>(n)), r(static_cast<size_t>(n)) { ptrs[0] = l.data(); ptrs[1] = r.data(); }
};

bool loadAndWait(EngineHost& host, const std::vector<std::uint8_t>& bytes) {
  host.requestLoad(bytes);
  if (!host.waitForBuilds(300)) return false;
  for (const auto& o : host.takeLoadOutcomes())
    if (o.status != vcompat::LoadStatus::Built) return false;
  return true;
}

std::vector<MidiEvent> noteOns(const std::vector<std::uint8_t>& notes) {
  std::vector<MidiEvent> ev;
  for (auto n : notes) ev.push_back(makeMidiEvent(0, 0x90, n, 100));
  return ev;
}

double percentile(std::vector<double> v, double q) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  const size_t i = std::min(v.size() - 1, static_cast<size_t>(q * double(v.size() - 1) + 0.5));
  return v[i];
}

struct Run {
  std::string scenario;
  int rate = 0, block = 0;
  size_t blocks = 0;
  double avgUs = 0, p99Us = 0, maxUs = 0, budgetUs = 0;
  bool finite = true, ok = true;
  std::string error;
  std::uint64_t swaps = 0;
};

// Keeps retired engines from piling up (the host's retire queue holds 8); runs on its own
// thread as a real host's message thread would.
struct Service {
  EngineHost& host;
  std::atomic<bool> stop{false};
  std::thread thread;
  explicit Service(EngineHost& h) : host(h), thread([this] {
    while (!stop.load()) {
      host.serviceRetired();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    host.serviceRetired();
  }) {}
  ~Service() { stop.store(true); thread.join(); }
};

Run measure(const Scenario& s, int rate, int block, double warmup, double seconds) {
  Run run;
  run.scenario = s.name;
  run.rate = rate;
  run.block = block;
  run.budgetUs = 1e6 * double(block) / double(rate);
  EngineHost host;
  if (!host.prepare(rate, block) || !loadAndWait(host, presetBytes(s))) {
    run.ok = false;
    run.error = "load failed";
    return run;
  }
  Service service(host);
  Stereo buf(block);
  const auto on = noteOns(s.notes);
  std::vector<double> times;
  // Returns the block's wall time in microseconds; `record` keeps it.
  auto process = [&](const std::vector<MidiEvent>& ev, bool record) {
    const auto t0 = Clock::now();
    host.process(buf.ptrs, block, ev.data(), static_cast<int>(ev.size()));
    const auto t1 = Clock::now();
    for (int i = 0; i < block; ++i)
      if (!std::isfinite(buf.l[static_cast<size_t>(i)]) || !std::isfinite(buf.r[static_cast<size_t>(i)])) run.finite = false;
    const double us = std::chrono::duration<double, std::micro>(t1 - t0).count();
    if (record) times.push_back(us);
    return us;
  };
  const std::vector<MidiEvent> none;
  const long warmBlocks = std::lround(warmup * rate / block);
  process(on, false);
  for (long b = 1; b < warmBlocks; ++b) process(none, false);
  if (!s.crossfade) {
    const long blocks = std::lround(seconds * rate / block);
    times.reserve(static_cast<size_t>(blocks));
    for (long b = 0; b < blocks; ++b) process(none, true);
  } else {
    // Reload every 0.25 s of audio (or as soon as the previous build is done), and count
    // only blocks that start or end inside a crossfade.
    const int reloads = 30;
    const long interval = std::lround(0.25 * rate / block);
    for (int i = 0; i < reloads; ++i) {
      const auto swapsBefore = host.stats().swaps;
      host.requestLoad(presetBytes(s, 1 + (i % 2)));
      long waited = 0;
      // Process until the new engine is taken: the block that takes it starts the
      // crossfade (both engines run in it) and is recorded; then every block while
      // crossfading() is still set.
      double us = 0;
      do {
        us = process(none, false);
        if (++waited > 600L * rate / block) {
          run.ok = false;
          run.error = "no swap within 600 s of audio";
          return run;
        }
      } while (host.stats().swaps == swapsBefore);
      times.push_back(us);
      while (host.crossfading()) process(none, true);
      for (long b = 0; b < interval; ++b) process(none, false);
    }
    run.swaps = host.stats().swaps;
    host.waitForBuilds(60);
  }
  run.blocks = times.size();
  double sum = 0;
  for (double t : times) sum += t;
  run.avgUs = times.empty() ? 0 : sum / double(times.size());
  run.p99Us = percentile(times, 0.99);
  run.maxUs = percentile(times, 1.0);
  if (!run.finite) {
    run.ok = false;
    run.error = "non-finite output";
  }
  return run;
}

int memoryProbe(const std::string& name) {
  for (const auto& s : scenarios()) {
    if (name != s.name) continue;
    const auto bytes = presetBytes(s);
    const double base = currentRssMiB();
    const double basePeak = peakRssMiB();
    auto play = [&](EngineHost& host) {
      if (!host.prepare(48000, 128) || !loadAndWait(host, bytes)) return false;
      Stereo buf(128);
      const auto on = noteOns(s.notes);
      host.process(buf.ptrs, 128, on.data(), static_cast<int>(on.size()));
      for (int b = 1; b < 2 * 375; ++b) host.process(buf.ptrs, 128, nullptr, 0);
      return true;
    };
    EngineHost first;
    if (!play(first)) return 4;
    const double one = currentRssMiB();
    EngineHost second;
    if (!play(second)) return 4;
    const double two = currentRssMiB();
    std::printf("{\"scenario\":\"%s\",\"start_mib\":%.2f,\"first_engine_mib\":%.2f,\"marginal_engine_mib\":%.2f,"
                "\"peak_growth_mib\":%.2f,\"start_peak_mib\":%.2f}\n",
                s.name, base, one - base, two - one, peakRssMiB() - base, basePeak);
    return 0;
  }
  std::fprintf(stderr, "unknown scenario %s\n", name.c_str());
  return 2;
}

std::string memoryOf(const std::string& self, const std::string& name) {
  const std::string cmd = "'" + self + "' --memory-probe " + name;
  std::FILE* p = popen(cmd.c_str(), "r");
  if (!p) return "";
  std::string out;
  char buf[512];
  while (std::fgets(buf, sizeof(buf), p)) out += buf;
  const int status = pclose(p);
  if (status != 0) return "";
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  std::string outPath;
  double seconds = 5.0, warmup = 1.0;
  bool quick = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--memory-probe" && i + 1 < argc) return memoryProbe(argv[++i]);
    if (a == "--out" && i + 1 < argc) outPath = argv[++i];
    else if (a == "--seconds" && i + 1 < argc) seconds = std::atof(argv[++i]);
    else if (a == "--warmup" && i + 1 < argc) warmup = std::atof(argv[++i]);
    else if (a == "--quick") quick = true;
    else {
      std::fprintf(stderr, "usage: bench_engine [--out FILE.json] [--seconds 5] [--warmup 1] [--quick]\n"
                           "       bench_engine --memory-probe SCENARIO\n");
      return 2;
    }
  }
  if (!(seconds > 0 && seconds < 600 && warmup >= 0 && warmup < 60)) {
    std::fprintf(stderr, "bench: --seconds must be in (0, 600) and --warmup in [0, 60)\n");
    return 2;
  }
  const std::vector<int> rates = quick ? std::vector<int>{48000} : std::vector<int>{48000, 96000};
  const std::vector<int> blocks = quick ? std::vector<int>{128} : std::vector<int>{64, 128, 512};
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
  const bool sanitized = true;
#else
  const bool sanitized = false;
#endif
#elif defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
  const bool sanitized = true;
#else
  const bool sanitized = false;
#endif
  const std::string cpu = cpuModel();
  std::printf("T-BENCH: %s, CPU \"%s\", %u hardware threads, FFT %s%s; %.1f s warm-up, %.1f s measured per run\n", arch(),
              cpu.c_str(), std::thread::hardware_concurrency(), vcompat::fftBackend(),
              sanitized ? ", SANITIZER BUILD (timings not representative)" : "", warmup, seconds);
  std::ostringstream json;
  json << "{\"arch\":\"" << arch() << "\",\"cpu\":\"" << cpu << "\",\"hardware_threads\":"
       << std::thread::hardware_concurrency() << ",\"fft\":\"" << vcompat::fftBackend() << "\",\"sanitized\":"
       << (sanitized ? "true" : "false") << ",\"warmup_seconds\":" << warmup << ",\"seconds\":" << seconds
       << ",\"runs\":[";
  int failures = 0;
  bool firstRun = true;
  double g8 = -1, g8Crossfade = -1;
  for (const auto& s : scenarios()) {
    for (int rate : rates) {
      for (int block : blocks) {
        const Run r = measure(s, rate, block, warmup, seconds);
        char line[768];
        std::snprintf(line, sizeof(line),
                      "{\"scenario\":\"%s\",\"rate\":%d,\"block\":%d,\"blocks\":%zu,\"budget_us\":%.2f,\"avg_us\":%.2f,"
                      "\"p99_us\":%.2f,\"max_us\":%.2f,\"avg_pct\":%.2f,\"p99_pct\":%.2f,\"max_pct\":%.2f,\"swaps\":%llu,"
                      "\"ok\":%s,\"error\":\"%s\"}",
                      r.scenario.c_str(), r.rate, r.block, r.blocks, r.budgetUs, r.avgUs, r.p99Us, r.maxUs,
                      100 * r.avgUs / r.budgetUs, 100 * r.p99Us / r.budgetUs, 100 * r.maxUs / r.budgetUs,
                      (unsigned long long)r.swaps, r.ok ? "true" : "false", r.error.c_str());
        std::printf("TBENCH %s\n", line);
        std::fflush(stdout);
        json << (firstRun ? "" : ",") << line;
        firstRun = false;
        failures += !r.ok;
        if (rate == 48000 && block == 128 && r.ok) {
          if (std::string(s.name) == "chord_8_3osc_unison_8_fx") g8 = 100 * r.p99Us / r.budgetUs;
          if (s.crossfade) g8Crossfade = 100 * r.p99Us / r.budgetUs;
        }
      }
    }
  }
  json << "],\"memory\":[";
  double maxFirst = -1;
  bool firstMem = true;
  for (const auto& s : scenarios()) {
    if (s.crossfade) continue;
    const std::string m = memoryOf(argv[0], s.name);
    if (m.empty()) {
      std::printf("TBENCH_MEMORY_FAILED %s\n", s.name);
      ++failures;
      continue;
    }
    std::printf("TBENCH_MEMORY %s\n", m.c_str());
    json << (firstMem ? "" : ",") << m;
    firstMem = false;
    const auto at = m.find("\"first_engine_mib\":");
    if (at != std::string::npos) maxFirst = std::max(maxFirst, std::atof(m.c_str() + at + 19));
  }
  json << "],\"gates\":{\"g8_p99_pct\":" << g8 << ",\"g8_crossfade_p99_pct\":" << g8Crossfade
       << ",\"g9_max_first_engine_mib\":" << maxFirst << "}}";
  std::printf("TBENCH_GATES (information only; judged on macos-15 ARM64): G8 %s p99 at 48 kHz/128 = %.1f%% (limit 50%%), "
              "crossfade p99 = %.1f%% (limit 75%%); G9 largest first-engine resident growth = %.1f MiB (provisional "
              "limit 128 MiB)\n",
              "chord_8_3osc_unison_8_fx", g8, g8Crossfade, maxFirst);
  if (!outPath.empty()) {
    std::ofstream out(outPath);
    out << json.str() << "\n";
  }
  std::printf("T-BENCH: %d failed runs\n", failures);
  return failures ? 1 : 0;
}
