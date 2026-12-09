#include "app/sample_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

#include "app/config.h"
#include "app/icons.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "imgui.h"
#include "project/onsets.h"
#include "project/samples.h"
#include "project/spectrogram.h"

namespace wax::app {

namespace {

constexpr float kGrab = 6;   // pixels either side of a marker that grab it
constexpr int kRootNote = 60;
const ImU32 kLoopColour = IM_COL32(90, 150, 255, 255), kSusColour = IM_COL32(255, 170, 40, 255), kSliceColour = IM_COL32(235, 80, 70, 255);

// The computer keyboard as a piano, the same keys as the pattern screen: two rows, the lower from C of the octave.
const ImGuiKey kKeys[] = {
    ImGuiKey_Z, ImGuiKey_S, ImGuiKey_X, ImGuiKey_D, ImGuiKey_C, ImGuiKey_V, ImGuiKey_G, ImGuiKey_B, ImGuiKey_H, ImGuiKey_N,
    ImGuiKey_J, ImGuiKey_M,
    ImGuiKey_Q, ImGuiKey_2, ImGuiKey_W, ImGuiKey_3, ImGuiKey_E, ImGuiKey_R, ImGuiKey_5, ImGuiKey_T, ImGuiKey_6, ImGuiKey_Y,
    ImGuiKey_7, ImGuiKey_U, ImGuiKey_I, ImGuiKey_9, ImGuiKey_O, ImGuiKey_0, ImGuiKey_P};

}  // namespace

std::vector<std::string> sampleSlots(const Project& project) {
  constexpr int kSlots = 24, kMostSlots = 4096;
  std::vector<std::string> slots(kSlots), loose;
  if (project.samples.is_object())
    for (const auto& [id, sample] : project.samples.items()) {
      if (isPoolSample(id)) continue;
      const int k = sample.contains("slot") && sample["slot"].is_number_integer() ? sample["slot"].get<int>() : -1;
      if (k < 0 || k >= kMostSlots) { loose.push_back(id); continue; }
      if (static_cast<int>(slots.size()) <= k) slots.resize(static_cast<std::size_t>(k) + 1);
      if (slots[static_cast<std::size_t>(k)].empty()) slots[static_cast<std::size_t>(k)] = id; else loose.push_back(id);   // (two claim one slot: the second moves)
    }
  std::size_t free = 0;
  for (const std::string& id : loose) {
    while (free < slots.size() && !slots[free].empty()) free++;
    if (free == slots.size()) slots.emplace_back();
    slots[free] = id;
  }
  if (!slots.back().empty()) slots.emplace_back();   // room for one more
  return slots;
}

void addSampleAtSlot(Document& document, const std::string& id, Json sample, int slot) {
  const std::vector<std::string> slots = sampleSlots(document.project());
  std::vector<std::pair<std::string, int>> pins;
  for (std::size_t k = 0; k < slots.size(); k++) if (!slots[k].empty()) pins.emplace_back(slots[k], static_cast<int>(k));
  if (slot >= 0 && slot < static_cast<int>(slots.size()) && slots[static_cast<std::size_t>(slot)].empty()) sample["slot"] = slot;
  std::vector<std::unique_ptr<Edit>> parts;
  parts.push_back(std::make_unique<PinSampleSlots>(std::move(pins)));
  parts.push_back(std::make_unique<AddSample>(id, std::move(sample)));
  document.apply(std::make_unique<Batch>(std::string(), "Load sample " + id, std::move(parts)));
}

namespace {

// The song's samples in the order of their slots (the empty slots left out).
std::vector<std::string> sampleIds(const Project& project) {
  std::vector<std::string> ids;
  for (const std::string& id : sampleSlots(project)) if (!id.empty()) ids.push_back(id);
  return ids;
}

// Every sample's slot, written into the samples: one edit to go first in a batch that adds or removes one, so the others keep their numbers.
std::unique_ptr<Edit> pinSlots(const std::vector<std::string>& slots, const std::string& leaveOut = {}) {
  std::vector<std::pair<std::string, int>> pins;
  for (std::size_t k = 0; k < slots.size(); k++) if (!slots[k].empty() && slots[k] != leaveOut) pins.emplace_back(slots[k], static_cast<int>(k));
  return std::make_unique<PinSampleSlots>(std::move(pins));
}

// The view: the frames shown. A zoom of 0, 0 shows the whole sample.
struct Span { double from, to; };
Span spanOf(const SampleView& v, int frames) {
  const double to = v.viewTo > 0 ? std::min<double>(v.viewTo, frames) : frames;
  const double from = std::min<double>(v.viewFrom, std::max(0.0, to - 1));
  return {from, std::max(to, from + 1)};
}

void setView(SampleView& v, double from, double to, int frames) {
  const double span = std::min<double>(frames, std::max(16.0, std::round(to - from)));
  from = std::min(std::max(0.0, std::round(from)), frames - span);
  if (span >= frames) { v.viewFrom = 0; v.viewTo = 0; } else { v.viewFrom = from; v.viewTo = from + span; }
}

// Min and max of the sample for each pixel column.
std::vector<float> computePeaks(const std::vector<float>& data, int width, double from, double to) {
  std::vector<float> peaks(static_cast<std::size_t>(width) * 2, 0.0f);
  const double per = (to - from) / width;
  const int n = static_cast<int>(data.size());
  for (int x = 0; x < width; x++) {
    const int a = std::min(n, static_cast<int>(from + std::floor(x * per)));
    const int b = std::min(n, std::max(a + 1, static_cast<int>(from + std::floor((x + 1) * per))));
    float lo = 1e9f, hi = -1e9f;
    for (int i = a; i < b; i++) { lo = std::min(lo, data[static_cast<std::size_t>(i)]); hi = std::max(hi, data[static_cast<std::size_t>(i)]); }
    peaks[static_cast<std::size_t>(2 * x)] = lo > 1e8f ? 0 : lo;
    peaks[static_cast<std::size_t>(2 * x + 1)] = hi < -1e8f ? 0 : hi;
  }
  return peaks;
}

const ImU32 kRangeColour = IM_COL32(255, 138, 42, 255);   // the range bars: orange, drawn see-through

// Puts each range in the first row where it fits after the one before, in their numbered order.
std::vector<int> laneOfRanges(const std::vector<std::pair<int, int>>& ranges) {
  std::vector<int> ends, lanes;
  for (const auto& [a, b] : ranges) {
    std::size_t k = 0;
    while (k < ends.size() && ends[k] > a) k++;
    if (k == ends.size()) ends.push_back(0);
    ends[k] = b;
    lanes.push_back(static_cast<int>(k));
  }
  return lanes;
}

// The number of the range with these frames, -1 when there is none.
int rangeNumber(const std::vector<std::pair<int, int>>& ranges, int from, int to) {
  for (std::size_t i = 0; i < ranges.size(); i++) if (ranges[i].first == from && ranges[i].second == to) return static_cast<int>(i);
  return -1;
}

std::string hex4(int frame) {
  char text[16];
  std::snprintf(text, sizeof text, "%04X", frame & 0xffff);
  return text;
}

// What a marker shows for its place, as an Off cell would need it: 0000..FFFF through the sample.
std::string sliceHex(int frame, int frames) {
  return hex4(static_cast<int>(std::lround(static_cast<double>(frame) / std::max(1, frames - 1) * 65535)));
}

// The absolute place as hex: four digits while the sample fits in them, else "hh:hhhh" (the 65536-frame blocks passed, then what is left).
std::string frameHex(int frame, int frames) {
  char text[24];
  if (frames > 65536) std::snprintf(text, sizeof text, "%02X:%04X", frame / 65536, frame % 65536);
  else std::snprintf(text, sizeof text, "%04X", frame);
  return text;
}

// What a marker shows for its place, by the "hex value" setting: relative, absolute or both.
std::string placeHex(int frame, int frames) {
  const std::string& mode = settings().hexMode;
  return mode == "relative" ? sliceHex(frame, frames) : mode == "absolute" ? frameHex(frame, frames) : sliceHex(frame, frames) + " " + frameHex(frame, frames);
}

// Applies `change` to a decoded copy of the sample and commits it as one undoable edit. A refusal (the tool throws) becomes the status.
template <class Change>
bool commit(SampleView& v, Document& document, const std::string& label, bool fold, Change change) {
  try {
    EditableSample s = readSample(document.project().samples[v.selected]);
    change(s);
    document.apply(std::make_unique<SetSample>(v.selected, writeSample(s, document.project().samples[v.selected]), label, fold), fold);
    v.status.clear();
    return true;
  } catch (const std::runtime_error& e) {
    v.status = e.what();
    return false;
  }
}

std::optional<SampleRange> selectionOf(const SampleView& v) {
  if (v.selTo > v.selFrom) return SampleRange{v.selFrom, v.selTo};
  return std::nullopt;
}

void select(SampleView& v, const std::string& id) {
  if (id == v.selected) return;
  v.selected = id;
  v.selFrom = v.selTo = v.head = 0;
  v.activeSlice = -1;
  v.viewFrom = v.viewTo = 0;
}

// The edits: each tool by name, applied to the selection (or all of the sample), then the selection is tidied.
bool runTool(SampleView& v, Document& document, const std::string& tool, const char* label) {
  const std::optional<SampleRange> range = selectionOf(v);
  if (!commit(v, document, label, false, [&](EditableSample& s) { applySampleTool(s, tool, range); })) return false;
  if (tool == "crop" || tool == "cut" || tool == "trimStart") v.selFrom = v.selTo = 0;
  v.head = std::min(v.head, readSample(document.project().samples[v.selected]).frames());
  return true;
}

// What auto-slice would do with the settings now: the hits it finds, and the markers it would add (one on each hit, and one at the start of the
// range when the first hit is well after it). Worked out again only when a setting, the selection or the sample changes.
void updateAutoSlice(SampleView& v, const EditableSample& s, int revision) {
  const bool whole = settings().sliceWhole || v.selTo <= v.selFrom;
  const int from = whole ? 0 : v.selFrom, to = whole ? s.frames() : v.selTo;
  const std::string key = v.selected + ":" + std::to_string(revision) + ":" + std::to_string(settings().sliceSensitivity) + ":" + std::to_string(settings().sliceMinGap) + ":" + std::to_string(from) + ":" + std::to_string(to);
  if (key == v.sliceKey) return;
  v.sliceKey = key;
  OnsetSettings look;
  look.from = from; look.to = to; look.sensitivity = settings().sliceSensitivity / 100.0; look.minGapMs = settings().sliceMinGap;
  v.sliceHits = detectOnsets(s.left, s.right, s.rate, look);
  v.sliceMarks.clear();
  if (!v.sliceHits.empty()) {
    if (v.sliceHits.front() - from > static_cast<int>(std::lround(0.02 * s.rate))) v.sliceMarks.push_back(from);
    v.sliceMarks.insert(v.sliceMarks.end(), v.sliceHits.begin(), v.sliceHits.end());
  }
  v.sliceFrom = from; v.sliceTo = to;
}

void copySelection(SampleView& v, Document& document, bool cut) {
  if (!(v.selTo > v.selFrom)) { v.status = "Select a range first (drag on the waveform), then copy it."; return; }
  try {
    v.clip = copyRange(readSample(document.project().samples[v.selected]), SampleRange{v.selFrom, v.selTo});
    v.status = "Copied " + std::to_string(v.selTo - v.selFrom) + " frames.";
  } catch (const std::runtime_error& e) { v.status = e.what(); return; }
  if (cut) runTool(v, document, "cut", "Cut");
}

void pasteClipAtHead(SampleView& v, Document& document, PasteMode mode) {
  if (v.clip.left.empty()) { v.status = "Nothing copied yet: select a range and press Ctrl+C."; return; }
  const int at = v.head, len = static_cast<int>(v.clip.left.size());
  if (!commit(v, document, mode == PasteMode::Insert ? "Paste" : "Paste over", false, [&](EditableSample& s) { pasteClip(s, at, v.clip, mode); })) return;
  v.selFrom = at; v.selTo = at + len; v.head = at + len;
}

// Plays the sample through the preview, pitched by `note` (the root note plays it at its own rate), from frame `from`.
void audition(SampleView& v, Preview& preview, int note, int from) {
  const EditableSample& s = v.cache;
  if (s.frames() < 2 || from >= s.frames() - 1) return;
  auto clip = std::make_shared<PreviewClip>();
  clip->left.assign(s.left.begin() + from, s.left.end());
  clip->right = s.stereo() ? std::vector<float>(s.right.begin() + from, s.right.end()) : clip->left;
  const double volume = s.number("volume", 1) * s.number("globalVolume", 1), pan = s.number("pan", 0);
  const float gl = static_cast<float>(volume * (pan > 0 ? 1 - pan : 1)), gr = static_cast<float>(volume * (pan < 0 ? 1 + pan : 1));
  for (float& f : clip->left) f *= gl;
  for (float& f : clip->right) f *= gr;
  clip->rate = s.rate * std::pow(2.0, (note - kRootNote) / 12.0);
  preview.start(std::move(clip));
}

}  // namespace

// The recorder in use: the sound card's while that is open, else Wax's own output.
static Recorder& activeRecorder(SampleView& v, Recorder& own) { return v.loopback ? v.loopback->recorder() : own; }

void drainRecording(SampleView& v, Recorder& recorder) {
  Recorder& active = activeRecorder(v, recorder);
  if (active.recording()) active.drain(v.recLeft, v.recRight);
}

namespace {

// Ends the recording: what came in, without the silence at its ends, becomes a new sample ("rec", "rec2", ...), chosen. True when one was made.
bool finishRecording(SampleView& v, Document& document, Recorder& recorder, double rate) {
  recorder.stop();
  recorder.drain(v.recLeft, v.recRight);
  std::vector<float> left = std::move(v.recLeft), right = std::move(v.recRight);
  v.recLeft.clear(); v.recRight.clear();
  const auto loud = [&](std::size_t i) { return std::fabs(left[i]) > 1e-4f || std::fabs(right[i]) > 1e-4f; };
  std::size_t from = 0, to = left.size();
  while (from < to && !loud(from)) from++;
  while (to > from && !loud(to - 1)) to--;
  if (to - from < 2) { v.status = "Nothing was heard: play the song or some notes while recording."; return false; }
  left = std::vector<float>(left.begin() + static_cast<std::ptrdiff_t>(from), left.begin() + static_cast<std::ptrdiff_t>(to));
  right = std::vector<float>(right.begin() + static_cast<std::ptrdiff_t>(from), right.begin() + static_cast<std::ptrdiff_t>(to));
  const bool stereo = left != right;
  const std::string id = uniqueSampleId(document.project().samples, "rec");
  document.apply(std::make_unique<AddSample>(id, encodeSample(rate, left, stereo ? right : std::vector<float>())));
  select(v, id);
  v.scrollList = true;
  char text[96];
  std::snprintf(text, sizeof text, "Recorded %.2f s into \"%s\"%s.", static_cast<double>(left.size()) / rate, id.c_str(), recorder.dropped() ? " (some was lost: the window fell behind)" : "");
  v.status = text;
  return true;
}

}  // namespace

bool drawSampleScreen(SampleView& v, Document& document, Preview& preview, Recorder& recorder, double rate, float scale) {
  bool changed = false;
  const std::vector<std::string> ids = sampleIds(document.project());
  const auto recordButton = [&]() {   // record what you hear (Wax's output or the whole sound card's) into a new sample; again: stop and keep it
    bool made = false;
    Recorder& active = activeRecorder(v, recorder);
    char label[48];
    if (active.recording()) std::snprintf(label, sizeof label, "stop recording %.1f s", static_cast<double>(v.recLeft.size()) / rate);
    else std::snprintf(label, sizeof label, "record what you hear");
    ImGui::PushStyleColor(ImGuiCol_Text, active.recording() ? ImGui::ColorConvertU32ToFloat4(kSliceColour) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
    const bool pressed = textButton(label, active.recording());
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Records what you hear into a new sample (the silence at its ends is cut). Ctrl+R");
    if (!active.recording()) {   // the source, picked before recording
      ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "from");
      ImGui::SameLine();
      if (textButton("wax", !v.recFromCard)) v.recFromCard = false;
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Wax's own output: the song, the keys, the preview");
      ImGui::SameLine();
      if (textButton("sound card", v.recFromCard)) v.recFromCard = true;
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Everything the sound card plays, other programs too (Windows)");
    }
    const ImGuiIO& keys = ImGui::GetIO();
    const bool key = !keys.WantTextInput && keys.KeyCtrl && !keys.KeyShift && !keys.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_R, false);
    if (pressed || key) {
      if (!active.recording()) {
        v.recLeft.clear(); v.recRight.clear();
        if (v.recFromCard) {
          v.loopback = std::make_shared<Loopback>();
          if (v.loopback->start(rate)) v.status = "Recording the sound card: press again to stop.";
          else { v.status = v.loopback->error(); v.loopback.reset(); }
        } else { recorder.start(); v.status = "Recording what you hear: press again to stop."; }
      } else {
        made = finishRecording(v, document, active, rate);
        v.loopback.reset();   // (the sound card is let go)
      }
    }
    return made;
  };
  const ImGuiIO& io = ImGui::GetIO();
  const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(kDimText);
  const std::vector<std::string> slots = sampleSlots(document.project());
  if (v.listSlot < 0) for (std::size_t k = 0; k < slots.size(); k++) if (!slots[k].empty() && slots[k] == v.selected) v.listSlot = static_cast<int>(k);
  v.listSlot = std::clamp(v.listSlot, 0, static_cast<int>(slots.size()) - 1);

  // Three places take the keyboard, as on Impulse Tracker's sample screen: the list, the settings and the waveform. Tab and Shift+Tab
  // go round them (a click on one also picks it); the one with the keys has an accent bar at its top.
  const bool keysFree = !io.WantTextInput && !v.sliceOpen && v.loadSlot < 0 && v.quietFrame != ImGui::GetFrameCount() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);   // (while a slot waits for a file the browser has them)
  if (keysFree && !io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
    v.focus = static_cast<SampleView::Focus>((static_cast<int>(v.focus) + (io.KeyShift ? 2 : 1)) % 3);
    v.typing = -1;
  }
  const auto focusBar = [&](SampleView::Focus zone, float width) {   // the accent bar of the place with the keys
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + width, at.y + 2 * scale), v.focus == zone ? kAccent : dimAlpha(40));
    ImGui::Dummy(ImVec2(width, 4 * scale));
  };

  const auto removeSample = [&]() {   // only when no instrument plays it; the neighbour is chosen next
    const std::vector<std::string> users = instrumentsPlaying(document.project(), v.selected);
    if (!users.empty()) { v.status = "\"" + v.selected + "\" is used by " + users.front() + (users.size() > 1 ? " and others." : "."); return false; }
    const std::string gone = v.selected;
    std::vector<std::unique_ptr<Edit>> parts;
    parts.push_back(pinSlots(slots, gone));   // (the others keep their numbers: the slot it had stays empty)
    parts.push_back(std::make_unique<RemoveSample>(gone));
    document.apply(std::make_unique<Batch>(std::string(), "Remove sample " + gone, std::move(parts)));
    v.selected.clear();
    v.status = "Removed " + gone + ": its slot is free.";
    return true;
  };
  const auto removeSampleAt = [&](const std::string& id) { select(v, id); return removeSample(); };
  const auto startLoad = [&](int slot) {   // an empty slot asks the browser for a file: Enter there loads it into this slot
    v.loadSlot = slot;
    v.listSlot = slot;
    v.focus = SampleView::Focus::List;
    v.status = "Pick a file in the browser (Up/Down, Enter opens a folder or loads the file, Backspace goes up, Esc cancels).";
  };

  // ---- the list: the slots, numbered as the sample column counts them; a sample in each, or an empty one with Load ----
  const float listW = 190 * scale;
  const auto drawList = [&]() {
    bool edited = false;
    ImGui::BeginChild("samplelist", ImVec2(listW, 0), false);
    focusBar(SampleView::Focus::List, listW - 8 * scale);
    const float right = ImGui::GetContentRegionAvail().x;
    for (std::size_t k = 0; k < slots.size(); k++) {
      const std::string& id = slots[k];
      ImGui::PushID(static_cast<int>(k));
      char line[96];
      const bool cursor = static_cast<int>(k) == v.listSlot;
      if (!id.empty()) {
        std::snprintf(line, sizeof line, "%02X %s", static_cast<int>(k + 1), id.c_str());
        if (textButton(line, id == v.selected)) { select(v, id); v.listSlot = static_cast<int>(k); v.focus = SampleView::Focus::List; }
        ImGui::SameLine(right - ImGui::CalcTextSize("x").x - 4 * scale);
        if (textButton("x") && !edited) edited = removeSampleAt(id);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove this sample from its slot (when no instrument plays it)");
      } else {
        std::snprintf(line, sizeof line, "%02X %s", static_cast<int>(k + 1), v.loadSlot == static_cast<int>(k) ? "waiting for a file" : "...");
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (cursor) ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + right, at.y + ImGui::GetTextLineHeight()), dimAlpha(30));
        ImGui::TextColored(v.loadSlot == static_cast<int>(k) ? ImGui::ColorConvertU32ToFloat4(kAccent) : dim, "%s", line);
        ImGui::SameLine(right - ImGui::CalcTextSize("Load").x - 4 * scale);
        if (textButton("Load", v.loadSlot == static_cast<int>(k))) startLoad(static_cast<int>(k));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Load a file into this slot from the browser (Enter in the list does it too)");
      }
      if (cursor && v.scrollList) { ImGui::SetScrollHereY(0.5f); v.scrollList = false; }
      ImGui::PopID();
    }
    ImGui::Spacing();
    if (recordButton()) edited = true;
    ImGui::EndChild();
    return edited;
  };
  // the list's keys: Up/Down (Page Up/Down, Home/End) walk the slots, empty ones too; Enter: a sample's settings, or Load on an empty slot;
  // Delete: the sample out of its slot
  const auto listKeys = [&]() {
    if (!(keysFree && v.focus == SampleView::Focus::List && !io.KeyCtrl && !io.KeyAlt)) return false;
    const int last = static_cast<int>(slots.size()) - 1;
    int next = std::clamp(v.listSlot, 0, last);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) next--;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) next++;
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) next -= 8;
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) next += 8;
    if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) next = 0;
    if (ImGui::IsKeyPressed(ImGuiKey_End, false)) next = last;
    next = std::clamp(next, 0, last);
    if (next != v.listSlot) { v.listSlot = next; v.scrollList = true; if (!slots[static_cast<std::size_t>(next)].empty()) select(v, slots[static_cast<std::size_t>(next)]); }
    const std::string& here = slots[static_cast<std::size_t>(v.listSlot)];
    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
      if (here.empty()) startLoad(v.listSlot); else v.focus = SampleView::Focus::Params;
    }
    if (!io.KeyShift && !here.empty() && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) return removeSampleAt(here);
    return false;
  };

  if (ids.empty()) {   // the empty slots, and beside them how to fill one
    const bool made = drawList();
    ImGui::SameLine();
    ImGui::BeginGroup();
    const bool keyed = listKeys();
    ImGui::TextColored(dim, "No samples yet: Load on a slot picks a file in the browser, or record what you hear.");
    if (!v.status.empty()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarm), "%s", v.status.c_str());
    ImGui::EndGroup();
    return made || keyed;
  }
  if (std::find(ids.begin(), ids.end(), v.selected) == ids.end()) select(v, ids.front());
  if (v.cacheId != v.selected || v.cacheRevision != document.revision()) {   // decode once per change, not once per frame
    v.cache = readSample(document.project().samples[v.selected]);
    v.cacheId = v.selected;
    v.cacheRevision = document.revision();
    v.peaksKey.clear();
    const int n = v.cache.frames();
    v.selTo = std::min(v.selTo, n);
    v.selFrom = std::min(v.selFrom, v.selTo);
    v.head = std::min(v.head, n);
  }
  EditableSample& s = v.cache;
  const int frames = s.frames();
  if (drawList()) return true;
  ImGui::SameLine();
  ImGui::BeginGroup();
  if (listKeys()) { ImGui::EndGroup(); return true; }

  // ---- the settings: one list of fields, walked with Up/Down and changed with Left/Right (Shift and Ctrl: bigger steps), Space flips
  // the loops on and off, Enter types a value (Esc lets it be). The mouse: a click picks a field, a double-click types, the levels drag. ----
  const bool stereo = s.stereo();
  enum Field { kName, kRate, kVolume, kGlobal, kPan, kLoopOn, kLoopStart, kLoopEnd, kLoopFade, kSusOn, kSusStart, kSusEnd, kSusFade, kFields };
  const auto loopKey = [](bool sustain, const char* plain, const char* sus) { return sustain ? sus : plain; };
  const auto frameValue = [&](int field) -> int {
    const bool sus = field >= kSusOn;
    if (field == kRate) return static_cast<int>(s.rate);
    if (field == kLoopStart || field == kSusStart) return static_cast<int>(s.number(loopKey(sus, "loopStart", "susStart")));
    if (field == kLoopEnd || field == kSusEnd) return static_cast<int>(s.number(loopKey(sus, "loopEnd", "susEnd")));
    return static_cast<int>(s.number(loopKey(sus, "loopXfade", "susXfade")));
  };
  const auto setFrames = [&](int field, int value) {   // the loop's points and fades, and the rate, as the spin boxes did
    const bool sus = field >= kSusOn;
    const bool has = s.number(loopKey(sus, "loopEnd", "susEnd")) > 0;
    const int start = static_cast<int>(s.number(loopKey(sus, "loopStart", "susStart"))), end = static_cast<int>(s.number(loopKey(sus, "loopEnd", "susEnd")));
    if (field == kRate) return commit(v, document, "Sample rate", true, [&](EditableSample& e) { e.rate = std::clamp(value, 1000, 384000); });
    if (field == kLoopStart || field == kSusStart)
      return commit(v, document, "Move loop start", true, [&](EditableSample& e) { const int e2 = has ? end : e.frames(); setLoopPoints(e, std::clamp(value, 0, e2 - 2), e2, sus); });
    if (field == kLoopEnd || field == kSusEnd)
      return commit(v, document, "Move loop end", true, [&](EditableSample& e) { if (value < 1) setLoopPoints(e, 0, 0, sus); else setLoopPoints(e, has ? start : 0, std::clamp(value, (has ? start : 0) + 2, e.frames()), sus); });
    return commit(v, document, "Loop crossfade", true, [&](EditableSample& e) {
      const char* key = loopKey(sus, "loopXfade", "susXfade");
      if (value <= 0) e.props.erase(key); else e.props[key] = std::min(value, e.frames());
    });
  };
  const auto toggleLoop = [&](bool sus) {
    const bool has = s.number(loopKey(sus, "loopEnd", "susEnd")) > 0, turnOn = !loopActive(s, sus);
    return commit(v, document, sus ? "Sustain loop" : "Loop", false, [&](EditableSample& e) {
      if (!has) setLoopPoints(e, 0, e.frames(), sus);   // no points yet: loop the whole sample
      e.props[loopKey(sus, "loopOn", "susOn")] = turnOn;
    });
  };
  const auto levelOf = [&](int field) { return field == kVolume ? s.number("volume", 1) : field == kGlobal ? s.number("globalVolume", 1) : s.number("pan", 0); };
  const auto setLevel = [&](int field, double value) {
    const char* key = field == kVolume ? "volume" : field == kGlobal ? "globalVolume" : "pan";
    const double lo = field == kPan ? -1 : 0;
    value = std::round(std::clamp(value, lo, 1.0) * 100) / 100;
    return commit(v, document, std::string("Sample ") + key, true, [&](EditableSample& e) { setSampleLevel(e, key, value); });
  };
  const auto rename = [&](const std::string& wanted0) {
    const std::string wanted = sampleIdFromName(wanted0);
    if (wanted.empty() || wanted == v.selected) return false;
    const std::string next = document.project().samples.contains(wanted) ? uniqueSampleId(document.project().samples, wanted) : wanted;
    document.apply(std::make_unique<RenameSample>(v.selected, next));
    v.selected = v.cacheId = next;
    return true;
  };
  const auto startTyping = [&](int field) {
    v.typing = field;
    v.focus = SampleView::Focus::Params;
    if (field == kName) std::snprintf(v.typed, sizeof v.typed, "%s", v.selected.c_str());
    else if (field == kVolume || field == kGlobal || field == kPan) std::snprintf(v.typed, sizeof v.typed, "%.2f", levelOf(field));
    else std::snprintf(v.typed, sizeof v.typed, "%d", frameValue(field));
    v.typeFocus = true;
  };
  const auto finishTyping = [&]() {
    const int field = v.typing;
    v.typing = -1;
    if (field == kName) return rename(v.typed);
    char* end = nullptr;
    const double value = std::strtod(v.typed, &end);
    if (end == v.typed) { v.status = "Not a number."; return false; }
    if (field == kVolume || field == kGlobal || field == kPan) return setLevel(field, value);
    return setFrames(field, static_cast<int>(std::lround(value)));
  };
  const auto nudge = [&](int field, int dir) {   // Left/Right on a field
    if (field == kLoopOn || field == kSusOn) return toggleLoop(field == kSusOn);
    if (field == kName) return false;
    if (field == kVolume || field == kGlobal || field == kPan) return setLevel(field, levelOf(field) + dir * (io.KeyShift ? 0.1 : 0.01));
    return setFrames(field, frameValue(field) + dir * (io.KeyCtrl ? 1000 : io.KeyShift ? 100 : 1));
  };

  const float fieldW = 200 * scale, labelW = 82 * scale, rowH = ImGui::GetTextLineHeightWithSpacing();
  const auto fieldRow = [&](int field, const char* label, const std::string& shown, ImU32 colour) {
    ImGui::PushID(field);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool current = v.focus == SampleView::Focus::Params && v.field == field;
    if (current) ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x - 3 * scale, at.y), ImVec2(at.x + fieldW, at.y + rowH - 1), dimAlpha(45), 2);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(current ? kText : kDimText), "%s", label);
    ImGui::SameLine(labelW);
    if (v.typing == field) {
      ImGui::SetNextItemWidth(fieldW - labelW - 4 * scale);
      if (v.typeFocus) { ImGui::SetKeyboardFocusHere(); v.typeFocus = false; }
      if (ImGui::InputText("##typed", v.typed, sizeof v.typed, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) changed |= finishTyping();
      else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (!ImGui::IsItemActive() && !v.typeFocus && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsItemHovered())) v.typing = -1;
    } else if (field == kVolume || field == kGlobal || field == kPan) {   // a level: a thin bar to drag along, and the number
      const float barW = fieldW - labelW - 48 * scale, y = at.y + rowH / 2;
      const ImVec2 bar(at.x + labelW, at.y);
      ImGui::InvisibleButton("##bar", ImVec2(barW, rowH - 2));
      const double lo = field == kPan ? -1 : 0, value = levelOf(field);
      if (ImGui::IsItemActive()) {
        const double next = lo + std::clamp((io.MousePos.x - bar.x) / barW, 0.0f, 1.0f) * (1 - lo);
        if (std::abs(next - value) >= 0.005) changed |= setLevel(field, next);
      }
      if (ImGui::IsItemClicked()) { v.focus = SampleView::Focus::Params; v.field = field; }
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const float x0 = bar.x, x1 = bar.x + barW, xv = x0 + static_cast<float>((value - lo) / (1 - lo)) * barW, xz = x0 + static_cast<float>((0 - lo) / (1 - lo)) * barW;
      dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), dimAlpha(90), 1);
      dl->AddRectFilled(ImVec2(std::min(xz, xv), y - 2 * scale), ImVec2(std::max(xz, xv), y + 2 * scale), accentAlpha(90));
      dl->AddLine(ImVec2(xv, at.y + 3 * scale), ImVec2(xv, at.y + rowH - 4 * scale), kAccent, 2);
      ImGui::SameLine(labelW + barW + 6 * scale);
      ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(colour), "%s", shown.c_str());
    } else {
      ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(colour), "%s", shown.c_str());
    }
    if (v.typing != field) {   // the row as a whole: a click picks it, a double-click types into it (a loop's on/off flips)
      ImGui::SetCursorScreenPos(at);
      ImGui::InvisibleButton("##row", ImVec2(field == kVolume || field == kGlobal || field == kPan ? labelW : fieldW, rowH - 1));
      if (ImGui::IsItemClicked()) { v.focus = SampleView::Focus::Params; v.field = field; if (field == kLoopOn || field == kSusOn) changed |= toggleLoop(field == kSusOn); }
      if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && field != kLoopOn && field != kSusOn) startTyping(field);
    }
    ImGui::PopID();
  };
  const auto framesText = [&](int field) {
    const bool sus = field >= kSusOn;
    const bool has = s.number(loopKey(sus, "loopEnd", "susEnd")) > 0;
    if (!has && field != kRate) return std::string("-");
    return std::to_string(frameValue(field));
  };
  const auto levelText = [&](int field) { char t[16]; std::snprintf(t, sizeof t, "%.2f", levelOf(field)); return std::string(t); };

  focusBar(SampleView::Focus::Params, 3 * fieldW + 24 * scale);
  ImGui::BeginGroup();
  fieldRow(kName, "name", v.selected, kText);
  {
    char info[64];
    std::snprintf(info, sizeof info, "%d frames  %.2f s  %s", frames, s.rate > 0 ? frames / s.rate : 0.0, stereo ? "stereo" : "mono");
    ImGui::TextColored(dim, "%s", info);
  }
  fieldRow(kRate, "rate", std::to_string(static_cast<int>(s.rate)), kText);
  fieldRow(kVolume, "volume", levelText(kVolume), kText);
  fieldRow(kGlobal, "global", levelText(kGlobal), kText);
  fieldRow(kPan, "pan", levelText(kPan), kText);
  ImGui::EndGroup();
  ImGui::SameLine(0, 12 * scale);
  for (const bool sus : {false, true}) {
    ImGui::BeginGroup();
    const int base = sus ? kSusOn : kLoopOn;
    const ImU32 colour = sus ? kSusColour : kLoopColour;
    fieldRow(base, sus ? "sustain" : "loop", loopActive(s, sus) ? "on" : "off", loopActive(s, sus) ? colour : kDimText);
    fieldRow(base + 1, "start", framesText(base + 1), colour);
    fieldRow(base + 2, "end", framesText(base + 2), colour);
    fieldRow(base + 3, "xfade", framesText(base + 3), colour);
    ImGui::EndGroup();
    ImGui::SameLine(0, 12 * scale);
  }
  ImGui::NewLine();
  if (keysFree && v.focus == SampleView::Focus::Params && v.typing < 0 && !io.KeyAlt) {
    if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_UpArrow)) v.field = (v.field + kFields - 1) % kFields;
    if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_DownArrow)) v.field = (v.field + 1) % kFields;
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) changed |= nudge(v.field, -1);
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) changed |= nudge(v.field, 1);
    if (!io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Space, false) && (v.field == kLoopOn || v.field == kSusOn)) changed |= toggleLoop(v.field == kSusOn);
    if ((ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) && v.field != kLoopOn && v.field != kSusOn) startTyping(v.field);
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) v.focus = SampleView::Focus::List;
  }

  // ---- the edit tools, and what the display shows (each has its key, in its tooltip) ----
  const struct { const char* label; const char* tool; const char* tip; } tools[] = {
      {"Crop", "crop", "Keep the selection (or the loop region) (Shift+C)"}, {"Cut", "cut", "Remove the selection (Shift+X, Ctrl+X keeps it)"},
      {"Silence", "silence", "Shift+S"}, {"Reverse", "reverse", "Shift+R"}, {"Normalise", "normalise", "Shift+N"},
      {"Fade in", "fadeIn", "Shift+I"}, {"Fade out", "fadeOut", "Shift+O"}, {"Remove DC", "removeDc", "Shift+D"}, {"Bake crossfade", "bakeCrossfade", "Write the loop crossfades into the audio (Shift+B)"},
      {"Trim start", "trimStart", "Take the silence off the start (below -60 dB), keeping a 1 ms fade-in before the sound"}};
  for (std::size_t i = 0; i < sizeof tools / sizeof tools[0]; i++) {
    if (i) ImGui::SameLine(0, 10 * scale);
    if (textButton(tools[i].label)) changed |= runTool(v, document, tools[i].tool, tools[i].label);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tools[i].tip);
  }
  ImGui::SameLine(0, 22 * scale);
  if (textButton("Auto-slice")) v.sliceOpen = true;
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Mark a slice at each hit (Shift+E)");
  ImGui::SameLine(0, 10 * scale);
  if (textButton(v.spectrogram ? "Waveform" : "Spectrogram")) v.spectrogram = !v.spectrogram;
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("F: the other display");
  focusBar(SampleView::Focus::Wave, ImGui::GetContentRegionAvail().x);

  // ---- the waveform ----
  const float statusH = ImGui::GetTextLineHeightWithSpacing();
  // under the waveform: the range strip (a row of bars for each lane they need, and one more to make a new one) and the range table
  const std::vector<std::pair<int, int>> savedRanges = rangesOf(s);
  std::vector<std::pair<int, int>> shownRanges = savedRanges;
  if (v.rangeDrag != 0 && v.rangeMoved) { if (v.rangeIndex >= 0 && v.rangeIndex < static_cast<int>(shownRanges.size())) shownRanges[static_cast<std::size_t>(v.rangeIndex)] = {v.rangeA, v.rangeB}; else shownRanges.emplace_back(v.rangeA, v.rangeB); }
  const std::vector<int> rangeLanes = laneOfRanges(shownRanges);
  int laneCount = 0;
  for (const int l : rangeLanes) laneCount = std::max(laneCount, l + 1);
  const float laneH = 16 * scale, stripH = static_cast<float>(laneCount + 1) * laneH;
  const float tableH = static_cast<float>(std::min(9, static_cast<int>(savedRanges.size()) + 2)) * ImGui::GetTextLineHeightWithSpacing() + 4 * scale;
  const ImVec2 size(std::max(40.0f, ImGui::GetContentRegionAvail().x), std::max(60.0f, ImGui::GetContentRegionAvail().y - statusH - stripH - tableH - 8 * scale));
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton("wave", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
  const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
  const Span span = spanOf(v, frames);
  const auto frameToX = [&](double f) { return origin.x + static_cast<float>((f - span.from) / (span.to - span.from)) * size.x; };
  const auto xToFrame = [&](float x) { return static_cast<int>(std::lround(span.from + std::clamp((x - origin.x) / size.x, 0.0f, 1.0f) * (span.to - span.from))); };
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
  const float mid = origin.y + size.y / 2;
  draw->AddLine(ImVec2(origin.x, mid), ImVec2(origin.x + size.x, mid), dimAlpha(60));

  // the loops, as the drag shows them while it goes on
  struct Region { int start, end; ImU32 colour; bool sustain; };
  Region regions[2];
  for (int k = 0; k < 2; k++) {
    const bool sustain = k == 1;
    regions[k] = {static_cast<int>(s.number(sustain ? "susStart" : "loopStart")), static_cast<int>(s.number(sustain ? "susEnd" : "loopEnd")), sustain ? kSusColour : kLoopColour, sustain};
    if (v.drag != SampleView::Drag::None && v.drag != SampleView::Drag::Select && v.drag != SampleView::Drag::Slice && v.dragSustain == sustain && (v.dragMoved || v.drag != SampleView::Drag::Region)) {
      regions[k].start = v.dragStart;
      regions[k].end = v.dragEnd;
    }
  }
  for (const Region& r : regions) {
    if (r.end <= r.start || (r.sustain ? settings().waveHideSus : settings().waveHideLoop)) continue;   // (hidden in Config)
    const float x0 = frameToX(r.start), x1 = frameToX(r.end);
    const bool on = r.sustain ? loopActive(s, true) : loopActive(s, false);
    draw->AddRectFilled(ImVec2(x0, origin.y), ImVec2(x1, origin.y + size.y), (r.colour & 0x00ffffff) | (static_cast<ImU32>(on ? 45 : 18) << 24));
    // The edges of the region are lines, and they grow thicker with the crossfade: the start's reaches back over the audio that is blended in
    // (the frames before the start), the end's over the last frames of the loop that are blended with it. No crossfade: a thin line each.
    const float fade = static_cast<float>(std::min(s.number(r.sustain ? "susXfade" : "loopXfade"), static_cast<double>(std::min(r.start, r.end - r.start))));
    const float fadeWidth = fade > 0 ? std::max(0.0f, frameToX(r.start) - frameToX(r.start - static_cast<int>(fade))) : 0.0f;
    const float line = 2.0f * scale, thick = std::max(line, fadeWidth);
    const ImU32 edge = (r.colour & 0x00ffffff) | (static_cast<ImU32>(on ? 230 : 90) << 24);
    const ImU32 soft = (r.colour & 0x00ffffff) | (static_cast<ImU32>(on ? 110 : 50) << 24);   // (the crossfade's reach is paler than the line itself)
    draw->AddRectFilled(ImVec2(x0 - (thick - line), origin.y), ImVec2(x0, origin.y + size.y), soft);
    draw->AddRectFilled(ImVec2(x1 - thick, origin.y), ImVec2(x1 - line, origin.y + size.y), soft);
    draw->AddRectFilled(ImVec2(x0, origin.y), ImVec2(x0 + line, origin.y + size.y), edge);
    draw->AddRectFilled(ImVec2(x1 - line, origin.y), ImVec2(x1, origin.y + size.y), edge);
  }
  // the selection: shaded in the theme's text colour (so it shows on light themes too) with a line at each edge
  const auto shade = [&](int from, int to) {
    draw->AddRectFilled(ImVec2(frameToX(from), origin.y), ImVec2(frameToX(to), origin.y + size.y), textAlpha(60));
    draw->AddLine(ImVec2(frameToX(from), origin.y), ImVec2(frameToX(from), origin.y + size.y), textAlpha(170));
    draw->AddLine(ImVec2(frameToX(to), origin.y), ImVec2(frameToX(to), origin.y + size.y), textAlpha(170));
  };
  if (v.selTo > v.selFrom && !settings().waveHideSel) shade(v.selFrom, v.selTo);
  if (v.drag == SampleView::Drag::Select && v.dragMoved) shade(v.dragStart, v.dragEnd);
  if (v.pickTo > v.pickFrom) draw->AddRectFilled(ImVec2(frameToX(v.pickFrom), origin.y), ImVec2(frameToX(v.pickTo), origin.y + size.y), withAlpha(kRangeColour, 40));   // the range picked in the strip

  // the waveform itself, or the spectrogram (one cell per pixel, made again when the view or the size changes)
  const int width = std::max(1, static_cast<int>(size.x));
  const std::string key = v.selected + ":" + std::to_string(v.cacheRevision) + ":" + std::to_string(width) + ":" + std::to_string(static_cast<long long>(span.from)) + ":" + std::to_string(static_cast<long long>(span.to));
  const float half = size.y / 2 - 2;
  if (v.spectrogram) {
    const int height = std::max(1, static_cast<int>(size.y));
    const std::string spectrumKey = key + ":" + std::to_string(height);
    if (v.spectrumKey != spectrumKey || !pixelTexture("spectrogram", nullptr, width, height)) {
      const std::vector<std::uint8_t> cells = computeSpectrogram(s.left, s.right, static_cast<int>(span.from), static_cast<int>(span.to), width, height);
      std::vector<unsigned char> pixels(cells.size() * 4);
      for (std::size_t i = 0; i < cells.size(); i++) { const auto c = spectrogramHeat(cells[i]); std::copy(c.begin(), c.end(), pixels.begin() + static_cast<std::ptrdiff_t>(i * 4)); }
      pixelTexture("spectrogram", pixels.data(), width, height);
      v.spectrumKey = spectrumKey;
    }
    const ImTextureID texture = pixelTexture("spectrogram", nullptr, width, height);
    if (texture) draw->AddImage(texture, origin, ImVec2(origin.x + size.x, origin.y + size.y));
  } else {
    if (v.peaksKey != key) { v.peaks = computePeaks(s.left, width, span.from, span.to); v.peaksKey = key; }
    for (int x = 0; x < width; x++) {
      const float lo = v.peaks[static_cast<std::size_t>(2 * x)], hi = v.peaks[static_cast<std::size_t>(2 * x + 1)];
      const float px = origin.x + x + 0.5f;
      draw->AddLine(ImVec2(px, mid - hi * half), ImVec2(px, std::max(mid - hi * half + 1, mid - lo * half)), accentAlpha(200));
    }
  }
  for (const Region& r : regions) {
    if (r.end <= r.start || (r.sustain ? settings().waveHideSus : settings().waveHideLoop)) continue;
    for (const int f : {r.start, r.end}) draw->AddLine(ImVec2(frameToX(f), origin.y), ImVec2(frameToX(f), origin.y + size.y), r.colour, 1.5f);
  }
  const std::vector<int> savedSlices = sliceMarkers(s);
  if (v.sliceOpen) {   // the markers auto-slice would add, faint, with the range it replaces shaded
    updateAutoSlice(v, s, v.cacheRevision);
    if (settings().sliceReplace) draw->AddRectFilled(ImVec2(frameToX(v.sliceFrom), origin.y), ImVec2(frameToX(v.sliceTo), origin.y + 3), kSliceColour);
    for (const int f : v.sliceMarks) draw->AddLine(ImVec2(frameToX(f), origin.y), ImVec2(frameToX(f), origin.y + size.y), withAlpha(kSliceColour, 130), 1.0f);
  }
  const std::vector<int>& slices = v.drag == SampleView::Drag::Slice ? v.dragSlices : savedSlices;
  for (std::size_t i = 0; i < slices.size(); i++) {
    const float x = frameToX(slices[i]);
    draw->AddLine(ImVec2(x, origin.y), ImVec2(x, origin.y + size.y), kSliceColour, static_cast<int>(i) == v.activeSlice ? 2.5f : 1.0f);
    char label[32];
    std::snprintf(label, sizeof label, "%02X %s", static_cast<int>(i), placeHex(slices[i], frames).c_str());
    draw->AddText(ImVec2(x + 3, origin.y + 1), kSliceColour, label);
  }
  draw->AddLine(ImVec2(frameToX(v.head), origin.y), ImVec2(frameToX(v.head), origin.y + size.y), textAlpha(150));
  draw->PopClipRect();

  // ---- the mouse on the waveform ----
  const auto nearestSlice = [&](float x, float within) {
    int best = -1;
    float distance = within + 1;
    for (std::size_t i = 0; i < savedSlices.size(); i++) if (std::abs(frameToX(savedSlices[i]) - x) < distance) { distance = std::abs(frameToX(savedSlices[i]) - x); best = static_cast<int>(i); }
    return best;
  };
  const auto commitSlices = [&](std::vector<int> next, int focus) {
    if (!commit(v, document, "Slice markers", false, [&](EditableSample& e) { setSliceMarkers(e, next); })) return false;
    const std::vector<int> now = sliceMarkers(readSample(document.project().samples[v.selected]));
    v.activeSlice = focus < 0 ? -1 : static_cast<int>(std::find(now.begin(), now.end(), focus) - now.begin());
    return true;
  };
  const ImVec2 mouse = io.MousePos;
  if (hovered && io.KeyCtrl && io.MouseWheel != 0) {   // Ctrl+wheel zooms about the mouse
    const double at = xToFrame(mouse.x), k = io.MouseWheel > 0 ? 0.5 : 2.0, from = at - (at - span.from) * k;
    setView(v, from, from + (span.to - span.from) * k, frames);
  } else if (hovered && !io.KeyCtrl && io.MouseWheel != 0 && v.viewTo > 0) {   // the wheel moves along a zoomed view
    const double d = -io.MouseWheel * (span.to - span.from) * 0.2;
    setView(v, span.from + d, span.to + d, frames);
  }
  if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0) && v.viewTo > 0) {
    const double d = -io.MouseDelta.x / size.x * (span.to - span.from);
    setView(v, span.from + d, span.to + d, frames);
  }
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && frames > 0) {
    v.rangeKeys = false;
    v.focus = SampleView::Focus::Wave;
    const int f = xToFrame(mouse.x);
    v.dragMoved = false;
    v.dragAnchor = f;
    const auto grabRegion = [&](bool sustain) {
      v.dragSustain = sustain;
      (sustain ? settings().waveHideSus : settings().waveHideLoop) = false;   // working on it shows it
      const int start = static_cast<int>(s.number(sustain ? "susStart" : "loopStart")), end = static_cast<int>(s.number(sustain ? "susEnd" : "loopEnd"));
      v.dragStart = start; v.dragEnd = end;
      if (end > start && std::abs(mouse.x - frameToX(start)) <= kGrab * scale) v.drag = SampleView::Drag::LoopStart;
      else if (end > start && std::abs(mouse.x - frameToX(end)) <= kGrab * scale) v.drag = SampleView::Drag::LoopEnd;
      else v.drag = SampleView::Drag::Region;
    };
    if (io.KeyAlt) {   // a slice marker when one is under the mouse (Alt+click alone makes one), else the loop
      const int at = nearestSlice(mouse.x, kGrab * scale);
      if (at >= 0) { v.drag = SampleView::Drag::Slice; v.dragSlice = at; v.dragSlices = savedSlices; v.activeSlice = at; }
      else { grabRegion(false); v.dragSlice = -1; }
    } else if (io.KeyCtrl) grabRegion(true);
    else { v.drag = SampleView::Drag::Select; v.dragStart = v.dragEnd = f; settings().waveHideSel = false; }
  }
  if (v.drag != SampleView::Drag::None && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    const int f = xToFrame(mouse.x);
    switch (v.drag) {
      case SampleView::Drag::Slice: v.dragSlices[static_cast<std::size_t>(v.dragSlice)] = std::min(f, frames - 1); v.dragMoved = true; break;
      case SampleView::Drag::LoopStart: v.dragStart = std::min(f, v.dragEnd - 2); v.dragMoved = true; break;
      case SampleView::Drag::LoopEnd: v.dragEnd = std::max(f, v.dragStart + 2); v.dragMoved = true; break;
      case SampleView::Drag::Select: if (std::abs(f - v.dragAnchor) >= 1) { v.dragStart = std::min(f, v.dragAnchor); v.dragEnd = std::max(f, v.dragAnchor); v.dragMoved = true; } break;
      case SampleView::Drag::Region: if (std::abs(f - v.dragAnchor) >= 2) { v.dragStart = std::min(f, v.dragAnchor); v.dragEnd = std::max(f, v.dragAnchor); v.dragMoved = true; } break;
      default: break;
    }
  }
  if (v.drag != SampleView::Drag::None && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    const SampleView::Drag kind = v.drag;
    v.drag = SampleView::Drag::None;
    if (kind == SampleView::Drag::Slice) {
      changed |= commitSlices(v.dragSlices, v.dragSlices[static_cast<std::size_t>(v.dragSlice)]);
    } else if (kind == SampleView::Drag::Select) {
      if (v.dragMoved) { v.selFrom = v.dragStart; v.selTo = v.dragEnd; } else v.head = v.dragAnchor;   // a click without a drag places the playhead
    } else if (v.dragMoved) {
      changed |= commit(v, document, v.dragSustain ? "Sustain loop" : "Loop", false, [&](EditableSample& e) { setLoopPoints(e, std::max(0, v.dragStart), v.dragEnd, v.dragSustain); });
    } else if (kind == SampleView::Drag::Region && v.dragSlice == -1) {   // Alt+click without a drag: a slice marker
      const int at = std::min(v.dragAnchor, frames - 1);
      std::vector<int> next = savedSlices;
      next.push_back(at);
      changed |= commitSlices(next, at);
    }
  }
  if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {   // double-click: no selection; with Alt, take a marker or the loop away; with Ctrl, the sustain loop
    if (io.KeyAlt) {
      const int at = nearestSlice(mouse.x, kGrab * 2 * scale);
      if (at >= 0) { std::vector<int> next = savedSlices; next.erase(next.begin() + at); changed |= commitSlices(next, -1); }
      else changed |= commit(v, document, "Loop", false, [&](EditableSample& e) { setLoopPoints(e, 0, 0, false); });
    } else if (io.KeyCtrl) changed |= commit(v, document, "Sustain loop", false, [&](EditableSample& e) { setLoopPoints(e, 0, 0, true); });
    else v.selFrom = v.selTo = 0;
  }
  if (hovered) {
    bool onMarker = false;
    for (const Region& r : regions) if (r.end > r.start && (std::abs(mouse.x - frameToX(r.start)) <= kGrab * scale || std::abs(mouse.x - frameToX(r.end)) <= kGrab * scale)) onMarker = true;
    if (onMarker || (io.KeyAlt && nearestSlice(mouse.x, kGrab * scale) >= 0)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  }

  // ---- the range strip: the ranges as bars under the sound they play, numbered as the range command counts them ----
  {
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + size.y + 2 * scale));
    const ImVec2 so = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("ranges", ImVec2(size.x, stripH));
    const bool overStrip = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(so, ImVec2(so.x + size.x, so.y + stripH), true);
    if (shownRanges.empty()) dl->AddText(ImVec2(so.x + 4 * scale, so.y + 2 * scale), withAlpha(kDimText, 200), "ranges: drag here to make one");
    const int pickedNow = rangeNumber(savedRanges, v.pickFrom, v.pickTo);
    for (std::size_t i = 0; i < shownRanges.size(); i++) {
      const float x0 = frameToX(shownRanges[i].first), x1 = frameToX(shownRanges[i].second), y = so.y + static_cast<float>(rangeLanes[i]) * laneH + 1;
      const bool lit = v.rangeDrag != 0 ? static_cast<int>(i) == v.rangeIndex || (v.rangeIndex < 0 && i + 1 == shownRanges.size() && v.rangeMoved) : static_cast<int>(i) == pickedNow;
      dl->AddRectFilled(ImVec2(x0, y), ImVec2(std::max(x0 + 1, x1), y + laneH - 3 * scale), withAlpha(kRangeColour, lit ? 205 : 105));
      if (x1 - x0 > 30 * scale && v.rangeDrag == 0) { char label[8]; std::snprintf(label, sizeof label, "%04X", static_cast<unsigned>(i)); dl->AddText(ImVec2(std::max(x0, so.x) + 3 * scale, y), ImGui::GetColorU32(ImGuiCol_Text), label); }
    }
    dl->PopClipRect();
    // what is under the mouse: a bar's start end (2), its end end (3), its body (4), or nothing
    const auto hitRange = [&](ImVec2 at, int& index) {
      const int lane = static_cast<int>((at.y - so.y) / laneH);
      int kind = 0;
      index = -1;
      for (std::size_t i = 0; i < savedRanges.size(); i++) {
        if (rangeLanes[i] != lane) continue;
        const float x0 = frameToX(savedRanges[i].first), x1 = frameToX(savedRanges[i].second);
        if (std::abs(at.x - x0) <= kGrab * scale) { index = static_cast<int>(i); return 2; }
        if (std::abs(at.x - x1) <= kGrab * scale && kind < 3) { index = static_cast<int>(i); kind = 3; }
        else if (at.x > x0 && at.x < x1 && kind == 0) { index = static_cast<int>(i); kind = 4; }
      }
      return kind;
    };
    const ImVec2 at = io.MousePos;
    const auto frameAt = [&](float x) { return std::clamp(xToFrame(x), 0, frames); };
    if (overStrip && v.rangeDrag == 0) { int i = -1; const int k = hitRange(at, i); ImGui::SetMouseCursor(k == 2 || k == 3 ? ImGuiMouseCursor_ResizeEW : k == 4 ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_Arrow); }
    if (ImGui::IsItemActivated() && frames > 2) {
      v.rangeKeys = true;
      int i = -1;
      const int k = hitRange(at, i);
      v.rangeMoved = false; v.rangeIndex = i; v.rangeAnchor = frameAt(at.x);
      if (k == 0) v.rangeDrag = 1;
      else { v.rangeDrag = k; v.rangeA = savedRanges[static_cast<std::size_t>(i)].first; v.rangeB = savedRanges[static_cast<std::size_t>(i)].second; v.rangeGrab = v.rangeAnchor - v.rangeA; }
    }
    if (v.rangeDrag != 0 && ImGui::IsItemActive() && io.MouseDelta.x != 0) {
      const int f = frameAt(at.x);
      v.rangeMoved = true;
      if (v.rangeDrag == 1) { v.rangeA = std::min(v.rangeAnchor, f); v.rangeB = std::max(v.rangeAnchor, f); }
      else if (v.rangeDrag == 2) v.rangeA = std::min(f, v.rangeB - 2);
      else if (v.rangeDrag == 3) v.rangeB = std::max(f, v.rangeA + 2);
      else { const int len = v.rangeB - v.rangeA, a = std::clamp(f - v.rangeGrab, 0, frames - len); v.rangeA = a; v.rangeB = a + len; }
    }
    if (v.rangeDrag != 0 && ImGui::IsItemDeactivated()) {
      const int kind = v.rangeDrag;
      v.rangeDrag = 0;
      if (!v.rangeMoved) {   // a click: pick the bar under it, or pick none
        if (v.rangeIndex >= 0) { v.pickFrom = savedRanges[static_cast<std::size_t>(v.rangeIndex)].first; v.pickTo = savedRanges[static_cast<std::size_t>(v.rangeIndex)].second; }
        else v.pickFrom = v.pickTo = -1;
      } else if (!(kind == 1 && v.rangeB - v.rangeA < 2)) {
        std::vector<std::pair<int, int>> next = savedRanges;
        if (v.rangeIndex >= 0) next[static_cast<std::size_t>(v.rangeIndex)] = {v.rangeA, v.rangeB}; else next.emplace_back(v.rangeA, v.rangeB);
        if (commit(v, document, "Ranges", false, [&](EditableSample& e) { setRanges(e, next); })) { changed = true; v.pickFrom = v.rangeA; v.pickTo = v.rangeB; }
      }
      v.rangeMoved = false;
    }
    if (overStrip && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { int i = -1; if (hitRange(at, i) != 0) { v.selFrom = savedRanges[static_cast<std::size_t>(i)].first; v.selTo = savedRanges[static_cast<std::size_t>(i)].second; } }
  }

  // ---- the range table: number, start, end, frames; a click picks, the cross removes ----
  {
    const int digits = std::max(5, static_cast<int>(std::to_string(frames).size()));
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + size.y + stripH + 6 * scale));
    ImGui::BeginChild("rangetable", ImVec2(size.x, tableH), false);
    if (textButton("+ range from selection")) {
      v.rangeKeys = true;
      if (v.selTo - v.selFrom < 2) v.status = "Select some frames on the waveform first.";
      else {
        std::vector<std::pair<int, int>> next = savedRanges;
        next.emplace_back(v.selFrom, v.selTo);
        if (commit(v, document, "Ranges", false, [&](EditableSample& e) { setRanges(e, next); })) { changed = true; v.pickFrom = v.selFrom; v.pickTo = v.selTo; }
      }
    }
    const int pickedNow = rangeNumber(savedRanges, v.pickFrom, v.pickTo);
    int removeAt = -1;
    // a real table: fixed columns, numbers to the right, the cross in a column of its own; no borders
    const float ch = ImGui::CalcTextSize("0").x, numW = ch * static_cast<float>(digits + 1);
    if (ImGui::BeginTable("rangecols", 5, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX)) {
      ImGui::TableSetupColumn("range", ImGuiTableColumnFlags_WidthFixed, ch * 5);
      ImGui::TableSetupColumn("start", ImGuiTableColumnFlags_WidthFixed, numW);
      ImGui::TableSetupColumn("end", ImGuiTableColumnFlags_WidthFixed, numW);
      ImGui::TableSetupColumn("frames", ImGuiTableColumnFlags_WidthFixed, numW);
      ImGui::TableSetupColumn("x", ImGuiTableColumnFlags_WidthFixed, ch * 2);
      const auto right = [&](const std::string& text, ImVec4 colour) {   // a number set to the right of its column
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetColumnWidth() - ImGui::CalcTextSize(text.c_str()).x - ch * 0.5f);
        ImGui::TextColored(colour, "%s", text.c_str());
      };
      const ImVec4 ink = ImGui::GetStyleColorVec4(ImGuiCol_Text);
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0); ImGui::TextColored(dim, "range");
      ImGui::TableSetColumnIndex(1); right("start", dim);
      ImGui::TableSetColumnIndex(2); right("end", dim);
      ImGui::TableSetColumnIndex(3); right("frames", dim);
      for (std::size_t i = 0; i < savedRanges.size(); i++) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();
        if (static_cast<int>(i) == pickedNow) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, withAlpha(kRangeColour, 64));
        ImGui::TableSetColumnIndex(0);
        char number[8];
        std::snprintf(number, sizeof number, "%04X", static_cast<unsigned>(i));
        if (ImGui::Selectable(number, false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick)) {
          v.rangeKeys = true;
          if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { v.selFrom = savedRanges[i].first; v.selTo = savedRanges[i].second; }
          else if (static_cast<int>(i) == pickedNow) v.pickFrom = v.pickTo = -1;
          else { v.pickFrom = savedRanges[i].first; v.pickTo = savedRanges[i].second; }
        }
        char a[16], b[16];
        std::snprintf(a, sizeof a, "%0*d", digits, savedRanges[i].first);
        std::snprintf(b, sizeof b, "%0*d", digits, savedRanges[i].second);
        ImGui::TableSetColumnIndex(1); right(a, ink);
        ImGui::TableSetColumnIndex(2); right(b, ink);
        ImGui::TableSetColumnIndex(3); right(std::to_string(savedRanges[i].second - savedRanges[i].first), ink);
        ImGui::TableSetColumnIndex(4);
        if (textButton("x")) removeAt = static_cast<int>(i);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove this range");
        ImGui::PopID();
      }
      ImGui::EndTable();
    }
    ImGui::EndChild();
    const auto removeRange = [&](int at) {
      std::vector<std::pair<int, int>> next = savedRanges;
      next.erase(next.begin() + at);
      if (commit(v, document, "Ranges", false, [&](EditableSample& e) { setRanges(e, next); })) { changed = true; v.pickFrom = v.pickTo = -1; }
    };
    if (removeAt >= 0) removeAt < static_cast<int>(savedRanges.size()) ? removeRange(removeAt) : void();
    if (v.rangeKeys && !hovered && !io.WantTextInput && pickedNow >= 0 && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))) removeRange(pickedNow);
    if (v.rangeKeys && !io.WantTextInput && v.pickTo > v.pickFrom && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) v.pickFrom = v.pickTo = -1;
  }

  // ---- the keys (the text boxes have the keyboard when one is active) ----
  if (!io.WantTextInput && !v.sliceOpen && v.loadSlot < 0 && v.quietFrame != ImGui::GetFrameCount() && frames > 0) {   // the waveform's own keys, as the web: with the mouse over it, or after a click on it
    const bool overWave = hovered || v.focus == SampleView::Focus::Wave;
    if (overWave && !io.KeyAlt && keysFree) {   // Left/Right: the playhead a frame (Ctrl: a pixel of the view); Shift: the selection grows with it; Home/End: the ends
      const int pixel = std::max(1, static_cast<int>(std::lround((span.to - span.from) / std::max(1.0f, size.x))));
      const int was = v.head;
      if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) v.head = std::max(0, v.head - (io.KeyCtrl ? pixel : 1));
      if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) v.head = std::min(frames - 1, v.head + (io.KeyCtrl ? pixel : 1));
      if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) v.head = 0;
      if (ImGui::IsKeyPressed(ImGuiKey_End, false)) v.head = frames;
      v.head = std::min(v.head, frames);
      if (v.head != was && io.KeyShift) {   // the end that was at the playhead follows it (a fresh selection starts there)
        int a = v.selFrom, b = v.selTo;
        if (b <= a) a = b = was;
        if (was == a) a = v.head; else b = v.head;
        v.selFrom = std::min(a, b); v.selTo = std::max(a, b);
      }
      if (v.head != was && (v.head < span.from || v.head > span.to) && v.viewTo > 0) setView(v, v.head - (span.to - span.from) / 2, v.head + (span.to - span.from) / 2, frames);
      if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_A, false)) { v.selFrom = 0; v.selTo = frames; }
      if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_L, false)) {   // L: the loop on the selection (Shift+L: the sustain loop)
        if (v.selTo - v.selFrom < 2) v.status = "Select the part to loop first (Shift+Left/Right).";
        else changed |= commit(v, document, io.KeyShift ? "Sustain loop" : "Loop", false, [&](EditableSample& e) {
          setLoopPoints(e, v.selFrom, v.selTo, io.KeyShift);
          e.props[io.KeyShift ? "susOn" : "loopOn"] = true;
        });
      }
      if (!io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { if (v.selTo > v.selFrom) v.selFrom = v.selTo = 0; else v.focus = SampleView::Focus::List; }
    }
    if (overWave && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {   // Delete on the waveform: the selected part goes (as Shift+X)
      if (v.selTo > v.selFrom) changed |= runTool(v, document, "cut", "Cut");
      else v.status = "Nothing is selected: drag on the waveform to choose what to delete.";
    }
    if (hovered && (io.KeyAlt || io.KeyCtrl) && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {   // Alt/Ctrl+Space over the waveform: play from the slice marker left of the mouse
      const int at = xToFrame(io.MousePos.x);
      int from = -1, number = -1;
      for (std::size_t i = 0; i < savedSlices.size(); i++) if (savedSlices[i] <= at && savedSlices[i] > from) { from = savedSlices[i]; number = static_cast<int>(i); }
      audition(v, preview, kRootNote, std::max(0, from));
      v.heldKey = ImGuiKey_Space;
      char text[64];
      if (from >= 0) std::snprintf(text, sizeof text, "Playing from slice %02X, frame %d.", number, from); else std::snprintf(text, sizeof text, "No slice marker to the left: playing from the start.");
      v.status = text;
    }
    if (io.KeyShift && !io.KeyCtrl && !io.KeyAlt && !savedSlices.empty() && (ImGui::IsKeyPressed(ImGuiKey_Comma, false) || ImGui::IsKeyPressed(ImGuiKey_Period, false))) {   // < and >: the previous or next slice marker
      const int n = static_cast<int>(savedSlices.size()), next = ImGui::IsKeyPressed(ImGuiKey_Period, false);
      v.activeSlice = std::clamp((v.activeSlice < 0 ? (next ? -1 : n) : v.activeSlice) + (next ? 1 : -1), 0, n - 1);
    }
  }
  if (!io.WantTextInput && !v.sliceOpen) {
    if (io.KeyShift && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_E, false)) v.sliceOpen = true;
    const auto tool = [&](ImGuiKey toolKey, const char* name, const char* label) { if (io.KeyShift && !io.KeyCtrl && ImGui::IsKeyPressed(toolKey, false)) changed |= runTool(v, document, name, label); };
    tool(ImGuiKey_C, "crop", "Crop"); tool(ImGuiKey_T, "crop", "Crop"); tool(ImGuiKey_X, "cut", "Cut"); tool(ImGuiKey_S, "silence", "Silence");
    tool(ImGuiKey_R, "reverse", "Reverse"); tool(ImGuiKey_N, "normalise", "Normalise"); tool(ImGuiKey_I, "fadeIn", "Fade in"); tool(ImGuiKey_O, "fadeOut", "Fade out");
    tool(ImGuiKey_D, "removeDc", "Remove DC"); tool(ImGuiKey_B, "bakeCrossfade", "Bake crossfade");
    if (io.KeyShift && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_M, false)) {   // a slice marker at the start of the selection
      std::vector<int> next = savedSlices;
      const int at = std::min(v.selFrom, frames - 1);
      next.push_back(at);
      changed |= commitSlices(next, at);
    }
    if (io.KeyShift && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_U, false) && !savedSlices.empty()) {   // the marker nearest the selection goes
      const int at = std::min(v.selFrom, frames - 1);
      std::vector<int> next = savedSlices;
      next.erase(std::min_element(next.begin(), next.end(), [&](int a, int b) { return std::abs(a - at) < std::abs(b - at); }));
      changed |= commitSlices(next, -1);
    }
    if (io.KeyShift && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false) && v.selTo > v.selFrom) setView(v, v.selFrom, v.selTo, frames);
    if (io.KeyShift && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) setView(v, span.from - (span.to - span.from) / 2, span.to + (span.to - span.from) / 2, frames);
    if (io.KeyShift && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_W, false)) setView(v, 0, frames, frames);
    if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_C, false)) copySelection(v, document, false);
    if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_X, false)) { copySelection(v, document, true); changed = true; }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false)) { pasteClipAtHead(v, document, io.KeyShift ? PasteMode::Overwrite : PasteMode::Insert); changed = true; }
    if (!io.KeyCtrl && !io.KeyAlt && !io.KeyShift) {
      if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket, false)) { v.octave = std::max(0, v.octave - 1); v.status = "Octave " + std::to_string(v.octave); }
      if (ImGui::IsKeyPressed(ImGuiKey_RightBracket, false)) { v.octave = std::min(9, v.octave + 1); v.status = "Octave " + std::to_string(v.octave); }
      for (const int dir : {-1, 1}) {   // - and + move the current slice marker (Shift: 100 frames, Ctrl: 1000)
        if (!ImGui::IsKeyPressed(dir < 0 ? ImGuiKey_Minus : ImGuiKey_Equal, true) || savedSlices.empty()) continue;
        const std::size_t i = static_cast<std::size_t>(std::clamp(v.activeSlice, 0, static_cast<int>(savedSlices.size()) - 1));
        const int to = std::clamp(savedSlices[i] + dir, 0, frames - 1);
        if (to == savedSlices[i]) continue;
        if (std::find(savedSlices.begin(), savedSlices.end(), to) != savedSlices.end()) { v.status = "Another marker is already there."; continue; }
        std::vector<int> next = savedSlices;
        next[i] = to;
        changed |= commitSlices(next, to);
      }
      if (v.loadSlot < 0 && ImGui::IsKeyPressed(ImGuiKey_Space, false) && !(v.focus == SampleView::Focus::Params && (v.field == 5 || v.field == 9))) { audition(v, preview, kRootNote, v.head); v.heldKey = ImGuiKey_Space; }   // plays at its root note, from the playhead
      for (int i = 0; i < static_cast<int>(sizeof kKeys / sizeof kKeys[0]); i++) {
        if (!ImGui::IsKeyPressed(kKeys[i], false)) continue;
        const int note = std::clamp(12 * (v.octave + 1) + i, 0, 127);
        audition(v, preview, note, 0);
        v.heldKey = kKeys[i];
      }
    }
  }
  if (v.heldKey >= 0 && (!ImGui::IsKeyDown(static_cast<ImGuiKey>(v.heldKey)) || io.WantTextInput)) { preview.stop(); v.heldKey = -1; }

  if (v.sliceOpen && !ImGui::IsPopupOpen("Auto-slice")) ImGui::OpenPopup("Auto-slice");
  if (ImGui::BeginPopupModal("Auto-slice", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
    updateAutoSlice(v, s, v.cacheRevision);
    ImGui::TextColored(dim, "Marks a slice at each hit of the %s.", settings().sliceWhole || v.selTo <= v.selFrom ? "whole sample" : "selection");
    ImGui::SetNextItemWidth(220 * scale);
    bool tuned = ImGui::SliderInt("Sensitivity (%)", &settings().sliceSensitivity, 0, 100);
    ImGui::SetNextItemWidth(220 * scale);
    tuned |= ImGui::SliderInt("Shortest gap (ms)", &settings().sliceMinGap, 5, 500);
    tuned |= app::checkbox("Replace the markers in range", &settings().sliceReplace);
    tuned |= app::checkbox("Operate on the whole sample", &settings().sliceWhole);
    if (tuned) saveSettings();
    const bool whole = settings().sliceWhole || v.selTo <= v.selFrom;
    if (v.sliceHits.empty()) ImGui::TextColored(dim, "No hits found%s: raise the sensitivity or shorten the gap.", whole ? "" : " in the selection");
    else ImGui::Text("%d hits found%s.", static_cast<int>(v.sliceHits.size()), whole ? "" : " in the selection");
    ImGui::Separator();
    if (!v.sliceHits.empty() && textButton("Slice")) {
      std::vector<int> next;
      for (const int f : sliceMarkers(s)) if (!settings().sliceReplace || f < v.sliceFrom || f >= v.sliceTo) next.push_back(f);   // markers outside the range stay
      next.insert(next.end(), v.sliceMarks.begin(), v.sliceMarks.end());
      if (commit(v, document, "Auto-slice", false, [&](EditableSample& e) { setSliceMarkers(e, next); })) {
        changed = true;
        v.activeSlice = -1;
        v.status = "Found " + std::to_string(v.sliceHits.size()) + " onsets: " + std::to_string(sliceMarkers(readSample(document.project().samples[v.selected])).size()) + " slice markers now.";
      }
      v.sliceOpen = false;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine(0, 16 * scale);
    if (textButton("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) { v.sliceOpen = false; ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
  }
  if (!v.status.empty()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarm), "%s", v.status.c_str());
  else helpMark("Waveform: drag to select, Alt+drag a loop, Ctrl+drag the sustain loop, Alt+click a slice marker, Ctrl+wheel to zoom.\nRange strip: drag on an empty part to make a range, drag a bar or its ends to change it, click to pick it, double-click to select its frames, Delete removes the picked one.\nThe sampler plays range xxyy with command F1 xxyy.");
  ImGui::EndGroup();
  return changed;
}

}  // namespace wax::app
