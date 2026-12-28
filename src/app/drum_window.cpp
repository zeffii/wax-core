#include "app/drum_window.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <system_error>

#include "app/config.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "imgui.h"

namespace wax::app {
namespace {

namespace fs = std::filesystem;

std::string utf8(const fs::path& path) { const std::u8string text = path.u8string(); return std::string(text.begin(), text.end()); }

void start(DrumWindow& window) {
  window.progress = std::make_unique<drums::ExtractProgress>();
  window.done = false;
  drums::ExtractOptions options;
  options.subfolders = window.subfolders;
  window.work = std::async(std::launch::async, [loops = window.loops, store = drumStore(), options, progress = window.progress.get()] {
    try { return drums::extractDrums(loops, store, options, progress); }
    catch (const std::exception& e) { drums::ExtractResult failed; failed.problems.push_back(e.what()); return failed; }
  });
}

// The store gets a bookmark in the sample browser the first time it holds something.
void bookmarkStore() {
  std::vector<std::string>& marks = settings().sampleBookmarks;
  const std::string store = drumStore().string();
  if (std::find(marks.begin(), marks.end(), store) == marks.end()) { marks.push_back(store); saveSettings(); }
}

// "from   C:\loops   Choose...": true when the button is pressed.
bool folderRow(const char* label, const fs::path& folder, const char* button) {
  const float scale = ImGui::GetStyle().FontScaleDpi, right = ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(button).x - 6 * scale;
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "%s", label);
  ImGui::SameLine(44 * scale);
  // the end of a long path says more than its start
  std::string text = folder.empty() ? "no folder chosen" : utf8(folder);
  const float room = right - 52 * scale;
  if (ImGui::CalcTextSize(text.c_str()).x > room) {
    while (text.size() > 8 && ImGui::CalcTextSize(("..." + text).c_str()).x > room) { std::size_t n = 1; while (n < text.size() && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) n++; text.erase(0, n); }
    text = "..." + text;
  }
  ImGui::TextUnformatted(text.c_str());
  if (!folder.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", utf8(folder).c_str());
  ImGui::SameLine(right);
  ImGui::PushID(label);
  const bool pressed = textButton(button);
  ImGui::PopID();
  return pressed;
}

// What the last run found: a row per kind; a click shows its folder in the sample browser.
fs::path drawFound(const drums::ExtractResult& result) {
  fs::path show;
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(kDimText);
  for (int k = 0; k < drums::kKinds; k++) {
    const char* name = drums::kindFolder(static_cast<drums::Kind>(k));
    if (k % 3) ImGui::SameLine(8 * scale + (k % 3) * 120 * scale);
    if (textButton(name)) show = drumStore() / name;
    ImGui::SameLine(0, 6 * scale);
    ImGui::TextColored(dim, "%d", result.written[static_cast<std::size_t>(k)]);
  }
  ImGui::TextColored(dim, "%d hits in %d files, %d repeats left out%s", result.hits, result.filesRead, result.repeats, result.stopped ? " (stopped)" : "");
  if (result.alreadyThere) ImGui::TextColored(dim, "%d were there already", result.alreadyThere);
  if (!result.problems.empty()) {
    ImGui::TextColored(ImVec4(0.9f, 0.4f, 0.4f, 1), result.problems.size() == 1 ? "1 file not used" : "%d files not used", static_cast<int>(result.problems.size()));
    if (ImGui::IsItemHovered()) {
      std::string text;
      for (std::size_t i = 0; i < result.problems.size() && i < 20; i++) text += (i ? "\n" : "") + result.problems[i];
      ImGui::SetTooltip("%s", text.c_str());
    }
  }
  return show;
}

}  // namespace

fs::path drumStore() {
  const std::string& chosen = settings().drumStore;
  const std::string path = chosen.empty() ? preferencesPath("drums") : chosen;
  return fs::path(std::u8string(path.begin(), path.end()));
}

DrumWindow::~DrumWindow() {
  if (progress) progress->stop = true;
  if (work.valid()) work.wait();
}

DrumWindowResult drawDrumWindow(DrumWindow& window) {
  DrumWindowResult wanted;
  if (window.running() && window.work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {   // (also while the window is closed)
    window.result = window.work.get();
    window.done = true;
    if (window.result.total() > 0) bookmarkStore();
  }
  if (!window.open) return wanted;
  const float scale = ImGui::GetStyle().FontScaleDpi;
  ImGui::SetNextWindowSize(ImVec2(400 * scale, 0), ImGuiCond_Always);
  const ImGuiViewport* view = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(ImVec2(view->WorkPos.x + view->WorkSize.x * 0.5f, view->WorkPos.y + view->WorkSize.y * 0.3f), ImGuiCond_Appearing, ImVec2(0.5f, 0));
  if (ImGui::Begin("Extract drums###drums", &window.open, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize)) {
    const bool busy = window.running();
    ImGui::BeginDisabled(busy);
    if (folderRow("from", window.loops, "Choose...")) wanted.chooseLoops = true;
    if (folderRow("into", drumStore(), "Change...")) wanted.chooseStore = true;
    checkbox("Folders inside it too", &window.subfolders);
    ImGui::EndDisabled();
    ImGui::Spacing();
    if (busy) {
      const int files = window.progress->files, done = window.progress->filesDone;
      const std::string text = files ? std::to_string(done) + " / " + std::to_string(files) : std::string("looking...");
      ImGui::ProgressBar(files ? static_cast<float>(done) / static_cast<float>(files) : 0, ImVec2(ImGui::GetContentRegionAvail().x - 50 * scale, ImGui::GetTextLineHeight() * 1.2f), text.c_str());
      ImGui::SameLine(0, 10 * scale);
      if (textButton("Stop")) window.progress->stop = true;
    } else {
      std::error_code ec;
      const bool ready = !window.loops.empty() && fs::is_directory(window.loops, ec) && !drumStore().empty();
      if (flatButton("Extract", ready) && ready) start(window);
      ImGui::SameLine(0, 10 * scale);
      helpMark("Finds every hit in the WAV files of the folder and saves each sound once, as its own WAV, in a folder for its kind: kicks, snares, claps, hats, rides. What is not clear goes in perc. Your loops are only read, never changed.");
    }
    if (window.done) {
      ImGui::Separator();
      if (window.result.filesRead == 0 && window.result.problems.empty()) ImGui::TextUnformatted("No WAV files in this folder.");
      else wanted.show = drawFound(window.result);
    }
  }
  ImGui::End();
  return wanted;
}

}  // namespace wax::app
