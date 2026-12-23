// SPDX-License-Identifier: AGPL-3.0-only
#include "vcompat/import_report.h"

#include "json_value.h"

namespace vcompat {

  const char* severityName(Severity severity) {
    switch (severity) {
      case Severity::Info: return "info";
      case Severity::Warning: return "warning";
      case Severity::Error: return "error";
    }
    return "unknown";
  }

  bool ImportReport::ok() const { return count(Severity::Error) == 0; }

  size_t ImportReport::count(Severity severity) const {
    size_t n = 0;
    for (const ImportIssue& issue : issues)
      n += issue.severity == severity ? 1 : 0;
    return n;
  }

  bool ImportReport::hasCode(const std::string& code) const {
    for (const ImportIssue& issue : issues) {
      if (issue.code == code)
        return true;
    }
    return false;
  }

  const ImportIssue* ImportReport::firstError() const {
    for (const ImportIssue& issue : issues) {
      if (issue.severity == Severity::Error)
        return &issue;
    }
    return nullptr;
  }

  void ImportReport::add(Severity severity, std::string code, std::string jsonPath,
                         std::string message, std::string stage) {
    ImportIssue issue;
    issue.severity = severity;
    issue.code = std::move(code);
    issue.jsonPath = std::move(jsonPath);
    issue.message = std::move(message);
    issue.stage = std::move(stage);
    issues.push_back(std::move(issue));
  }

  std::string ImportReport::toJson() const {
    json::Value root = json::Value::object();
    root.set("sha256", json::Value::string(sha256));
    root.set("size_bytes", json::Value::unsignedInteger(sizeBytes));
    root.set("source_version", json::Value::string(sourceVersion));
    root.set("tier", json::Value::integer(tier));
    root.set("tier_reason", json::Value::string(tierReason));
    root.set("ok", json::Value::boolean(ok()));

    json::Value steps = json::Value::array();
    for (const std::string& step : upgradeSteps)
      steps.push(json::Value::string(step));
    root.set("upgrade_steps", std::move(steps));

    json::Value counts = json::Value::object();
    counts.set("error", json::Value::unsignedInteger(count(Severity::Error)));
    counts.set("warning", json::Value::unsignedInteger(count(Severity::Warning)));
    counts.set("info", json::Value::unsignedInteger(count(Severity::Info)));
    root.set("counts", std::move(counts));

    json::Value list = json::Value::array();
    for (const ImportIssue& issue : issues) {
      json::Value item = json::Value::object();
      item.set("severity", json::Value::string(severityName(issue.severity)));
      item.set("code", json::Value::string(issue.code));
      item.set("path", json::Value::string(issue.jsonPath));
      item.set("message", json::Value::string(issue.message));
      item.set("stage", json::Value::string(issue.stage));
      list.push(std::move(item));
    }
    root.set("issues", std::move(list));
    return json::writeCanonical(root);
  }

} // namespace vcompat
