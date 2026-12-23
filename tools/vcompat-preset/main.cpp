// SPDX-License-Identifier: AGPL-3.0-only
#include "vcompat/preset.h"
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "json_value.h"
namespace {
void printReport(const vcompat::ImportReport& report, bool standardOutput) {
  (standardOutput ? std::cout : std::cerr) << report.toJson() << '\n';
}
}
int main(int argc, char** argv) {
  using namespace vcompat;
  ImportReport report;
  try {
    const std::string command = argc > 1 ? argv[1] : "";
    if (argc == 2 && command == "default-document") { std::cout << defaultDocumentJson() << '\n'; return 0; }
    if (argc == 2 && command == "controls") {
      auto all = json::Value::array();
      for (const auto& c : engineControls()) {
        auto value = json::Value::object();
        value.set("name", json::Value::string(c.name));
        value.set("min", json::Value::number(c.min));
        value.set("max", json::Value::number(c.max));
        value.set("default", json::Value::number(c.defaultValue));
        value.set("indexed", json::Value::boolean(c.indexed));
        all.push(std::move(value));
      }
      std::cout << json::writeCanonical(all) << '\n'; return 0;
    }
    if (argc != 3 || (command != "inspect" && command != "dump" && command != "dump-waves" && command != "upgrade" &&
                      command != "original" && command != "render-check")) {
      std::cerr << "usage: vcompat-preset default-document|controls\n"
                   "       vcompat-preset inspect|dump|dump-waves|upgrade|original|render-check PRESET\n";
      return 4;
    }
    std::ifstream file(argv[2], std::ios::binary);
    if (!file) {
      report.add(Severity::Error, "file.open_failed", "", "could not open input file", "read");
      printReport(report, true); return 2;
    }
    const LoadLimits limits;
    std::vector<std::uint8_t> bytes;
    char buffer[16384];
    while (file.read(buffer, sizeof buffer) || file.gcount()) {
      const auto size = static_cast<size_t>(file.gcount());
      if (size > limits.maxFileBytes - bytes.size()) {
        report.add(Severity::Error, "file.too_large", "", "preset exceeds the file-size limit", "read");
        printReport(report, true); return 2;
      }
      bytes.insert(bytes.end(), buffer, buffer + size);
    }
    if (!file.eof()) throw std::runtime_error("failed while reading input file");
    auto document = readPreset(bytes.data(), bytes.size(), report);
    if (!document) { printReport(report, true); return 2; }
    if (command == "inspect") { printReport(report, true); return 0; }
    if (command == "upgrade" || command == "original") {
      std::cout << (command == "upgrade" ? loadableDocumentJson(*document) : originalDocumentJson(*document)) << '\n';
      printReport(report, false); return 0;
    }
    auto engine = buildEngine(*document, report);
    if (!engine) { printReport(report, true); return 2; }
    if (command == "dump" || command == "dump-waves") {
      std::cout << dumpEngineState(*engine, command == "dump-waves") << '\n'; printReport(report, false); return 0;
    }
    const auto check = renderCheck(*engine, {60}, 0.1, 0.05);
    auto out = json::Value::object();
    out.set("finite", json::Value::boolean(check.finite));
    out.set("peak", json::Value::number(check.peak));
    out.set("rms", json::Value::number(check.rms));
    out.set("samples", json::Value::integer(check.samples));
    out.set("first_non_finite_sample", json::Value::integer(check.firstNonFiniteSample));
    std::cout << json::writeCanonical(out) << '\n'; printReport(report, false);
    return check.finite ? 0 : 3;
  } catch (const std::exception& e) {
    report.add(Severity::Error, "internal.failed", "", e.what(), "internal");
  } catch (...) {
    report.add(Severity::Error, "internal.failed", "", "unknown exception", "internal");
  }
  printReport(report, true); return 4;
}
