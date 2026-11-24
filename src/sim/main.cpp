// Desktop simulator: runs the same screen and ferry logic as the board, drawing into memory and
// saving each screen as a PNG. Open <out>/index.html in a browser to watch the latest frame.
//
//   program                        live: real WSDOT data, refreshing like the board, until stopped
//   program --once                 live: one refresh, save the frame, exit
//   program --record DIR           live, also saving every API response into DIR
//   program --replay DIR           replay recorded responses with a simulated clock (fast)
//   program --replay DIR --minutes N   ...and keep going N minutes past the last recording
//   --out DIR                      where frames go (default sim_out)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "app_settings.h"
#include "display.h"
#include "ferry_service.h"
#include "http.h"
#include "pacific_time.h"
#include "ui.h"

namespace fs = std::filesystem;

namespace {

struct Options {
  bool once = false;
  std::string recordDir;
  std::string replayDir;
  int extraMinutes = 0;
  std::string outDir = "sim_out";
};

void usage() {
  fprintf(stderr,
          "usage: program [--once] [--record DIR] [--replay DIR [--minutes N]] [--out DIR]\n"
          "  (no options)    live data, refreshing like the board until stopped (Ctrl-C)\n"
          "  --once          live: one refresh, save the frame, exit\n"
          "  --record DIR    live, and save every API response into DIR for replay\n"
          "  --replay DIR    replay saved responses with a simulated clock\n"
          "  --minutes N     with --replay: continue N minutes past the last recording\n"
          "  --out DIR       where frames are written (default sim_out)\n");
}

bool parseArgs(int argc, char** argv, Options& o) {
  for (int i = 1; i < argc; i++) {
    std::string arg = argv[i];
    bool hasValue = i + 1 < argc;
    if (arg == "--once") {
      o.once = true;
    } else if (arg == "--record" && hasValue) {
      o.recordDir = argv[++i];
    } else if (arg == "--replay" && hasValue) {
      o.replayDir = argv[++i];
    } else if (arg == "--minutes" && hasValue) {
      o.extraMinutes = atoi(argv[++i]);
    } else if (arg == "--out" && hasValue) {
      o.outDir = argv[++i];
    } else {
      return false;
    }
  }
  return o.replayDir.empty() || (o.recordDir.empty() && !o.once);
}

int64_t realNow() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// A page that shows <out>/latest.png and reloads it every 2 seconds
void writeViewer(const std::string& outDir) {
  std::ofstream(fs::path(outDir) / "index.html") << R"(<!doctype html>
<html><head><meta charset="utf-8"><title>Ferry monitor simulator</title>
<style>body{margin:0;background:#222;display:flex;justify-content:center;align-items:center;height:100vh}
img{width:800px;height:480px;image-rendering:pixelated;box-shadow:0 0 0 12px #000,0 0 0 13px #444}</style></head>
<body><img id="screen" src="latest.png" alt="simulated screen">
<script>setInterval(()=>{document.getElementById("screen").src="latest.png?"+Date.now()},2000)</script>
</body></html>
)";
}

// "2026-11-24_1405" in Seattle time, for frame file names
std::string frameName(int64_t ms) {
  std::string clock = ferry::seattleClock(ms);  // "2026-11-24 14:05"
  clock[10] = '_';
  clock.erase(13, 1);
  return clock;
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  if (!parseArgs(argc, argv, options)) {
    usage();
    return 2;
  }

  // Live mode uses the real clock; replay sets this one as it goes
  int64_t simulatedNow = 0;
  bool replaying = !options.replayDir.empty();
  ferry::Clock clock = replaying ? ferry::Clock([&] { return simulatedNow; }) : ferry::Clock(realNow);
  ferry::Logger log = [&](ferry::LogLevel level, const std::string& message) {
    static const char* names[] = {"debug", "info", "warn", "error"};
    fprintf(stderr, "[%s] %s: %s\n", ferry::seattleClock(clock()).c_str(), names[static_cast<int>(level)], message.c_str());
  };

  sim::Replay replay;
  ferry::HttpGet http;
  if (replaying) {
    std::string error;
    if (!replay.load(options.replayDir, error)) {
      fprintf(stderr, "%s\n", error.c_str());
      return 1;
    }
    http = replay.http(clock);
  } else {
    fs::create_directories(options.outDir);
    http = sim::curlHttp(options.recordDir, (fs::path(options.outDir) / "wsdot_root_ca.pem").string(), clock);
  }

  ferry::Settings settings = appSettings();
  if (replaying) settings.apiKey = "replay";
  ferry::FerryService service(settings, http, clock, log);

  fs::create_directories(fs::path(options.outDir) / "frames");
  writeViewer(options.outDir);
  sim::displayInit();
  ui::create();

  const std::string latest = (fs::path(options.outDir) / "latest.png").string();
  auto refreshAndSave = [&] {
    ui::setLoading(true);
    service.refresh();
    ui::setLoading(false);
    ui::show(service.state(), clock());
    std::string frame = (fs::path(options.outDir) / "frames" / (frameName(clock()) + ".png")).string();
    bool saved = sim::saveFrame(frame) && sim::saveFrame(latest);
    const ferry::FerryState& s = service.state();
    log(saved ? ferry::LogLevel::Info : ferry::LogLevel::Error,
        std::string(saved ? "frame " : "could not save frame ") + frame + " (" + std::to_string(s.sailings.size()) + " rows" +
            (s.lastRefreshFailed ? ", refresh failed: " + s.error : "") + ")");
  };

  if (replaying) {
    // Recordings from one live refresh are a second or two apart: treat them as available
    // slightly early so a replayed refresh sees all of its responses
    simulatedNow = replay.firstMs() + 30 * 1000;
    int64_t end = replay.lastMs() + 30 * 1000 + options.extraMinutes * ferry::MINUTE_MS;
    while (std::max(simulatedNow, service.nextRefreshAt()) <= end) {
      simulatedNow = std::max(simulatedNow, service.nextRefreshAt());
      refreshAndSave();
    }
    return 0;
  }

  log(ferry::LogLevel::Info, "live mode; open " + (fs::path(options.outDir) / "index.html").string() + " to watch");
  int64_t savedMinute = clock() / ferry::MINUTE_MS;
  do {
    if (clock() >= service.nextRefreshAt()) {
      refreshAndSave();
      savedMinute = clock() / ferry::MINUTE_MS;
      if (options.once) break;
    } else if (clock() / ferry::MINUTE_MS != savedMinute) {
      // Keep the clock current between refreshes
      savedMinute = clock() / ferry::MINUTE_MS;
      ui::tick(clock());
      sim::saveFrame(latest);
    }
    std::this_thread::sleep_for(std::chrono::seconds(1));
  } while (true);
  return 0;
}
