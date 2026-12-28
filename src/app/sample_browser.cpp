#include "app/sample_browser.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <system_error>

#include "app/config.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "imgui.h"
#include "io/wav.h"

namespace wax::app {

namespace fs = std::filesystem;

bool isSoundFile(const fs::path& file) {
  std::string ext = file.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext == ".wav";
}

namespace {

void list(SampleBrowserState& state) {
  state.entries.clear();
  state.selected = -1;
  state.clip.reset();
  state.peaks.clear();
  state.error.clear();
  state.tooBig = false;
  std::error_code ec;
  for (const fs::directory_entry& e : fs::directory_iterator(state.folder, fs::directory_options::skip_permission_denied, ec)) {
    std::error_code inner;
    const bool folder = e.is_directory(inner);
    if (e.path().filename().string().rfind('.', 0) == 0) continue;   // hidden
    if (!folder && !isSoundFile(e.path())) continue;
    state.entries.push_back({e.path().filename().string(), folder, folder ? 0 : e.file_size(inner)});
  }
  if (ec) state.error = "Cannot read this folder: " + ec.message();
  std::sort(state.entries.begin(), state.entries.end(), [](const SampleBrowserState::Entry& a, const SampleBrowserState::Entry& b) {
    if (a.folder != b.folder) return a.folder;
    std::string x = a.name, y = b.name;
    std::transform(x.begin(), x.end(), x.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(y.begin(), y.end(), y.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return x < y;
  });
}

// Reads the picked file for hearing and drawing.
void read(SampleBrowserState& state, Preview& preview, const fs::path& file) {
  state.clip.reset();
  state.peaks.clear();
  state.error.clear();
  try {
    const StereoAudio audio = readWav(file.string());
    auto clip = std::make_shared<PreviewClip>();
    clip->left = audio.left;
    clip->right = audio.right;
    clip->rate = audio.sampleRate;
    state.rate = audio.sampleRate;
    state.stereo = audio.left != audio.right;
    const int columns = 400;
    const std::size_t frames = audio.left.size();
    for (int c = 0; c < columns; c++) {
      const std::size_t from = frames * static_cast<std::size_t>(c) / columns, to = std::max(from + 1, frames * static_cast<std::size_t>(c + 1) / columns);
      float lo = 0, hi = 0;
      for (std::size_t i = from; i < to && i < frames; i++) { lo = std::min(lo, audio.left[i]); hi = std::max(hi, audio.left[i]); }
      state.peaks.push_back(lo);
      state.peaks.push_back(hi);
    }
    state.clip = clip;
    preview.start(clip);
  } catch (const std::exception& e) {
    state.error = e.what();
  }
}

std::string sizeText(std::uintmax_t bytes) {
  char text[32];
  if (bytes >= 1024 * 1024) std::snprintf(text, sizeof text, "%.1f MB", static_cast<double>(bytes) / (1024 * 1024));
  else std::snprintf(text, sizeof text, "%.0f KB", static_cast<double>(bytes) / 1024);
  return text;
}

// ---- the marks: a small folder, and the bookmark (an outline when the folder is not marked, filled when it is) ----
void drawFolderIcon(ImDrawList* draw, ImVec2 at, float size, ImU32 colour) {
  const float w = size, h = size * 0.7f, tab = size * 0.4f;
  draw->AddRectFilled(ImVec2(at.x, at.y), ImVec2(at.x + tab, at.y + h * 0.3f), colour, 1);
  draw->AddRectFilled(ImVec2(at.x, at.y + h * 0.2f), ImVec2(at.x + w, at.y + h), colour, 1);
}

void drawBookmarkIcon(ImDrawList* draw, ImVec2 at, float size, bool marked, ImU32 colour) {
  const float w = size * 0.6f;
  const ImVec2 a(at.x, at.y), b(at.x + w, at.y), c(at.x + w, at.y + size), d(at.x + w / 2, at.y + size * 0.7f), e(at.x, at.y + size);
  const ImVec2 points[5] = {a, b, c, d, e};
  if (marked) draw->AddConvexPolyFilled(points, 5, colour);
  else draw->AddPolyline(points, 5, colour, ImDrawFlags_Closed, 1.2f);
}

int gKeyFrame = -10;   // the last frame the mouse was over a bookmark button: B marks or unmarks it, so the piano keys must leave B alone

// A bookmark button of the size of a text line; true when pressed (or when B is pressed with the mouse over it).
bool bookmarkButton(const char* id, bool marked, const char* tip) {
  const float line = ImGui::GetTextLineHeight();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  bool pressed = ImGui::InvisibleButton(id, ImVec2(line, line));
  const bool hover = ImGui::IsItemHovered();
  if (hover) {
    gKeyFrame = ImGui::GetFrameCount();
    if (ImGui::IsKeyPressed(ImGuiKey_B, false) && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt) pressed = true;
  }
  drawBookmarkIcon(ImGui::GetWindowDrawList(), ImVec2(at.x + line * 0.2f, at.y + line * 0.1f), line * 0.8f, marked, hover || marked ? kAccent : kDimText);
  if (hover) ImGui::SetTooltip("%s (B)", tip);
  return pressed;
}

int bookmarkIndex(const std::string& path) {
  const std::vector<std::string>& marks = settings().sampleBookmarks;
  for (std::size_t i = 0; i < marks.size(); i++) if (marks[i] == path) return static_cast<int>(i);
  return -1;
}

void toggleBookmark(const std::string& path) {
  std::vector<std::string>& marks = settings().sampleBookmarks;
  const int at = bookmarkIndex(path);
  if (at >= 0) marks.erase(marks.begin() + at); else marks.push_back(path);
  saveSettings();
}

}  // namespace

void showSampleFolder(SampleBrowserState& state, const fs::path& folder) { state.folder = folder; list(state); }

bool sampleBrowserWantsB() { return ImGui::GetFrameCount() - gKeyFrame <= 1; }

SampleBrowserResult drawSampleBrowser(SampleBrowserState& state, Preview& preview, const fs::path& start, double limitMB, const std::string& replaceId) {
  SampleBrowserResult result;
  const float scale = ImGui::GetStyle().FontScaleDpi;
  if (state.folder.empty()) {
    std::error_code ec;
    state.folder = fs::is_directory(start, ec) ? start : fs::current_path(ec);
    list(state);
  }
  const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(kDimText);

  // the marked folders first, above the folder on show and its Up: a folder icon, the name, and the bookmark at the right edge (which takes the
  // mark off); then a line, and the folder with its Up right on top of its own list
  const std::vector<std::string> marks = settings().sampleBookmarks;
  if (!marks.empty()) {
    ImGui::TextColored(dim, "bookmarks");
    const float line = ImGui::GetTextLineHeight();
    for (std::size_t m = 0; m < marks.size(); m++) {
      const fs::path mark(marks[m]);
      std::string name = mark.filename().string();
      if (name.empty()) name = mark.string();
      ImGui::PushID(static_cast<int>(m));
      const ImVec2 at = ImGui::GetCursorScreenPos();
      const float width = ImGui::GetContentRegionAvail().x;
      if (ImGui::Selectable("##bm", false, 0, ImVec2(width - line * 1.4f, line))) {
        preview.stop();
        state.folder = mark;
        state.selected = -1;
        list(state);
        ImGui::PopID();
        break;
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", marks[m].c_str());
      drawFolderIcon(ImGui::GetWindowDrawList(), ImVec2(at.x + 2 * scale, at.y + line * 0.2f), line * 0.7f, kAccent);
      ImGui::GetWindowDrawList()->AddText(ImVec2(at.x + line * 1.1f, at.y), ImGui::GetColorU32(ImGuiCol_Text), name.c_str());
      ImGui::SameLine(0, 0);
      if (bookmarkButton("##unmark", true, "Remove the bookmark")) { toggleBookmark(marks[m]); ImGui::PopID(); break; }
      ImGui::PopID();
    }
    ImGui::Separator();
  }
  ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.85f);
  ImGui::TextColored(dim, "%s", state.folder.string().c_str());
  ImGui::PopFont();
  if (state.folder.has_parent_path() && state.folder.parent_path() != state.folder && textButton("Up")) {
    preview.stop();
    state.folder = state.folder.parent_path();
    list(state);
  }

  ImGui::SameLine(0, 10 * scale);
  if (bookmarkButton("##markhere", bookmarkIndex(state.folder.string()) >= 0, "Bookmark this folder")) toggleBookmark(state.folder.string());
  ImGui::SameLine(0, 10 * scale);
  if (textButton("Drums...")) result.drums = true;
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Take the drum sounds out of the loops in this folder");

  // the keys, while a sample slot waits for a file: Up/Down pick (and preview), Enter opens a folder or loads the file, Backspace goes up, Esc stops
  const auto pick = [&](int i) {
    state.selected = i;
    state.error.clear();
    state.scrollTo = true;
    preview.stop();
    const SampleBrowserState::Entry& e = state.entries[static_cast<std::size_t>(i)];
    if (e.folder) return;
    state.tooBig = static_cast<double>(e.size) > limitMB * 1024 * 1024;
    state.clip.reset();
    state.peaks.clear();
    if (!state.tooBig) read(state, preview, state.folder / e.name);
  };
  if (state.keys && !ImGui::GetIO().WantTextInput) {
    const int count = static_cast<int>(state.entries.size());
    if (count > 0) {
      int next = state.selected < 0 ? -1 : state.selected;
      if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) next = std::min(count - 1, next + 1);
      if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) next = std::max(0, next - 1);
      if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) next = std::min(count - 1, next + 10);
      if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) next = std::max(0, next - 10);
      if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) next = 0;
      if (ImGui::IsKeyPressed(ImGuiKey_End, false)) next = count - 1;
      if (next != state.selected && next >= 0) pick(next);
    }
    if ((ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) && state.selected >= 0 && state.selected < count) {
      const SampleBrowserState::Entry& e = state.entries[static_cast<std::size_t>(state.selected)];
      if (e.folder) { preview.stop(); state.folder /= e.name; list(state); }
      else { result.load = true; result.file = state.folder / e.name; }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false) && state.folder.has_parent_path() && state.folder.parent_path() != state.folder) {
      preview.stop();
      state.folder = state.folder.parent_path();
      list(state);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { preview.stop(); result.cancel = true; }
  }

  const float listHeight = std::max(60.0f * scale, ImGui::GetContentRegionAvail().y - 150 * scale);
  ImGui::BeginChild("samplelist", ImVec2(0, listHeight), false, ImGuiWindowFlags_NoNav);
  if (state.keys) {   // the accent bar: the list has the keys
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + ImGui::GetContentRegionAvail().x, at.y + 2 * scale), kAccent);
    ImGui::Dummy(ImVec2(0, 3 * scale));
  }
  for (int i = 0; i < static_cast<int>(state.entries.size()); i++) {
    const SampleBrowserState::Entry& e = state.entries[static_cast<std::size_t>(i)];
    const std::string label = (e.folder ? "[" + e.name + "]" : e.name) + "##e" + std::to_string(i);
    if (e.folder) {   // the button to mark it, to the left of the name
      ImGui::PushID(i);
      const std::string path = (state.folder / e.name).string();
      if (bookmarkButton("##mark", bookmarkIndex(path) >= 0, "Bookmark this folder")) toggleBookmark(path);
      ImGui::PopID();
    } else ImGui::Dummy(ImVec2(ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()));
    ImGui::SameLine(0, 4 * scale);
    if (i == state.selected && state.scrollTo) { ImGui::SetScrollHereY(0.5f); state.scrollTo = false; }
    if (ImGui::Selectable(label.c_str(), i == state.selected, ImGuiSelectableFlags_AllowDoubleClick)) {
      if (e.folder && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        preview.stop();
        state.folder /= e.name;
        list(state);
        break;
      }
      state.selected = i;
      state.error.clear();
      preview.stop();
      if (!e.folder) {
        state.tooBig = static_cast<double>(e.size) > limitMB * 1024 * 1024;
        state.clip.reset();
        state.peaks.clear();
        if (!state.tooBig) read(state, preview, state.folder / e.name);
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && state.clip) { result.load = true; result.file = state.folder / e.name; }
      }
    }
  }
  ImGui::EndChild();

  const SampleBrowserState::Entry* picked = state.selected >= 0 && state.selected < static_cast<int>(state.entries.size()) ? &state.entries[static_cast<std::size_t>(state.selected)] : nullptr;
  if (picked && !picked->folder) {
    ImGui::TextUnformatted(picked->name.c_str());
    if (state.tooBig) {
      ImGui::TextColored(dim, "%s is over the size limit (%.0f MB).", sizeText(picked->size).c_str(), limitMB);
      if (textButton("Preview anyway")) { state.tooBig = false; read(state, preview, state.folder / picked->name); }
    } else if (state.clip) {
      const double seconds = static_cast<double>(state.clip->left.size()) / std::max(1.0, state.rate);
      ImGui::TextColored(dim, "%.2f s  %.0f Hz  %s  %s", seconds, state.rate, state.stereo ? "stereo" : "mono", sizeText(picked->size).c_str());
      const ImVec2 at = ImGui::GetCursorScreenPos();
      const float width = ImGui::GetContentRegionAvail().x, height = 56 * scale;
      ImDrawList* draw = ImGui::GetWindowDrawList();
      draw->AddRectFilled(at, ImVec2(at.x + width, at.y + height), lineAlpha(30));
      const std::size_t columns = state.peaks.size() / 2;
      for (std::size_t c = 0; c < columns; c++) {
        const float x = at.x + width * static_cast<float>(c) / static_cast<float>(columns);
        const float mid = at.y + height * 0.5f;
        draw->AddLine(ImVec2(x, mid - state.peaks[c * 2 + 1] * height * 0.5f), ImVec2(x, mid - state.peaks[c * 2] * height * 0.5f - 1), kAccent);
      }
      if (preview.playing()) { const float x = at.x + width * static_cast<float>(preview.progress()); draw->AddLine(ImVec2(x, at.y), ImVec2(x, at.y + height), kText); }
      ImGui::InvisibleButton("##wave", ImVec2(width, height));
      if (ImGui::IsItemClicked()) preview.start(state.clip);   // a click on the waveform plays it again
      if (textButton(preview.playing() ? "Stop" : "Play")) { if (preview.playing()) preview.stop(); else preview.start(state.clip); }
      ImGui::SameLine(0, 12 * scale);
      if (textButton("Load as a new sample")) { result.load = true; result.file = state.folder / picked->name; }
      if (!replaceId.empty()) {   // (on its own line: the panel is narrow)
        if (textButton(("Replace " + replaceId).c_str())) { result.load = true; result.replace = true; result.file = state.folder / picked->name; }
      }
    }
  }
  if (!state.error.empty()) ImGui::TextColored(ImVec4(0.9f, 0.4f, 0.4f, 1), "%s", state.error.c_str());
  return result;
}

}  // namespace wax::app
