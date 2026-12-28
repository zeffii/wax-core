// "Extract drums": a small window that takes the drum sounds out of a folder of loops (src/drums/drum_extract.h) into the store, a folder of
// Wax's own with one folder per kind. The work runs on another thread; the window shows how far it is, and then what was found.
#pragma once

#include <filesystem>
#include <future>
#include <memory>

#include "drums/drum_extract.h"

namespace wax::app {

struct DrumWindow {
  bool open = false;
  std::filesystem::path loops;       // the folder to take them from (empty: not chosen yet)
  bool subfolders = true;

  std::unique_ptr<drums::ExtractProgress> progress;
  std::future<drums::ExtractResult> work;
  bool done = false;                 // `result` is that of the last run
  drums::ExtractResult result;

  bool running() const { return work.valid(); }
  ~DrumWindow();                     // (stops the work: the app is closing)
};

struct DrumWindowResult {
  bool chooseLoops = false, chooseStore = false;   // a folder dialog is wanted (the main loop has the window it needs)
  std::filesystem::path show;                      // a folder to show in the sample browser, or empty
};
DrumWindowResult drawDrumWindow(DrumWindow& window);

std::filesystem::path drumStore();   // where the sounds go: the chosen folder, or "drums" in the preferences folder

}  // namespace wax::app
