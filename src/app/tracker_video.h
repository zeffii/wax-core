// The picture of the MP4 export: the song's rows scrolling up through a fixed playhead row, every lane side by side with its piano roll
// behind it (as in the pattern editor), and a header with the song's name, position, time and tempo. Drawn without a window, so the export
// thread (and wax-render) can make it.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "app/note_roll.h"
#include "project/project.h"
#include "seq/columns.h"

namespace wax::app {

// One lane as the video shows it.
struct VideoLane {
  std::string name;
  std::string instrument;
  bool sampled = false;                         // its machine plays samples (a sampler or a tracker channel): its sound is drawn too
  std::vector<std::vector<std::string>> rows;   // per tick, the cells (flattenLane)
  std::vector<Column> columns;
  std::vector<unsigned int> tint;               // per tick, the colour of the pattern playing there (0: none), packed as patternColour
  std::vector<float> level;                     // per tick, how bright the lane is drawn (0..1): its Volume curve, 1 where it has none
  std::vector<float> wave;                      // (sampled) what the machine sounds, mono, at waveRate, in step with the song's audio
  double waveRate = 0;
};

// The lanes of a project that have notes or parameters to show (the master lane is left out), with the columns `columnsOf` gives
// (the engine's, Engine::laneColumns).
std::vector<VideoLane> videoLanes(const Project& project, const std::function<const std::vector<Column>&(const std::string& laneId)>& columnsOf);

// The instruments of the sampled lanes, for RenderOptions::recordInstruments; and their recordings (RenderResult::instrumentAudio) moved into
// the lanes.
std::vector<std::string> sampledInstruments(const std::vector<VideoLane>& lanes);
void attachWaves(std::vector<VideoLane>& lanes, std::map<std::string, std::vector<float>>& recorded, double sampleRate);

class TrackerVideo {
public:
  // `tickSeconds`: where each tick starts in the sound (RenderResult::tickSeconds). `rowStep`: show every this many rows (1 to 4; the
  // piano roll and the waves still show every tick).
  TrackerVideo(const Project& project, std::vector<VideoLane> lanes, std::vector<double> tickSeconds, int width, int height, int rowStep = 1);
  ~TrackerVideo();

  // Draws the frame at `seconds` into `rgb` (width * height * 3 bytes, top row first).
  void draw(double seconds, std::uint8_t* rgb);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace wax::app
