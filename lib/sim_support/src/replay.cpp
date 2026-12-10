#include "replay.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace sim {

namespace fs = std::filesystem;

std::string endpointName(const std::string& url) {
  size_t start = url.find("/rest/");
  if (start == std::string::npos) return "unknown";
  start += 6;
  const size_t queryAt = url.find('?', start);
  const std::string path = url.substr(start, queryAt == std::string::npos ? std::string::npos : queryAt - start);
  std::vector<std::string> segments;
  for (size_t from = 0;;) {
    size_t slash = path.find('/', from);
    segments.push_back(path.substr(from, slash == std::string::npos ? std::string::npos : slash - from));
    if (slash == std::string::npos) break;
    from = slash + 1;
  }
  // One direction's schedule: name its terminals too
  if (segments[0] == "scheduletoday" && segments.size() >= 3) return segments[0] + "_" + segments[1] + "_" + segments[2];
  if (segments[0] == "schedule" && segments.size() >= 4) return segments[0] + "_" + segments[2] + "_" + segments[3];
  return segments[0];
}

std::string recordingName(int64_t ms, const std::string& url, int status) {
  return std::to_string(ms) + "-" + endpointName(url) + "-" + std::to_string(status) + ".json";
}

bool Replay::load(const std::string& dir, std::string& error) {
  recordings_.clear();
  if (!fs::is_directory(dir)) {
    error = "no such folder: " + dir;
    return false;
  }
  for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
    if (entry.path().extension() != ".json") continue;
    // "<ms>-<endpoint>-<status>.json"
    std::string stem = entry.path().stem().string();
    size_t first = stem.find('-');
    size_t last = stem.rfind('-');
    if (first == std::string::npos || last == first || first == 0 || !std::isdigit(static_cast<unsigned char>(stem[0])) ||
        last + 1 >= stem.size()) {
      continue;
    }
    Recording r;
    r.ms = std::stoll(stem.substr(0, first));
    r.endpoint = stem.substr(first + 1, last - first - 1);
    r.status = std::stoi(stem.substr(last + 1));
    r.path = entry.path().string();
    recordings_.push_back(r);
  }
  std::sort(recordings_.begin(), recordings_.end(), [](const Recording& a, const Recording& b) { return a.ms < b.ms; });
  if (recordings_.empty()) {
    error = "no recordings in " + dir;
    return false;
  }
  return true;
}

ferry::HttpGet Replay::http(ferry::Clock clock) const {
  return [this, clock](const std::string& url) {
    std::string endpoint = endpointName(url);
    int64_t now = clock();
    const Recording* latest = nullptr;
    for (const Recording& r : recordings_) {
      if (r.ms > now) break;
      if (r.endpoint == endpoint) latest = &r;
    }
    ferry::HttpResponse response;
    if (!latest) return response;
    std::ifstream file(latest->path, std::ios::binary);
    std::stringstream body;
    body << file.rdbuf();
    response.reached = true;
    response.status = latest->status;
    response.body = body.str();
    return response;
  };
}

}  // namespace sim
