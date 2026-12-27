#include "app/tutorial_window.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdlib>
#include <sstream>

#include "app/config.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "codelane/live_js.h"
#include "imgui.h"

namespace wax::app {
namespace {

using Kind = TutorialBlock::Kind;

// The same tutorial as a page (webtracker's strudel.html).
constexpr const char* kPageUrl = "https://zeffii.github.io/webtracker/strudel.html";

std::string trimmed(const std::string& s) {
  const std::size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
bool startsWith(const std::string& s, const char* head) { return s.rfind(head, 0) == 0; }

std::vector<std::string> cellsOf(const std::string& line) {
  std::vector<std::string> cells;
  std::istringstream in(line.substr(1));   // (past the first bar)
  for (std::string cell; std::getline(in, cell, '|');) cells.push_back(trimmed(cell));
  return cells;
}

// The mark of a list item ("- " or "2. ") at the start of a line; empty when there is none.
std::string itemMark(const std::string& line) {
  if (startsWith(line, "- ")) return "-";
  std::size_t digits = 0;
  while (digits < line.size() && std::isdigit(static_cast<unsigned char>(line[digits]))) digits++;
  return digits > 0 && line.compare(digits, 2, ". ") == 0 ? line.substr(0, digits + 1) : std::string();
}

// Text with `code` and **bold** parts, wrapped to `width` from where the cursor is (which ends below it). Words stay whole; code is in
// the accent colour, bold drawn twice.
void drawRichText(const std::string& text, float width, ImU32 colour = kText) {
  struct Piece { std::string text; bool code, bold, glued; };   // glued: no space before it
  std::vector<Piece> pieces;
  bool code = false, bold = false, space = false;
  std::string word;
  const auto flush = [&] { if (!word.empty()) { pieces.push_back({word, code, bold, !space}); word.clear(); space = false; } };
  for (std::size_t i = 0; i < text.size(); i++) {
    if (text[i] == '`') { flush(); code = !code; }
    else if (!code && text.compare(i, 2, "**") == 0) { flush(); bold = !bold; i++; }
    else if (text[i] == ' ') { flush(); space = true; }
    else word += text[i];
  }
  flush();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float spaceWidth = ImGui::CalcTextSize(" ").x, line = ImGui::GetTextLineHeight() * 1.25f;
  float x = 0, y = 0;
  for (std::size_t i = 0; i < pieces.size();) {
    std::size_t end = i + 1;   // what must stay together: a word and what is glued to it (`c2`,)
    while (end < pieces.size() && pieces[end].glued) end++;
    float w = 0;
    for (std::size_t k = i; k < end; k++) w += ImGui::CalcTextSize(pieces[k].text.c_str()).x;
    if (x > 0) { x += spaceWidth; if (x + w > width) { x = 0; y += line; } }
    for (; i < end; i++) {
      const Piece& p = pieces[i];
      const ImVec2 at(origin.x + x, origin.y + y);
      const ImU32 ink = p.code ? kAccent : colour;
      dl->AddText(at, ink, p.text.c_str());
      if (p.bold) dl->AddText(ImVec2(at.x + 0.7f, at.y), ink, p.text.c_str());
      x += ImGui::CalcTextSize(p.text.c_str()).x;
    }
  }
  ImGui::Dummy(ImVec2(width, y + line));
}

// An example: a panel that copies its text when it is clicked. True then.
bool drawExample(const std::string& text, float width, bool justCopied) {
  const float scale = ImGui::GetStyle().FontScaleDpi, pad = 7 * scale;
  const ImVec2 size = ImGui::CalcTextSize(text.c_str(), nullptr, false, width - 2 * pad), at = ImGui::GetCursorScreenPos(), max(at.x + width, at.y + size.y + 2 * pad);
  const bool clicked = ImGui::InvisibleButton("##example", ImVec2(width, size.y + 2 * pad));
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(at, max, kField);
  if (ImGui::IsItemHovered()) { dl->AddRect(at, max, accentAlpha(160)); ImGui::SetTooltip("Click to copy"); }
  dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(at.x + pad, at.y + pad), kText, text.c_str(), nullptr, width - 2 * pad);
  if (justCopied) dl->AddText(ImVec2(max.x - pad - ImGui::CalcTextSize("copied").x, at.y + pad), kAccent, "copied");
  return clicked;
}

// A block's timeline over the width there is, as big as the text around it.
void drawPicture(const TutorialBlock& block, bool plain) {
  drawTimeline(block.picture, block.ticks, block.barTicks, block.beatTicks, FLT_MAX, -1, -1, {settings().helpText, plain, true});
}

// A small example on a line: the code and its words at the left, the picture at the right. True when it is clicked.
bool drawShow(const TutorialBlock& block, float width, bool justCopied) {
  const float scale = ImGui::GetStyle().FontScaleDpi, left = std::min(width * 0.36f, 26 * ImGui::CalcTextSize("0").x), gap = 14 * scale;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImGui::BeginGroup();
  const ImVec2 size = ImGui::CalcTextSize(block.code.c_str(), nullptr, false, left);
  ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), at, kAccent, block.code.c_str(), nullptr, left);
  ImGui::Dummy(ImVec2(left, size.y));
  if (justCopied) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccent), "copied");
  else drawRichText(block.words, left, textAlpha(185));
  ImGui::EndGroup();
  const ImVec2 textEnd = ImGui::GetItemRectMax();
  ImGui::SetCursorScreenPos(ImVec2(at.x + left + gap, at.y));
  drawPicture(block, true);
  const float bottom = std::max(textEnd.y, ImGui::GetItemRectMax().y);
  ImGui::SetCursorScreenPos(at);
  ImGui::Dummy(ImVec2(width, bottom - at.y));
  const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(at, ImVec2(at.x + width, bottom));
  if (hovered) {
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::GetIO().MousePos.x < at.x + left) ImGui::SetTooltip("Click to copy");
  }
  return hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

void drawTable(const TutorialBlock& block) {
  const std::size_t columns = block.rows.front().size();
  if (!ImGui::BeginTable("##table", static_cast<int>(columns), ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) return;
  for (std::size_t r = 0; r < block.rows.size(); r++) {
    ImGui::TableNextRow();
    for (std::size_t c = 0; c < columns && c < block.rows[r].size(); c++) { ImGui::TableNextColumn(); drawRichText(block.rows[r][c], ImGui::GetContentRegionAvail().x, r == 0 ? kDimText : kText); }
  }
  ImGui::EndTable();
}

}  // namespace

std::vector<TutorialBlock> readTutorial(const std::string& markdown) {
  std::vector<std::string> lines;
  std::istringstream in(markdown);
  for (std::string line; std::getline(in, line);) lines.push_back(!line.empty() && line.back() == '\r' ? line.substr(0, line.size() - 1) : line);
  std::vector<TutorialBlock> blocks;
  const auto add = [&](Kind kind, const std::string& text) -> TutorialBlock& { blocks.emplace_back(); blocks.back().kind = kind; blocks.back().text = text; return blocks.back(); };
  const auto setPicture = [](TutorialBlock& block, const Json& drawn) {
    block.picture = readTimeline(drawn.value("rows", Json::array()));
    block.ticks = drawn.value("ticks", 0);
    block.barTicks = drawn.value("barTicks", 0);
    block.beatTicks = drawn.value("beatTicks", 0);
  };
  for (std::size_t i = 0; i < lines.size(); i++) {
    const std::string& line = lines[i];
    if (trimmed(line).empty()) continue;
    if (startsWith(line, "```")) {
      std::string code;
      const int bars = std::max(1, std::atoi(line.c_str() + 3));
      for (i++; i < lines.size() && !startsWith(lines[i], "```"); i++) code += (code.empty() ? "" : "\n") + lines[i];
      setPicture(add(Kind::Example, code), codelane::tutorialExample(code, bars));
    } else if (startsWith(line, "::show ")) {
      const Json show = codelane::tutorialShow(line.substr(7, line.rfind("::") - 7));
      TutorialBlock& block = add(Kind::Show, show.value("whole", std::string()));
      block.code = show.value("code", std::string());
      block.words = show.value("words", std::string());
      setPicture(block, show);
    } else if (startsWith(line, "|")) {
      TutorialBlock& table = add(Kind::Table, "");
      for (; i < lines.size() && startsWith(lines[i], "|"); i++) if (!startsWith(lines[i], "| ---")) table.rows.push_back(cellsOf(lines[i]));
      i--;
    } else if (startsWith(line, "# ")) add(Kind::Title, line.substr(2));
    else if (startsWith(line, "## ")) add(Kind::Heading, line.substr(3));
    else if (startsWith(line, "### ")) add(Kind::SubHeading, line.substr(4));
    else if (const std::string mark = itemMark(line); !mark.empty()) add(Kind::Item, line.substr(mark.size() + 1)).mark = mark;
    else add(Kind::Text, line);
  }
  return blocks;
}

void drawTutorialWindow(TutorialWindow& window) {
  if (!window.open) return;
  if (window.blocks.empty()) window.blocks = readTutorial(codelane::tutorialText());
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const ImVec2 screen = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowSize(ImVec2(std::min(720 * scale, screen.x * 0.9f), screen.y * 0.75f), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowPos(ImVec2(screen.x * 0.16f, screen.y * 0.1f), ImGuiCond_FirstUseEver);
  pushLiftedGround();
  if (ImGui::Begin("Strudel in Wax###tutorial", &window.open, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoCollapse)) {
    drawHatchedShadow();
    pushReadingText();
    const float width = ImGui::GetContentRegionAvail().x - 4 * scale;
    Kind before = Kind::Title;
    int id = 0;
    for (const TutorialBlock& block : window.blocks) {
      ImGui::PushID(id);
      const bool runsOn = block.kind == before && block.kind == Kind::Item;
      if (id > 0) ImGui::Dummy(ImVec2(0, (block.kind == Kind::Heading ? 14 : block.kind == Kind::SubHeading ? 8 : runsOn ? -2 : 3) * scale));
      const bool justCopied = window.copied == id && ImGui::GetTime() - window.copiedAt < 1.2;
      bool copied = false;
      switch (block.kind) {
        case Kind::Title: case Kind::Heading: {
          ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * (block.kind == Kind::Title ? 1.3f : 1.12f));
          drawRichText("**" + block.text + "**", width, block.kind == Kind::Title ? kText : kAccent);
          ImGui::PopFont();
          if (block.kind == Kind::Title) ImGui::TextLinkOpenURL("Open it as a web page, where the examples play and can be changed", kPageUrl);
          break;
        }
        case Kind::SubHeading: drawRichText("**" + block.text + "**", width); break;
        case Kind::Text: drawRichText(block.text, width); break;
        case Kind::Item: {
          const float indent = ImGui::CalcTextSize("00. ").x;
          ImGui::TextUnformatted(block.mark == "-" ? "\xC2\xB7" : block.mark.c_str());
          ImGui::SameLine(ImGui::GetCursorStartPos().x + indent, 0);
          drawRichText(block.text, width - indent);
          break;
        }
        case Kind::Example:
          drawPicture(block, false);
          if (drawExample(block.text, width, justCopied)) copied = true;
          break;
        case Kind::Show: if (drawShow(block, width, justCopied)) copied = true; break;
        case Kind::Table: drawTable(block); break;
      }
      if (copied) { ImGui::SetClipboardText(block.text.c_str()); window.copied = id; window.copiedAt = ImGui::GetTime(); }
      before = block.kind;
      ImGui::PopID();
      id++;
    }
    popReadingText();
  }
  ImGui::End();
  popLiftedGround();
}

}  // namespace wax::app
