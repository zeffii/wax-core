// wax-render song.wax [out.wav] [--tail seconds] [--threads n] [--video-frames s1,s2,... prefix] [--video-step n]
// Renders a song offline to a 32-bit float WAV, the way webtracker's tools/render-ref.mjs does, so the two can be
// compared with wax-compare. --video-frames also writes the MP4 export's picture at those seconds, as prefix-<seconds>.ppm.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "app/tracker_video.h"
#include "engine/engine.h"
#include "engine/offline.h"
#include "io/mp4_export.h"
#include "io/wav.h"
#include "project/project.h"

int main(int argc, char** argv) {
  std::vector<std::string> paths;
  wax::RenderOptions options;
  std::string frameTimes, framePrefix;
  int videoStep = 1;
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    if (arg == "--tail" && i + 1 < argc) options.tailSeconds = std::atof(argv[++i]);
    else if (arg == "--threads" && i + 1 < argc) options.threads = std::max(1, std::atoi(argv[++i]));
    else if (arg == "--video-step" && i + 1 < argc) videoStep = std::atoi(argv[++i]);
    else if (arg == "--video-frames" && i + 2 < argc) { frameTimes = argv[++i]; framePrefix = argv[++i]; }
    else paths.push_back(arg);
  }
  if (paths.empty()) {
    std::printf("usage: wax-render song.wax [out.wav] [--tail seconds]\n");
    return 1;
  }
  const std::string in = paths[0];
  const std::string out = paths.size() > 1 ? paths[1] : in.substr(0, in.rfind('.')) + ".native.wav";
  try {
    const wax::Project project = wax::loadProject(in);
    const auto started = std::chrono::steady_clock::now();
    options.logTicks = !framePrefix.empty();
    std::vector<wax::app::VideoLane> lanes;
    std::unique_ptr<wax::Engine> columnsEngine;   // (the lanes' columns, for the video)
    if (!framePrefix.empty()) {
      columnsEngine = std::make_unique<wax::Engine>(project, options.sampleRate);
      lanes = wax::app::videoLanes(project, [&](const std::string& id) -> const std::vector<wax::Column>& { return columnsEngine->laneColumns(id); });
      options.recordInstruments = wax::app::sampledInstruments(lanes);
    }
    wax::RenderResult result = wax::renderSong(project, options);
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    wax::writeWav(out, result.audio);
    const double seconds = static_cast<double>(result.audio.frames()) / result.audio.sampleRate;
    std::printf("%s: %.3f s, peak %.6f, rendered in %.2f s (%.0f times faster than it plays) -> %s\n",
                project.song.name.c_str(), seconds, result.peak, took, took > 0 ? seconds / took : 0.0, out.c_str());
    for (const std::string& warning : result.warnings) std::printf("  note: %s\n", warning.c_str());
    if (!framePrefix.empty()) {
      wax::app::attachWaves(lanes, result.instrumentAudio, options.sampleRate);
      wax::app::TrackerVideo video(project, std::move(lanes), result.tickSeconds, wax::kMp4Width, wax::kMp4Height, videoStep);
      std::vector<std::uint8_t> rgb(static_cast<std::size_t>(wax::kMp4Width) * wax::kMp4Height * 3);
      std::istringstream times(frameTimes);
      for (std::string at; std::getline(times, at, ',');) {
        const auto drawStart = std::chrono::steady_clock::now();
        video.draw(std::atof(at.c_str()), rgb.data());
        const double drawn = std::chrono::duration<double>(std::chrono::steady_clock::now() - drawStart).count();
        const std::string file = framePrefix + "-" + at + ".ppm";
        if (FILE* f = std::fopen(file.c_str(), "wb")) {
          std::fprintf(f, "P6\n%d %d\n255\n", wax::kMp4Width, wax::kMp4Height);
          std::fwrite(rgb.data(), 1, rgb.size(), f);
          std::fclose(f);
        }
        std::printf("  frame at %s s drawn in %.1f ms -> %s\n", at.c_str(), drawn * 1000, file.c_str());
      }
    }
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "wax-render: %s\n", e.what());
    return 2;
  }
}
