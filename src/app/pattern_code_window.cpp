#include "app/pattern_code_window.h"

#include <algorithm>
#include <utility>

#include "app/theme.h"
#include "app/widgets.h"
#include "codelane/live_js.h"
#include "edit/sequence_ops.h"
#include "imgui.h"

namespace wax::app {

void showPatternCode(PatternCodeWindow& window, const CellEditor& editor, int from, int to) {
  window.lane = editor.lane();
  window.pattern = editor.patternId();
  window.columns.clear();
  for (int c = from; c <= to; c++) window.columns.push_back(c);
  window.all = false;
  window.open = window.fresh = true;
}

void drawPatternCodeWindow(PatternCodeWindow& window, const Document& doc, const Engine& engine) {
  if (!window.open) return;
  const Lane* lane = nullptr;
  for (const Lane& l : doc.project().lanes) if (l.id == window.lane) lane = &l;
  const Pattern* pattern = lane ? seq::patternOf(*lane, window.pattern) : nullptr;
  if (!pattern) { window.open = false; return; }
  if (std::exchange(window.fresh, false)) {
    window.made = codelane::patternCode(doc.project(), engine.registry(), *lane, *pattern, engine.laneColumns(lane->id), window.all ? std::vector<int>() : window.columns);
    window.copiedAt = -10;
  }
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const ImVec2 screen = ImGui::GetIO().DisplaySize;
  const float widest = std::min(800 * scale, screen.x * 0.92f);
  ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y * 0.2f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0));
  ImGui::SetNextWindowSizeConstraints(ImVec2(widest, 0), ImVec2(widest, screen.y * 0.7f));
  const std::string title = lane->id + " \xC2\xB7 " + pattern->name + " \xC2\xB7 as code###patterncode";
  if (ImGui::Begin(title.c_str(), &window.open, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize)) {
    pushReadingText();
    const std::string code = window.made.value("code", std::string());
    const auto choose = [&](const char* label, bool all) { if (textButton(label, window.all == all) && window.all != all) { window.all = all; window.fresh = true; } };
    choose("column", false);
    ImGui::SameLine(0, 16 * scale);
    choose("whole pattern", true);
    if (!code.empty()) {
      const char* copy = ImGui::GetTime() - window.copiedAt < 1.5 ? "copied" : "copy";
      ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize("copied").x);
      if (textButton(copy, false, true)) { ImGui::SetClipboardText(code.c_str()); window.copiedAt = ImGui::GetTime(); }
    }
    ImGui::Dummy(ImVec2(0, 4 * scale));
    // the code on a panel of its own colour (drawn once its height is known)
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const std::string shown = code.empty() ? "Nothing here to write as code." : code;
    const float pad = 8 * scale, width = ImGui::GetContentRegionAvail().x;
    const ImVec2 at = ImGui::GetCursorScreenPos(), size = ImGui::CalcTextSize(shown.c_str(), nullptr, false, width - 2 * pad);
    dl->AddRectFilled(at, ImVec2(at.x + width, at.y + size.y + 2 * pad), kField);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(at.x + pad, at.y + pad), code.empty() ? kDimText : kText, shown.c_str(), nullptr, width - 2 * pad);
    ImGui::Dummy(ImVec2(width, size.y + 2 * pad));
    ImGui::PushStyleColor(ImGuiCol_Text, kDimText);
    ImGui::PushTextWrapPos(0);
    for (const Json& remark : window.made.value("remarks", Json::array())) ImGui::TextUnformatted(remark.get<std::string>().c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    popReadingText();
  }
  ImGui::End();
}

}  // namespace wax::app
