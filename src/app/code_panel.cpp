#include "app/code_panel.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <set>

#include "app/theme.h"
#include "app/widgets.h"
#include "app/config.h"
#include "codelane/comment_lines.h"
#include "codelane/live_js.h"
#include "imgui_internal.h"   // (ClearActiveID: Tab and Esc hand the keys back to the grid)
#include "edit/sequence_ops.h"

namespace wax::app {
namespace {

constexpr std::size_t kMaxCode = 64 * 1024;
// the tracks' colours (as the web's .lv-t0 to .lv-t7)
const ImU32 kTrackColours[] = {IM_COL32(0xe8, 0xc5, 0x47, 255), IM_COL32(0x8f, 0xd1, 0x4f, 255), IM_COL32(0x3f, 0xc9, 0xb0, 255), IM_COL32(0x4a, 0xa8, 0xf0, 255),
                               IM_COL32(0x9b, 0x8c, 0xf2, 255), IM_COL32(0xe0, 0x70, 0xc8, 255), IM_COL32(0xf0, 0x6a, 0x6a, 255), IM_COL32(0xf0, 0xa0, 0x50, 255)};
constexpr int kTrackCount = 8;

// A track's colour for its text: moved toward the text colour (lighter on a dark theme, darker on a light one), as the web's
// color-mix(var(--t) 60%, var(--fg)).
ImU32 trackColour(int track) {
  const ImVec4 a = ImGui::ColorConvertU32ToFloat4(kTrackColours[track]), b = ImGui::ColorConvertU32ToFloat4(kText);
  return ImGui::ColorConvertFloat4ToU32(ImVec4(a.x * 0.6f + b.x * 0.4f, a.y * 0.6f + b.y * 0.4f, a.z * 0.6f + b.z * 0.4f, 1));
}

enum class Kind : unsigned char { Plain, Comment, String, Number, Keyword, Function, Method };

// What each character of the code is, as the web's highlightLive sees it.
std::vector<Kind> classify(const std::string& code) {
  static const std::set<std::string> keywords = {"const", "let", "var", "function", "return", "if", "else", "for", "of", "new", "true", "false", "null", "undefined"};
  const std::vector<std::string>& lib = codelane::libraryNames();
  const std::set<std::string> functions(lib.begin(), lib.end());
  std::vector<Kind> kind(code.size(), Kind::Plain);
  const auto word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$'; };
  std::size_t i = 0;
  while (i < code.size()) {
    const char c = code[i], d = i + 1 < code.size() ? code[i + 1] : '\0';
    std::size_t j = i + 1;
    Kind k = Kind::Plain;
    if (c == '/' && d == '/') { j = code.find('\n', i); if (j == std::string::npos) j = code.size(); k = Kind::Comment; }
    else if (c == '/' && d == '*') { j = code.find("*/", i + 2); j = j == std::string::npos ? code.size() : j + 2; k = Kind::Comment; }
    else if (c == '"' || c == '\'' || c == '`') {
      while (j < code.size() && code[j] != c && (c == '`' || code[j] != '\n')) j += code[j] == '\\' ? 2 : 1;
      j = std::min(code.size(), j + 1);
      k = Kind::String;
    } else if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && std::isdigit(static_cast<unsigned char>(d)) && (i == 0 || !word(code[i - 1])))) {
      while (j < code.size() && (std::isdigit(static_cast<unsigned char>(code[j])) || code[j] == '.')) j++;
      k = i > 0 && word(code[i - 1]) ? Kind::Plain : Kind::Number;
    } else if (word(c)) {
      while (j < code.size() && word(code[j])) j++;
      const std::string w = code.substr(i, j - i);
      const bool afterDot = i > 0 && code[i - 1] == '.';
      k = keywords.count(w) ? Kind::Keyword : afterDot ? Kind::Method : functions.count(w) ? Kind::Function : Kind::Plain;
    }
    std::fill(kind.begin() + static_cast<std::ptrdiff_t>(i), kind.begin() + static_cast<std::ptrdiff_t>(j), k);
    i = j;
  }
  return kind;
}

bool ctrlEnterPressed() {
  const ImGuiIO& io = ImGui::GetIO();
  return (io.KeyCtrl || io.KeySuper) && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
}

bool commentPressed() {
  const ImGuiIO& io = ImGui::GetIO();
  return (io.KeyCtrl || io.KeySuper) && !io.KeyAlt && (ImGui::IsKeyPressed(ImGuiKey_Slash) || ImGui::IsKeyPressed(ImGuiKey_KeypadDivide));
}

// Ctrl+/: the selected lines are commented out, or back in. (Done as typing is, so Ctrl+Z takes it back.)
void commentLines(ImGuiInputTextCallbackData* data) {
  const bool selected = data->HasSelection();   // (without one, the selection's places are left over from before)
  const int from = selected ? std::min(data->SelectionStart, data->SelectionEnd) : data->CursorPos, to = selected ? std::max(data->SelectionStart, data->SelectionEnd) : data->CursorPos;
  const std::optional<codelane::CommentChange> change = codelane::toggleComment(std::string(data->Buf, static_cast<std::size_t>(data->BufTextLen)), from, to);
  if (!change || data->BufTextLen - (change->end - change->start) + static_cast<int>(change->text.size()) >= data->BufSize) return;
  data->DeleteChars(change->start, change->end - change->start);
  data->InsertChars(change->start, change->text.c_str());
  data->SelectionStart = change->from;
  data->SelectionEnd = data->CursorPos = change->to;
}

// The keys the panel handles itself type nothing: Tab leaves the box, Ctrl+Enter applies the code. (A tab in pasted text becomes a space.)
int handleCodeKeys(ImGuiInputTextCallbackData* data) {
  if (data->EventFlag == ImGuiInputTextFlags_CallbackAlways && commentPressed()) commentLines(data);
  if (data->EventFlag != ImGuiInputTextFlags_CallbackCharFilter) return 0;
  if (data->EventChar == '\t') {
    if (ImGui::IsKeyPressed(ImGuiKey_Tab)) return 1;
    data->EventChar = ' ';
  }
  return data->EventChar == '\n' && ctrlEnterPressed() ? 1 : 0;
}

void load(CodePanel& p, const std::string& code) {
  p.buffer.assign(std::max(kMaxCode, code.size() + 4096), 0);
  std::memcpy(p.buffer.data(), code.data(), code.size());
  p.applied = code;
}

}  // namespace

namespace {

constexpr double kDraftWait = 0.08, kSayWait = 0.8;   // seconds after a change: the draft is drawn; what is wrong with it is said

void showResult(CodePanel& p, const Json& result) {
  p.rows = readTimeline(result.value("rows", Json::array()));
  p.tracks = result.value("shownTracks", Json::array());
}

// The timeline follows the text as it is typed. While it can't be read (a bracket still open) the last picture stays.
void followDraft(CodePanel& p, const Project& project, const Engine& engine, const std::string& text, int ticks) {
  if (text != p.draft) {
    const bool wasClean = p.draft == p.applied;
    p.draft = text;
    p.draftAt = ImGui::GetTime();
    p.draftSays.clear();
    p.draftRead = text == p.applied;
    if (p.draftRead && !wasClean) showResult(p, p.result);   // (applied, or changed back)
  }
  if (p.draftRead || ImGui::GetTime() - p.draftAt < kDraftWait) return;
  p.draftRead = true;
  const Json made = codelane::compileClip(project, engine.registry(), p.lane, p.clip, text, ticks, 0.25);
  if (made.contains("error") && made["error"].is_object()) {
    const Json& e = made["error"];
    p.draftSays = (e.value("line", Json()).is_number() ? "line " + std::to_string(e["line"].get<int>()) + ": " : std::string()) + e.value("message", std::string());
    return;
  }
  showResult(p, made);
  for (const Json& problem : made.value("problems", Json::array())) p.draftSays += (p.draftSays.empty() ? "" : " - ") + problem.value("track", std::string()) + ": " + problem.value("message", std::string());
}

}  // namespace

bool isCodeLane(const Project& project, const std::string& laneId) {
  for (const Lane& lane : project.lanes) {
    if (lane.id != laneId) continue;
    const Instrument* machine = project.findInstrument(lane.instrument);
    return machine && codelane::isCodeMachine(*machine);
  }
  return false;
}

bool keepTypedCode(CodePanel& p, Document& doc) {
  if (p.buffer.empty() || p.clip.empty()) return false;
  const std::string typed = p.buffer.data();
  if (typed == p.applied) return false;
  for (const Lane& lane : doc.project().lanes) {
    if (lane.id != p.lane) continue;
    const Pattern* clip = seq::patternOf(lane, p.clip);
    if (!clip || clip->code.value_or("") != p.applied) return false;   // (gone, or changed from elsewhere: an undo)
    doc.apply(std::make_unique<SetClipCode>(p.lane, p.clip, typed));
    p.applied = typed;
    return true;
  }
  return false;
}

bool drawCodePanel(CodePanel& p, Document& doc, const Engine& engine, const std::string& laneId, int caretTick, int playTick) {
  const Project& project = doc.project();
  const Lane* lane = nullptr;
  for (const Lane& l : project.lanes) if (l.id == laneId) lane = &l;
  if (!lane) return false;
  const Placement* placement = seq::placementAt(*lane, caretTick);
  const Pattern* clip = placement ? seq::patternOf(*lane, placement->pattern) : nullptr;
  const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(kDimText);
  // the box was left, or the caret has moved to another clip: what was typed goes into the clip it was typed in
  const bool kept = (!clip || p.lane != laneId || p.clip != clip->id || ImGui::GetActiveID() != ImGui::GetID("##clipcode")) && keepTypedCode(p, doc);
  if (!clip) {
    ImGui::TextColored(dim, "%s - no clip here", laneId.c_str());
    ImGui::TextColored(dim, "Enter in the grid puts a clip here.");
    p.clip.clear();
    return kept;
  }
  const std::string held = clip->code.value_or("");
  const bool boxActive = ImGui::GetActiveID() == ImGui::GetID("##clipcode");
  if (p.lane != laneId || p.clip != clip->id || p.buffer.empty() || (held != p.applied && !boxActive)) { p.lane = laneId; p.clip = clip->id; load(p, held); }
  const std::string text = p.buffer.data();
  const bool clean = text == p.applied;

  // what the applied code makes (compiled again when it or the machines' parameters change)
  const int ticks = static_cast<int>(clip->rows.size());
  const std::string key = std::to_string(engine.registry().size()) + "/" + std::to_string(ticks) + "/" + p.applied;
  if (key != p.resultFor) { p.result = codelane::compileClip(project, engine.registry(), laneId, clip->id, p.applied, ticks); p.resultFor = key; if (clean) showResult(p, p.result); }
  followDraft(p, project, engine, text, ticks);
  const Json& r = p.result;

  // the head: whose clip it is, and whether the text is the code playing
  ImGui::TextColored(dim, "%s - %s", laneId.c_str(), clip->name.c_str());
  if (!clean) { ImGui::SameLine(0, 16 * ImGui::GetStyle().FontScaleDpi); ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccent), playTick >= 0 ? "edited - Ctrl+Enter plays it now" : "edited"); }
  {   // the tutorial, and the timeline on or off, at the right
    const float width = ImGui::CalcTextSize("timeline").x, gap = 16 * ImGui::GetStyle().FontScaleDpi;
    ImGui::SameLine(std::max(0.0f, ImGui::GetContentRegionMax().x - width - gap - ImGui::CalcTextSize("tutorial").x));
    if (textButton("tutorial")) p.tutorial = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("How to write this language, with examples to copy");
    ImGui::SameLine(std::max(0.0f, ImGui::GetContentRegionMax().x - width));
    if (textButton("timeline", settings().codeTimeline)) { settings().codeTimeline = !settings().codeTimeline; saveSettings(); }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The notes this code plays, as blocks along the bars");
  }

  // the box: the text typed in a transparent text box, drawn again coloured behind... over it
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const float timeRoom = std::max(80.0f * scale, ImGui::GetContentRegionAvail().y * 0.4f);
  const float timeHeight = settings().codeTimeline ? timelineHeight(p.rows, timeRoom) : 0;
  const float boxHeight = std::max(120.0f * scale, ImGui::GetContentRegionAvail().y - 3.6f * ImGui::GetTextLineHeightWithSpacing() - (timeHeight > 0 ? timeHeight + ImGui::GetStyle().ItemSpacing.y : 0));
  codeTextSizeKeys(boxActive);
  if (ImGuiIO& io = ImGui::GetIO(); io.KeyCtrl && io.MouseWheel != 0 && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) {   // Ctrl+wheel, as over the grid
    setCodeTextSize(settings().codeText * (io.MouseWheel > 0 ? 1.1f : 1.0f / 1.1f));
    io.MouseWheel = 0;   // (the code does not scroll as well)
  }
  ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.95f * settings().codeText);
  std::optional<ScreenInk> ink(std::in_place);
  ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_InputTextCursor, kText);
  if (p.wantFocus) { ImGui::SetKeyboardFocusHere(); p.wantFocus = false; }
  // ImGui's box lets go of the keys on Ctrl+Enter unless that key is its new line, so it is made one (and the filter drops it): the caret stays in the code.
  ImGuiInputTextFlags flags = ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackCharFilter | ImGuiInputTextFlags_CallbackAlways;
  if (ctrlEnterPressed()) flags |= ImGuiInputTextFlags_CtrlEnterForNewLine;
  ImGui::InputTextMultiline("##clipcode", p.buffer.data(), p.buffer.size(), ImVec2(-1, boxHeight), flags, handleCodeKeys, nullptr);
  ImGui::PopStyleColor(2);
  ImGuiWindow* box = ImGui::FindWindowByName((std::string(ImGui::GetCurrentWindow()->Name) + "/##clipcode_" + [] { char id[16]; std::snprintf(id, sizeof id, "%08X", ImGui::GetID("##clipcode")); return std::string(id); }()).c_str());
  const std::string now = p.buffer.data();
  if (box) {
    // each character's colour: its kind, its track (by the lines of its statement), and whether it sounds now
    const std::vector<Kind> kinds = classify(now);
    std::vector<int> track(now.size(), -1), lit(now.size(), -1);
    std::vector<std::size_t> lineStart = {0};
    for (std::size_t i = 0; i < now.size(); i++) if (now[i] == '\n') lineStart.push_back(i + 1);
    const auto lineAt = [&](int line) { return line - 1 < static_cast<int>(lineStart.size()) ? lineStart[static_cast<std::size_t>(std::max(0, line - 1))] : now.size(); };
    {
      const Json& tracks = p.tracks;
      for (std::size_t t = 0; t < tracks.size(); t++) {
        const Json& lines = tracks[t].value("lines", Json());
        if (!lines.is_array() || lines.size() < 2) continue;
        const std::size_t from = lineAt(lines[0].get<int>()), to = lineAt(lines[1].get<int>() + 1);
        for (std::size_t i = from; i < std::min(to, now.size()); i++) track[i] = static_cast<int>(t % kTrackCount);
      }
      if (now == p.applied && playTick >= 0 && placement && playTick >= placement->start && playTick < placement->start + placement->length) {
        const double rel = playTick - placement->start;
        for (const Json& step : r.value("steps", Json::array())) {
          if (!(step.value("at", 0.0) < rel + 1 && rel < step.value("end", 0.0))) continue;
          for (const Json& loc : step.value("locs", Json::array())) {
            const std::size_t a = loc[0].get<std::size_t>(), b = std::min(now.size(), loc[1].get<std::size_t>());
            for (std::size_t i = a; i < b; i++) lit[i] = step.value("track", 0) % kTrackCount;
          }
        }
      }
    }
    const int errorLine = now == p.applied && r.contains("error") && r["error"].is_object() && r["error"].value("line", Json()).is_number() ? r["error"]["line"].get<int>() : 0;
    ImFont* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize();
    const ImVec2 pad = ImGui::GetStyle().FramePadding;
    const ImVec2 start(box->Pos.x + pad.x - box->Scroll.x, box->Pos.y + pad.y - box->Scroll.y);
    ImDrawList* dl = box->DrawList;
    dl->PushClipRect(box->InnerClipRect.Min, box->InnerClipRect.Max, true);
    float x = start.x, y = start.y;
    int line = 1;
    std::size_t i = 0;
    while (i < now.size()) {
      if (now[i] == '\n') { x = start.x; y += size; i++; line++; continue; }
      std::size_t j = i;   // a run of one look on one line
      while (j < now.size() && now[j] != '\n' && kinds[j] == kinds[i] && track[j] == track[i] && lit[j] == lit[i]) j++;
      const float w = font->CalcTextSizeA(size, FLT_MAX, 0, now.data() + i, now.data() + j).x;
      if (y + size >= box->InnerClipRect.Min.y && y <= box->InnerClipRect.Max.y) {
        ImU32 colour = kinds[i] == Kind::Comment ? dimAlpha(150) : track[i] >= 0 ? trackColour(track[i]) : kinds[i] == Kind::String ? kText : withAlpha(kText, 200);
        if (kinds[i] == Kind::Method || kinds[i] == Kind::Keyword) colour = withAlpha(colour, 200);
        if (lit[i] >= 0) { dl->AddRectFilled(ImVec2(x - 1, y), ImVec2(x + w + 1, y + size), withAlpha(kTrackColours[lit[i]], 190), 2); colour = kBg; }
        dl->AddText(font, size, ImVec2(x, y), colour, now.data() + i, now.data() + j);
        if (kinds[i] == Kind::Function || kinds[i] == Kind::String) dl->AddText(font, size, ImVec2(x + 0.6f, y), colour, now.data() + i, now.data() + j);   // (bold)
        if (line == errorLine) dl->AddLine(ImVec2(x, y + size - 1), ImVec2(x + w, y + size - 1), IM_COL32(230, 90, 80, 255), 1);
      }
      x += w;
      i = j;
    }
    dl->PopClipRect();
  }
  ink.reset();
  ImGui::PopFont();

  // the text caret's place in the code while the box has the keyboard, or -1
  const auto caretInCode = [] {
    ImGuiInputTextState* typed = ImGui::GetInputTextState(ImGui::GetID("##clipcode"));
    return typed && ImGui::GetActiveID() == ImGui::GetID("##clipcode") ? typed->GetCursorPos() : -1;
  };
  if (timeHeight > 0) {
    const bool playing = playTick >= 0 && placement && playTick >= placement->start && playTick < placement->start + placement->length;
    drawTimeline(p.rows, ticks, codelane::barTicks(project), project.song.ticksPerBeat, timeRoom, playing ? playTick - placement->start : -1, caretInCode());
  }

  bool applied = kept;
  if (ImGui::GetActiveID() == ImGui::GetID("##clipcode") || boxActive) {
    const ImGuiIO& io = ImGui::GetIO();
    if ((io.KeyCtrl || io.KeySuper) && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
      if (now != held) { doc.apply(std::make_unique<SetClipCode>(laneId, clip->id, now)); applied = true; }
      p.applied = now;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (!io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_Tab, false))) { ImGui::ClearActiveID(); p.leave = true; }
  }

  // what the code makes: a mistake (the last code that worked keeps playing), the problems, or how many tracks
  if (clean && r.contains("error") && r["error"].is_object()) {
    const Json& e = r["error"];
    const std::string where = e.value("line", Json()).is_number() ? "line " + std::to_string(e["line"].get<int>()) + ": " : std::string();
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(ImVec4(0.93f, 0.4f, 0.35f, 1), "%s%s%s", where.c_str(), e.value("message", std::string()).c_str(), r.value("lastGood", Json()).is_string() ? " (the last code that worked keeps playing)" : "");
    ImGui::PopTextWrapPos();
  } else if (clean && !r.value("problems", Json::array()).empty()) {
    std::string all;
    for (const Json& pr : r["problems"]) all += (all.empty() ? "" : " - ") + pr.value("track", std::string()) + ": " + pr.value("message", std::string());
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(ImVec4(0.93f, 0.4f, 0.35f, 1), "%s", all.c_str());
    ImGui::PopTextWrapPos();
  } else if (clean) {
    const std::size_t n = r.value("tracks", Json::array()).size();
    ImGui::TextColored(dim, "%zu track%s", n, n == 1 ? "" : "s");
  } else if (!p.draftSays.empty() && ImGui::GetTime() - p.draftAt > kSayWait) {   // (dim: nothing is wrong with what plays)
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(dim, "%s", p.draftSays.c_str());
    ImGui::PopTextWrapPos();
  } else ImGui::NewLine();
  ImGui::TextColored(dim, "Ctrl+Enter apply   Tab, Esc grid   Ctrl + - 0 text size   Ctrl+/ comment out");
  ImGui::SameLine();
  helpMark("One cycle is one bar. Each const that holds a pattern with a machine is a track: s(\"kick*4\") plays the machine kick, note(\"c2 d#2\").sound(\"bass\") notes on bass, "
           "chord(\"<F#3:m7 D3:maj7>\") chords. In the strings: ~ rest, [a b] one step, <a b> one per cycle, *2 /2, (3,8) Euclidean, ? sometimes, @2 wider, !2 twice, , layers. "
           "Then .at(\"4 16 24\") for the ticks to play on, .gain .velocity .hold .dur .transpose .slow .fast .rev .every(4, fast(2)) .during(\"4-12\") .swing .humanize .arp(8, \"updown\"), and any parameter of the machine by its "
           "name: .cutoff(800), .p(\"filt1.cutoff\", saw.range(200, 2000).slow(8)). A name starting with _ mutes the track.");
  return applied;
}

}  // namespace wax::app
