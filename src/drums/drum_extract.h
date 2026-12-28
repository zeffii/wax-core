// Takes the drum sounds out of a folder of loops: every hit is cut out, named, and written as its own WAV into a folder per kind (kicks, snares,
// claps, hats, rides, perc) of the store. A sound that comes back, in the same loop or another, is kept once: its best take. The loops are only read.
#pragma once

#include <array>
#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "drums/drum_hits.h"
#include "drums/drum_kind.h"

namespace wax::drums {

struct ExtractOptions {
  bool subfolders = true;
  std::size_t largestFile = 200u * 1024 * 1024;   // bytes: bigger files are not loops
};

struct ExtractProgress {   // read by the window while the work runs on another thread
  std::atomic<int> files{0}, filesDone{0};
  std::atomic<bool> stop{false};
};

struct ExtractResult {
  std::array<int, kKinds> written{};    // new files per kind
  int hits = 0, repeats = 0;            // hits found, and how many of them were a sound already taken
  int alreadyThere = 0;                 // files the store had from an earlier run
  int filesRead = 0;
  std::vector<std::string> problems;    // a line for each file that could not be read or written
  bool stopped = false;

  int total() const { int n = 0; for (const int w : written) n += w; return n; }
};

ExtractResult extractDrums(const std::filesystem::path& loops, const std::filesystem::path& store, const ExtractOptions& options = {}, ExtractProgress* progress = nullptr);

// One loop's hits, named, each sound once. (extractDrums does this for every file and then compares them all.)
struct Sound {
  Hit hit;
  Named named;
  // what it is compared by:
  std::vector<float> strike;    // its energy per band as it starts
  std::vector<float> print;     // its first moments,
  std::vector<float> lowPrint;  // and their low end alone
  double ring = 0;              // how long it takes to fall by 20 dB, in octaves of milliseconds
};
std::vector<Sound> soundsOf(const StereoAudio& loop, const std::string& fileName, int* hits = nullptr);

// Whether two hits are one sound. Inside a loop that is taken widely (a kick with a hat on top is still that kick); between files narrowly, as
// two kicks of one machine with another decay or click are two sounds.
bool sameSoundInLoop(const Sound& a, const Sound& b);
bool sameSound(const Sound& a, const Sound& b);

}  // namespace wax::drums
