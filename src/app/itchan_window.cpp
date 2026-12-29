#include "app/itchan_window.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>

#include "app/itchan_model.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "project/samples.h"

namespace wax::app {
namespace {

const ImU32 kLoopColour = IM_COL32(130, 215, 255, 255), kSusColour = IM_COL32(255, 216, 107, 255), kTagColour = IM_COL32(255, 158, 192, 255);

const GraphNode* findNode(const Project& project, const std::string& instrumentId, const std::string& nodeId) {
  for (const Instrument& instrument : project.instruments) {
    if (instrument.id != instrumentId) continue;
    for (const GraphNode& node : instrument.graph.nodes) if (node.id == nodeId) return &node;
  }
  return nullptr;
}

const Instrument* findInstrument(const Project& project, const std::string& id) {
  for (const Instrument& instrument : project.instruments) if (instrument.id == id) return &instrument;
  return nullptr;
}

ImVec4 colourOf(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

// The lowest and highest sample of each of `width` columns across frames from to to.
std::vector<float> peaksOf(const std::vector<float>& data, int width, double from, double to) {
  std::vector<float> peaks(static_cast<std::size_t>(2 * width), 0.0f);
  const double span = std::max(1.0, to - from);
  for (int x = 0; x < width; x++) {
    const long a = static_cast<long>(std::floor(from + span * x / width)), b = std::max(a + 1, static_cast<long>(std::floor(from + span * (x + 1) / width)));
    float lo = 0, hi = 0;
    for (long i = std::max(0L, a); i < b && i < static_cast<long>(data.size()); i++) { lo = std::min(lo, data[static_cast<std::size_t>(i)]); hi = std::max(hi, data[static_cast<std::size_t>(i)]); }
    peaks[static_cast<std::size_t>(2 * x)] = lo; peaks[static_cast<std::size_t>(2 * x + 1)] = hi;
  }
  return peaks;
}

std::vector<std::string> slotIds(const Instrument& instrument, const std::string& nodeId) { return sampleSlots(instrument, nodeId); }

// Decodes the bank sample of the slot when the sample or the project has changed.
void loadBank(ItChanWindow& w, const Document& doc, const std::string& id) {
  if (w.cachedId == id && w.cachedRevision == doc.revision()) return;
  w.cachedId = id; w.cachedRevision = doc.revision(); w.haveBank = false; w.peaksKey.clear();
  if (id.empty() || !doc.project().samples.is_object() || !doc.project().samples.contains(id)) return;
  try { w.bank = readSample(doc.project().samples[id]); w.haveBank = w.bank.frames() > 0; } catch (const std::exception&) { w.haveBank = false; }
}

}  // namespace

void showItChan(ItChanWindow& window, const std::string& instrument, const std::string& node) {
  if (window.instrument != instrument || window.node != node) { window.slot = 0; window.cachedId.clear(); }
  window.instrument = instrument; window.node = node; window.open = true; window.dragKind = 0;
}

bool drawItChanWindow(ItChanWindow& w, Document& doc, Engine& engine) {
  if (!w.open) return false;
  const GraphNode* node = findNode(doc.project(), w.instrument, w.node);
  const Instrument* instrument = findInstrument(doc.project(), w.instrument);
  if (!node || !instrument || node->type != "itchan") { w.open = false; return false; }
  const bool it3 = node->data.is_object() && node->data.contains("it3") && node->data["it3"].is_boolean() && node->data["it3"].get<bool>();
  const float scale = ImGui::GetStyle().FontScaleDpi;
  ImGui::SetNextWindowSize(ImVec2(860 * scale, 660 * scale), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowPos(ImVec2(240 * scale, 90 * scale), ImGuiCond_FirstUseEver);
  const std::string title = std::string(it3 ? "IT 3 channel  " : "IT channel  ") + w.instrument + "." + w.node + "###itchan";
  bool changed = false;
  const ImVec4 dim = colourOf(kDimText);
  if (ImGui::Begin(title.c_str(), &w.open, ImGuiWindowFlags_NoSavedSettings)) {
    const std::vector<std::string> ids = slotIds(*instrument, w.node);
    std::vector<std::string> pool;
    if (doc.project().samples.is_object()) for (const auto& [id, sample] : doc.project().samples.items()) if (!isPoolSample(id)) pool.push_back(id);
    w.slot = std::max(0, std::min(w.slot, std::max(0, static_cast<int>(ids.size()) - 1)));

    // ---- the slots: the samples the channel plays, instrument 00 is the first ----
    ImGui::BeginChild("itslots", ImVec2(210 * scale, 0), false);
    std::vector<std::string> newList = ids;
    bool listChanged = false;
    // Add sample (and Remove) at the top, above the slots
    if (!pool.empty() && textButton("Add sample")) { newList.push_back(pool.front()); w.slot = static_cast<int>(newList.size()) - 1; listChanged = true; }
    if (ids.size() > 1) { ImGui::SameLine(0, 10 * scale); if (textButton("Remove")) { newList.erase(newList.begin() + w.slot); listChanged = true; } }
    if (pool.empty()) ImGui::TextColored(dim, "load a sample in the Samples tab");
    ImGui::Separator();
    for (std::size_t i = 0; i < ids.size(); i++) {
      char row[96];
      std::snprintf(row, sizeof row, "%02X  %s##slot%zu", static_cast<unsigned>(i), ids[i].c_str(), i);
      if (ImGui::Selectable(row, static_cast<int>(i) == w.slot)) { w.slot = static_cast<int>(i); w.dragKind = 0; }
    }
    if (ids.empty()) ImGui::TextColored(dim, "no samples yet");
    ImGui::Separator();
    if (!ids.empty()) {   // the chosen slot's sample, from the loaded ones
      ImGui::TextColored(dim, "slot %02X plays", static_cast<unsigned>(w.slot));
      ImGui::SetNextItemWidth(-1);
      if (ImGui::BeginCombo("##slotsample", ids[static_cast<std::size_t>(w.slot)].c_str())) {
        for (const std::string& id : pool) if (ImGui::Selectable(id.c_str(), id == ids[static_cast<std::size_t>(w.slot)])) { newList[static_cast<std::size_t>(w.slot)] = id; listChanged = true; }
        ImGui::EndCombo();
      }
    }
    {   // a faint waveform down this lane's rows in the pattern editor (wave_trace.h); off unless switched on, per node
      bool wave = node->data.is_object() && node->data.contains("patternWave") && node->data["patternWave"].is_boolean() && node->data["patternWave"].get<bool>();
      ImGui::Spacing();
      if (checkbox("wave in pattern", &wave)) { doc.apply(std::make_unique<SetNodeData>(w.instrument, w.node, "patternWave", wave ? Json(true) : Json(), "wave in pattern")); changed = true; }
      ImGui::SameLine();
      helpMark("Draws each note's sample faintly down the rows, where it plays. It follows the notes, Ins, Vol, the instrument's keys and the loops; not the effects.");
    }
    ImGui::EndChild();
    if (listChanged) { doc.apply(std::make_unique<SetNodeSamples>(w.instrument, w.node, newList)); changed = true; }
    ImGui::SameLine();

    // ---- the sample of the slot ----
    ImGui::BeginGroup();
    const std::string bankId = ids.empty() ? std::string() : ids[static_cast<std::size_t>(w.slot)];
    loadBank(w, doc, bankId);
    const Json& data = node->data;
    ImGui::TextColored(dim, "%s", bankId.empty() ? "no sample in this slot" : bankId.c_str());
    if (w.haveBank) {
      ImGui::SameLine(0, 14 * scale);
      if (textButton(w.zoom ? "zoom: stretch" : "zoom: whole", w.zoom)) w.zoom = !w.zoom;
      ImGui::SameLine(0, 10 * scale);
      if (textButton("bank")) { doc.apply(std::make_unique<SetNodeData>(w.instrument, w.node, "smp", itmodel::clearProxy(data, w.slot)["smp"], "IT sample")); changed = true; }
    }
    const float canvasH = 150 * scale, canvasW = std::max(200.0f * scale, ImGui::GetContentRegionAvail().x);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##itwave", ImVec2(canvasW, canvasH));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    std::optional<ScreenInk> ink(std::in_place);
    draw->AddRectFilled(origin, ImVec2(origin.x + canvasW, origin.y + canvasH), themeIsSkin() ? kSheet : withAlpha(kText, 13));
    if (w.haveBank) {
      const int length = w.bank.frames();
      const itmodel::Range range = itmodel::rangeOf(data, w.slot, length);
      const itmodel::Loops loops = itmodel::loopsOf(w.bank, data, w.slot);
      const float pad = 6 * scale, width = canvasW - 2 * pad;
      double from = 0, to = length;
      if (w.zoom) { const double span = range.end - range.start; from = std::max(0.0, range.start - span * 0.05); to = std::min<double>(length, range.end + span * 0.05); }
      const auto xOf = [&](double frame) { return origin.x + pad + static_cast<float>((frame - from) / (to - from)) * width; };
      const auto frameOf = [&](float x) { return from + (std::max(origin.x + pad, std::min(origin.x + pad + width, x)) - origin.x - pad) / width * (to - from); };
      const float mid = origin.y + canvasH / 2, tall = canvasH / 2 - 14 * scale;
      const int columns = std::max(1, static_cast<int>(width));
      const std::string key = bankId + "|" + std::to_string(w.cachedRevision) + "|" + std::to_string(columns) + "|" + std::to_string(static_cast<long>(from)) + "|" + std::to_string(static_cast<long>(to));
      if (w.peaksKey != key) { w.peaks = peaksOf(w.bank.left, columns, from, to); w.peaksKey = key; }
      for (int x = 0; x < columns; x++) {
        const float lo = w.peaks[static_cast<std::size_t>(2 * x)], hi = w.peaks[static_cast<std::size_t>(2 * x + 1)];
        const float px = origin.x + pad + x + 0.5f;
        draw->AddLine(ImVec2(px, mid - hi * tall), ImVec2(px, std::max(mid - hi * tall + 1, mid - lo * tall)), withAlpha(kText, 217));
      }
      // the part of the sample that is not played is dimmed
      const ImU32 shade = IM_COL32(0, 0, 0, 115);
      draw->AddRectFilled(ImVec2(origin.x + pad, origin.y), ImVec2(std::max(origin.x + pad, xOf(range.start)), origin.y + canvasH), shade);
      draw->AddRectFilled(ImVec2(std::min(origin.x + pad + width, xOf(range.end)), origin.y), ImVec2(origin.x + pad + width, origin.y + canvasH), shade);
      const auto band = [&](const itmodel::LoopInfo& info, ImU32 colour, float lane) {
        if (!info.active) return;
        draw->AddRectFilled(ImVec2(xOf(info.start), origin.y + lane), ImVec2(xOf(info.end), origin.y + lane + 10 * scale), withAlpha(colour, 41));
        for (const double frame : {info.start, info.end}) draw->AddRectFilled(ImVec2(std::round(xOf(frame)) - 1, origin.y), ImVec2(std::round(xOf(frame)) + 1, origin.y + canvasH), colour);
        if (info.xfade > 0) {
          for (const double frame : {info.start, info.end}) {
            const float x0 = xOf(frame - info.xfade), x1 = xOf(frame);
            draw->AddRectFilled(ImVec2(x0, origin.y), ImVec2(std::max(x0 + 2, x1), origin.y + canvasH), withAlpha(colour, 89));
            draw->AddRectFilled(ImVec2(x0, origin.y + lane + 10 * scale), ImVec2(std::max(x0 + 2, x1), origin.y + lane + 13 * scale), withAlpha(colour, 230));
          }
        }
      };
      band(loops.loop, kLoopColour, 1 * scale); band(loops.sus, kSusColour, 14 * scale);
      for (const double frame : {static_cast<double>(range.start), static_cast<double>(range.end)}) draw->AddRectFilled(ImVec2(std::round(xOf(frame)) - 1, origin.y), ImVec2(std::round(xOf(frame)) + 1, origin.y + canvasH), withAlpha(kText, 255));
      char tag[64];
      if (range.start != 0 || range.end != length) std::snprintf(tag, sizeof tag, "%d-%d of %d", range.start, range.end, length); else std::snprintf(tag, sizeof tag, "whole, %d frames", length);
      const ImVec2 tagSize = ImGui::CalcTextSize(tag);
      draw->AddText(ImVec2(origin.x + canvasW - pad - tagSize.x, origin.y + canvasH - 14 * scale), withAlpha(kTagColour, 191), tag);

      // the playheads of the notes sounding from this slot, each its own colour; the marker's height is the volume the note has now
      if (const std::shared_ptr<PlayheadProbe> probe = engine.runtime().playheads(w.instrument, w.node)) {
        probe->watch();
        for (const PlayheadVoice& head : probe->read()) {
          if (head.slot != w.slot || head.frame < from || head.frame > to) continue;
          const float x = std::round(xOf(head.frame));
          const float level = std::max(0.0f, std::min(1.0f, head.level)), topY = origin.y + canvasH - std::max(2.0f * scale, level * canvasH);
          float r = 0, g = 0, b = 0;
          ImGui::ColorConvertHSVtoRGB(std::fmod(head.uid * 137.508f, 360.0f) / 360.0f, 0.62f, 0.98f, r, g, b);   // the golden angle round the hue wheel: far from the colour before it
          const ImU32 colour = IM_COL32(static_cast<int>(r * 255), static_cast<int>(g * 255), static_cast<int>(b * 255), 255);
          draw->AddRectFilled(ImVec2(x, origin.y), ImVec2(x + 1, origin.y + canvasH), withAlpha(colour, 64));
          draw->AddRectFilled(ImVec2(x - 1, topY), ImVec2(x + 1, origin.y + canvasH), colour);
          draw->AddTriangleFilled(ImVec2(x - 5 * scale, topY), ImVec2(x + 5 * scale, topY), ImVec2(x, topY + 7 * scale), colour);
        }
      }

      ink.reset();

      // the mouse
      const float grab = 7 * scale;
      const ImVec2 mouse = ImGui::GetIO().MousePos;
      const auto apply = [&](const Json& next) {
        doc.apply(std::make_unique<SetNodeData>(w.instrument, w.node, "smp", next["smp"], "IT sample"), w.dragStepped);
        w.dragStepped = true; changed = true;
      };
      if (ImGui::IsItemActivated()) {   // a press: which handle is under it
        struct Handle { int kind; std::string which; bool start; double frame; };
        std::vector<Handle> handles = {{1, "", true, static_cast<double>(range.start)}, {1, "", false, static_cast<double>(range.end)}};
        if (loops.loop.active) { handles.push_back({2, "loop", true, loops.loop.start}); handles.push_back({2, "loop", false, loops.loop.end}); }
        if (loops.sus.active) { handles.push_back({2, "sus", true, loops.sus.start}); handles.push_back({2, "sus", false, loops.sus.end}); }
        const Handle* best = nullptr;
        for (const Handle& h : handles) {   // loop markers win over the stretch's edges when they are on top of each other
          const float d = std::abs(xOf(h.frame) - mouse.x);
          if (d > grab) continue;
          if (!best || (best->kind == 1 && h.kind == 2) || (best->kind == h.kind && d < std::abs(xOf(best->frame) - mouse.x))) best = &h;
        }
        w.dragKind = 0; w.dragStepped = false;
        if (best) { w.dragKind = best->kind; w.dragWhich = best->which; w.dragStart = best->start; }
        if (!best) {   // a press on a loop's own band takes the whole loop
          const float y = mouse.y - origin.y;
          for (const auto& [which, info, lane] : {std::tuple<const char*, const itmodel::LoopInfo&, float>{"loop", loops.loop, 1 * scale}, {"sus", loops.sus, 14 * scale}}) {
            if (info.active && y >= lane && y <= lane + 10 * scale && mouse.x > xOf(info.start) && mouse.x < xOf(info.end)) { w.dragKind = 3; w.dragWhich = which; w.grab = frameOf(mouse.x) - info.start; break; }
          }
        }
        if (!w.dragKind) { w.dragKind = 4; w.dragWhich = ImGui::GetIO().KeyShift ? "sus" : "loop"; w.madeFrom = frameOf(mouse.x); }
      }
      if (w.dragKind && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const double frame = frameOf(mouse.x);
        if (w.dragKind == 1) { if (ImGui::GetIO().MouseDelta.x != 0 || !w.dragStepped) apply(itmodel::moveRangeEdge(data, w.slot, w.dragStart ? "start" : "end", frame, length)); }
        else if (w.dragKind == 2) { itmodel::LoopChange c; c.on = true; (w.dragStart ? c.start : c.end) = frame; if (ImGui::GetIO().MouseDelta.x != 0) apply(itmodel::setLoop(data, w.slot, w.dragWhich, w.bank, c)); }
        else if (w.dragKind == 3) { if (ImGui::GetIO().MouseDelta.x != 0) apply(itmodel::moveLoop(data, w.slot, w.dragWhich, w.bank, frame - w.grab)); }
        else if (w.dragKind == 4 && std::abs(frame - w.madeFrom) > 0) { itmodel::LoopChange c; c.on = true; c.start = std::min(w.madeFrom, frame); c.end = std::max(w.madeFrom, frame) + 2; apply(itmodel::setLoop(data, w.slot, w.dragWhich, w.bank, c)); }
      }
      if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { w.dragKind = 0; w.dragStepped = false; }

      // ---- the loops: on, where, ping-pong, the crossfade (IT 3) ----
      const auto loopRow = [&](const char* label, const char* which, const itmodel::LoopInfo& info, ImU32 colour) {
        ImGui::PushID(which);
        ImGui::PushStyleColor(ImGuiCol_Text, colourOf(colour));
        bool on = info.on;
        if (checkbox(label, &on)) { itmodel::LoopChange c; c.on = on; doc.apply(std::make_unique<SetNodeData>(w.instrument, w.node, "smp", itmodel::setLoop(data, w.slot, which, w.bank, c)["smp"], "IT loop")); changed = true; }
        ImGui::SameLine(110 * scale);
        if (info.active) ImGui::Text("%06d .. %06d", static_cast<int>(info.start), static_cast<int>(info.end));
        else ImGui::TextUnformatted(info.on && info.exists && !info.inside ? "outside the stretch" : "...... .. ......");
        ImGui::PopStyleColor();
        ImGui::SameLine(300 * scale);
        bool ping = info.pingpong;
        if (checkbox("ping", &ping)) { itmodel::LoopChange c; c.pingpong = ping; doc.apply(std::make_unique<SetNodeData>(w.instrument, w.node, "smp", itmodel::setLoop(data, w.slot, which, w.bank, c)["smp"], "IT loop")); changed = true; }
        if (it3) {
          ImGui::SameLine(0, 14 * scale);
          ImGui::SetNextItemWidth(70 * scale);
          int xf = static_cast<int>(info.xfade);
          if (ImGui::DragInt("xf", &xf, 1.0f + static_cast<float>(info.end - info.start) / 400.0f, 0, 1 << 20)) {
            itmodel::LoopChange c; c.xfade = xf;
            doc.apply(std::make_unique<SetNodeData>(w.instrument, w.node, "smp", itmodel::setLoop(data, w.slot, which, w.bank, c)["smp"], "IT crossfade"), ImGui::IsItemActive() && w.dragStepped);
            w.dragStepped = true; changed = true;
          }
          if (ImGui::IsItemDeactivated()) w.dragStepped = false;
        }
        ImGui::PopID();
      };
      loopRow("loop", "loop", loops.loop, writingInk(kLoopColour));
      loopRow("sustain", "sus", loops.sus, writingInk(kSusColour));
      if (it3) {   // how the width of the sustain loop follows the pitch of the note
        const itmodel::LoopInfo& sus = loops.sus;
        static const char* kModes[] = {"constant", "centre", "left", "right"};
        static const char* kKeys[] = {"", "center", "left", "right"};
        int mode = 0;
        for (int i = 0; i < 4; i++) if (sus.trackMode == kKeys[i]) mode = i;
        ImGui::TextColored(colourOf(writingInk(kSusColour)), "sustain pitch");
        ImGui::SameLine(0, 10 * scale);
        ImGui::SetNextItemWidth(100 * scale);
        bool pitchChanged = false;
        if (ImGui::Combo("##tmode", &mode, kModes, 4)) pitchChanged = true;
        ImGui::SameLine(0, 10 * scale);
        ImGui::BeginDisabled(mode == 0);
        float amount = static_cast<float>(sus.trackAmount);
        ImGui::SetNextItemWidth(120 * scale);
        if (ImGui::SliderFloat("##tamount", &amount, -2.0f, 2.0f, "%.2f oct")) pitchChanged = true;
        ImGui::EndDisabled();
        if (pitchChanged) {
          itmodel::LoopChange c; c.setTrack = true; c.trackMode = kKeys[mode]; c.trackAmount = std::round(amount * 20) / 20;
          doc.apply(std::make_unique<SetNodeData>(w.instrument, w.node, "smp", itmodel::setLoop(data, w.slot, "sus", w.bank, c)["smp"], "IT sustain pitch"), ImGui::IsItemActive() && w.dragStepped);
          w.dragStepped = ImGui::IsItemActive(); changed = true;
        }
      }
      ImGui::SameLine();
      helpMark("Drag a dark edge: play a stretch.\nDrag a marker or a band: move a loop.\nDrag across the wave: make a loop (Shift: sustain).");
    } else if (!bankId.empty()) ImGui::TextColored(dim, "this sample cannot be read");
    ink.reset();
    sunkenEdge(draw, origin, ImVec2(origin.x + canvasW, origin.y + canvasH));

    // ---- the instrument side: the instrument, its note actions and its envelopes ----
    ImGui::Separator();
    const auto liveData = [&]() -> Json { const GraphNode* now = findNode(doc.project(), w.instrument, w.node); return now ? now->data : Json::object(); };
    const auto applyIns = [&](const Json& next, const char* what, bool fold) {
      doc.apply(std::make_unique<SetNodeData>(w.instrument, w.node, "ins", next["ins"], what), fold);
      changed = true;
    };
    const Json& nowData = node->data;
    const bool hasIns = nowData.is_object() && nowData.contains("ins") && nowData["ins"].is_array() && !nowData["ins"].empty();
    if (!hasIns) {
      ImGui::TextColored(dim, "a note plays the sample with its number");
      ImGui::SameLine(0, 14 * scale);
      if (textButton("Use instruments")) { Json next = nowData.is_object() ? nowData : Json::object(); next["ins"] = itmodel::instrumentsFor(static_cast<int>(ids.size())); applyIns(next, "IT instruments", false); }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Make an instrument for each sample, so notes can have envelopes, keymaps and note actions. Nothing sounds different until you edit one.");
    } else {
      const Json& list = nowData["ins"];
      w.insIndex = std::max(0, std::min(w.insIndex, static_cast<int>(list.size()) - 1));
      const Json one = list[static_cast<std::size_t>(w.insIndex)].is_object() ? list[static_cast<std::size_t>(w.insIndex)] : itmodel::newInstrument(0);
      const auto patchIns = [&](const Json& patch, const char* what = "IT instrument", bool fold = false) { applyIns(itmodel::withInstrument(liveData(), w.insIndex, patch), what, fold); };
      const auto number = [&](const char* key, int fallback) { return one.contains(key) && one[key].is_number() ? one[key].get<int>() : fallback; };
      char label[16];
      std::snprintf(label, sizeof label, "%02X", static_cast<unsigned>(w.insIndex + 1));
      ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("ins"); ImGui::SameLine(0, 6 * scale);
      ImGui::SetNextItemWidth(56 * scale);
      if (ImGui::BeginCombo("##ins", label)) {
        for (int i = 0; i < static_cast<int>(list.size()); i++) { char t[16]; std::snprintf(t, sizeof t, "%02X", static_cast<unsigned>(i + 1)); if (ImGui::Selectable(t, i == w.insIndex)) { w.insIndex = i; w.pending = -1; } }
        ImGui::EndCombo();
      }
      ImGui::SameLine(0, 6 * scale);
      if (textButton("+")) {   // one more instrument, playing the chosen slot
        const int fresh = static_cast<int>(list.size());
        applyIns(itmodel::withInstrument(liveData(), fresh, itmodel::newInstrument(std::max(0, std::min(w.slot, static_cast<int>(ids.size()) - 1)))), "IT instrument", false);
        w.insIndex = fresh; w.pending = -1;
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add an instrument");
      ImGui::SameLine(0, 14 * scale);
      ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("fade"); ImGui::SameLine(0, 6 * scale);
      ImGui::SetNextItemWidth(70 * scale);
      int fade = number("fade", itmodel::kDefaultFade);
      if (ImGui::DragInt("##fade", &fade, 0.5f, 0, 8192)) patchIns({{"fade", fade}}, "IT fadeout", ImGui::IsItemActive() && w.envStepped);
      if (ImGui::IsItemActive()) w.envStepped = true; else if (ImGui::IsItemDeactivated()) w.envStepped = false;
      ImGui::SameLine(0, 14 * scale);
      ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("plays"); ImGui::SameLine(0, 6 * scale);
      int playsSlot = 0;
      if (one.contains("map") && one["map"].is_array() && one["map"].size() > 60 && one["map"][60].is_number()) playsSlot = one["map"][60].get<int>();
      std::string playsText;
      { char t[96]; std::snprintf(t, sizeof t, "%02X %s", static_cast<unsigned>(playsSlot), playsSlot >= 0 && playsSlot < static_cast<int>(ids.size()) ? ids[static_cast<std::size_t>(playsSlot)].c_str() : ""); playsText = t; }
      ImGui::SetNextItemWidth(170 * scale);
      if (ImGui::BeginCombo("##plays", playsText.c_str())) {
        for (int i = 0; i < static_cast<int>(ids.size()); i++) {
          char t[96]; std::snprintf(t, sizeof t, "%02X %s", static_cast<unsigned>(i), ids[static_cast<std::size_t>(i)].c_str());
          if (ImGui::Selectable(t, i == playsSlot)) { Json map = Json::array(); for (int k = 0; k < 120; k++) map.push_back(i); patchIns({{"map", map}}, "IT keymap"); }
        }
        ImGui::EndCombo();
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("The sample every key plays (a keymap with several samples comes from an imported file)");
      // the note action: what happens to a note still playing when a new one starts, and the duplicate check
      static const char* kNna[] = {"cut", "cont", "off", "fade"};
      static const char* kDct[] = {"off", "note", "smpl", "inst"};
      static const char* kDca[] = {"cut", "off", "fade"};
      const auto choice = [&](const char* name, const char* key, const char* const* names, int count, float width) {
        int v = std::max(0, std::min(count - 1, number(key, 0)));
        ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(name); ImGui::SameLine(0, 6 * scale);
        ImGui::SetNextItemWidth(width * scale);
        const std::string id = std::string("##") + key;
        if (ImGui::BeginCombo(id.c_str(), names[v])) {
          for (int i = 0; i < count; i++) if (ImGui::Selectable(names[i], i == v)) patchIns({{key, i}}, "IT note action");
          ImGui::EndCombo();
        }
      };
      choice("new", "nna", kNna, 4, 70); ImGui::SameLine(0, 14 * scale);
      choice("dup", "dct", kDct, 4, 70); ImGui::SameLine(0, 6 * scale);
      choice("->", "dca", kDca, 3, 70); ImGui::SameLine(0, 14 * scale);
      bool filter = one.contains("filter") && one["filter"].is_boolean() && one["filter"].get<bool>();
      if (checkbox("pitch moves filter", &filter)) patchIns({{"filter", filter}}, "IT filter envelope");

      // the envelopes as a list: a box to switch each on, how many points, its loop and sustain; the chosen row is the one drawn below
      static const char* kKinds[] = {"vol", "pan2", "pit"};
      static const char* kNames[] = {"Volume", "Panning", "Pitch"};
      static const ImU32 kOverlay[] = {IM_COL32(255, 255, 255, 255), IM_COL32(255, 158, 192, 255), IM_COL32(143, 255, 208, 255)};
      const auto envOf = [&](int kind) -> const Json* { return one.contains(kKinds[kind]) && one[kKinds[kind]].is_object() ? &one[kKinds[kind]] : nullptr; };
      const auto rangeText = [](const Json* e, const char* from, const char* to) -> std::string {
        if (!e || !(*e).contains(from) || !(*e)[from].is_number() || (*e)[from].get<int>() < 0 || (*e)[to].get<int>() < 0) return ".";
        const Json& pts = (*e)["pts"];
        const std::size_t a = static_cast<std::size_t>((*e)[from].get<int>()) * 2, b = static_cast<std::size_t>((*e)[to].get<int>()) * 2;
        if (a >= pts.size() || b >= pts.size()) return ".";
        return std::to_string(pts[a].get<int>()) + ".." + std::to_string(pts[b].get<int>());
      };
      for (int kind = 0; kind < 3; kind++) {
        const Json* e = envOf(kind);
        ImGui::PushID(kind);
        bool on = e != nullptr;
        if (checkbox("##on", &on)) { w.envKind = kind; w.pending = -1; patchIns({{kKinds[kind], on ? itmodel::newEnvelope(kKinds[kind]) : Json()}}, "IT envelope"); }
        ImGui::SameLine(0, 6 * scale);
        if (ImGui::Selectable(kNames[kind], w.envKind == kind, 0, ImVec2(70 * scale, 0))) { w.envKind = kind; w.pending = -1; }
        ImGui::SameLine(0, 10 * scale);
        ImGui::TextColored(on ? colourOf(kText) : dim, "%s pts", e ? std::to_string((*e)["pts"].size() / 2).c_str() : ".");
        ImGui::SameLine(0, 14 * scale);
        ImGui::TextColored(colourOf(writingInk(kLoopColour)), "loop %s", rangeText(e, "ls", "le").c_str());
        ImGui::SameLine(0, 14 * scale);
        ImGui::TextColored(colourOf(writingInk(kSusColour)), "sust %s", rangeText(e, "ss", "se").c_str());
        ImGui::PopID();
      }
      const Json* env = envOf(w.envKind);
      static const char* kModeNames[] = {"Point", "Loop", "Sust"};
      ImGui::AlignTextToFramePadding(); ImGui::TextColored(dim, "edit"); ImGui::SameLine(0, 8 * scale);
      for (int m = 0; m < 3; m++) { if (textButton(kModeNames[m], w.markMode == m)) { w.markMode = m; w.pending = -1; } if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", m == 0 ? "Click for a point, drag to move, double-click to remove" : "Click two points to mark the range"); ImGui::SameLine(0, 8 * scale); }
      if (env) {   // how fast the note travels through the envelope: 1 is IT's own speed
        float logRate = std::log2(static_cast<float>(env->contains("rate") && (*env)["rate"].is_number() ? (*env)["rate"].get<double>() : 1.0));
        ImGui::SameLine(0, 10 * scale);
        ImGui::SetNextItemWidth(150 * scale);
        char fmt[32];
        std::snprintf(fmt, sizeof fmt, "rate %.2fx", std::pow(2.0f, logRate));
        if (ImGui::SliderFloat("##rate", &logRate, -3.0f, 3.0f, fmt)) {
          const double rate = std::abs(logRate) < 0.025f ? 1.0 : std::pow(2.0, std::round(logRate * 20.0f) / 20.0);
          Json changedEnv = *env; changedEnv["rate"] = rate;
          patchIns({{kKinds[w.envKind], changedEnv}}, "IT envelope rate", ImGui::IsItemActive() && w.envStepped);
          w.envStepped = ImGui::IsItemActive();
        } else if (ImGui::IsItemDeactivated()) w.envStepped = false;
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { Json reset = *env; reset["rate"] = 1.0; patchIns({{kKinds[w.envKind], reset}}, "IT envelope rate"); }
      }
      // the envelope graph
      const float graphH = 162 * scale, graphW = std::max(200.0f * scale, ImGui::GetContentRegionAvail().x);
      const ImVec2 eo = ImGui::GetCursorScreenPos();
      ImGui::InvisibleButton("##itenv", ImVec2(graphW, graphH));
      const float pl = 6 * scale, top = 14 * scale, bottom = 30 * scale, ew = graphW - 2 * pl, tall = graphH - top - bottom;
      ImDrawList* dl = ImGui::GetWindowDrawList();
      std::optional<ScreenInk> ink(std::in_place);
      dl->AddRectFilled(eo, ImVec2(eo.x + graphW, eo.y + graphH), themeIsSkin() ? kSheet : withAlpha(kText, 13));
      sunkenEdge(dl, eo, ImVec2(eo.x + graphW, eo.y + graphH));
      int span = 64;
      for (int k = 0; k < 3; k++) if (const Json* e = envOf(k)) { const Json& p = (*e)["pts"]; if (p.size() >= 2) span = std::max(span, static_cast<int>(std::ceil(p[p.size() - 2].get<int>() * 1.15))); }
      if (w.heldPoint >= 0 && w.heldSpan > 0) span = w.heldSpan;
      const auto X = [&](double tick) { return eo.x + pl + static_cast<float>(tick / span) * ew; };
      const auto Y = [&](double v) { return eo.y + graphH - bottom - static_cast<float>(v / 64.0) * tall; };
      const auto tickAt = [&](float x) { return (std::max(eo.x + pl, std::min(eo.x + pl + ew, x)) - eo.x - pl) / ew * span; };
      const auto valueAt = [&](float y) { return (eo.y + graphH - bottom - y) / tall * 64.0; };
      dl->AddText(ImVec2(eo.x + pl, eo.y + 1 * scale), withAlpha(kText, 165), std::string(kNames[w.envKind]).append(w.envKind == 2 && filter ? " (filter cutoff)" : "").c_str());
      static const int kSteps[] = {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192};
      const float perTick = ew / static_cast<float>(span);
      int minor = kSteps[13], major = kSteps[13];
      for (int s : kSteps) if (s * perTick >= 7 * scale) { minor = s; break; }
      for (int s : kSteps) if (s * perTick >= 46 * scale) { major = s; break; }
      for (int t = 0; t <= span; t += minor) dl->AddLine(ImVec2(std::round(X(t)), eo.y + top), ImVec2(std::round(X(t)), eo.y + graphH - bottom), withAlpha(kText, 18));
      // under each labelled tick, the time it is at (the song's tempo and the envelope's rate): milliseconds while the picture is short
      const Song& song = doc.project().song;
      const double tickMs = 60000 / (song.bpm * song.ticksPerBeat), rate = env && env->contains("rate") ? std::max(0.05, (*env)["rate"].get<double>()) : 1.0;
      const bool inMs = span / rate * tickMs < 2000;
      const auto clockText = [&](double ms) {
        char text[24];
        if (inMs) std::snprintf(text, sizeof text, "%dms", static_cast<int>(std::round(ms)));
        else std::snprintf(text, sizeof text, ms < 10000 ? "%.2fs" : "%.1fs", ms / 1000);
        return std::string(text);
      };
      for (int t = 0; t <= span; t += major) {
        dl->AddLine(ImVec2(std::round(X(t)), eo.y + top), ImVec2(std::round(X(t)), eo.y + graphH - bottom + 4 * scale), withAlpha(kText, 41));
        if (X(t) >= eo.x + graphW - 34 * scale) break;
        dl->AddText(ImVec2(X(t) + 2 * scale, eo.y + graphH - bottom + 4 * scale), withAlpha(kText, 150), std::to_string(t).c_str());
        dl->AddText(ImVec2(X(t) + 2 * scale, eo.y + graphH - bottom + 15 * scale), withAlpha(kText, 150), clockText(t / rate * tickMs).c_str());
      }
      const ImVec2 ticksSize = ImGui::CalcTextSize("ticks / time");
      dl->AddText(ImVec2(eo.x + graphW - pl - ticksSize.x, eo.y + 1 * scale), withAlpha(kText, 115), "ticks / time");
      dl->AddLine(ImVec2(eo.x + pl, Y(32)), ImVec2(eo.x + pl + ew, Y(32)), withAlpha(kText, 30));
      if (!env) {
        dl->AddText(ImVec2(eo.x + pl, eo.y + graphH / 2), withAlpha(kText, 165), "off: tick its box above to draw one");
      } else {
        const Json& pts = (*env)["pts"];
        const int n = static_cast<int>(pts.size() / 2);
        const auto pointAt = [&](const Json& e, int i) { return ImVec2(X(e["pts"][static_cast<std::size_t>(2 * i)].get<int>()), Y(e["pts"][static_cast<std::size_t>(2 * i + 1)].get<int>())); };
        const auto marks = [&](const char* a, const char* b, ImU32 colour) {
          if (!env->contains(a) || (*env)[a].get<int>() < 0 || (*env)[b].get<int>() < 0 || (*env)[a].get<int>() >= n || (*env)[b].get<int>() >= n) return;
          const float x0 = pointAt(*env, (*env)[a].get<int>()).x, x1 = pointAt(*env, (*env)[b].get<int>()).x;
          dl->AddRectFilled(ImVec2(x0, eo.y + top), ImVec2(std::max(x0 + 2, x1), eo.y + graphH - bottom), withAlpha(colour, 41));
          dl->AddRectFilled(ImVec2(x0 - 1, eo.y + top), ImVec2(x0 + 1, eo.y + graphH - bottom), withAlpha(colour, 230));
          dl->AddRectFilled(ImVec2(x1 - 1, eo.y + top), ImVec2(x1 + 1, eo.y + graphH - bottom), withAlpha(colour, 230));
        };
        marks("ls", "le", kLoopColour); marks("ss", "se", kSusColour);
        for (int k = 0; k < 3; k++) {   // the other envelopes, faint behind the chosen one
          const Json* other = envOf(k);
          if (k == w.envKind || !other) continue;
          const int m = static_cast<int>((*other)["pts"].size() / 2);
          for (int i = 0; i < m; i++) {
            if (i) dl->AddLine(pointAt(*other, i - 1), pointAt(*other, i), withAlpha(kOverlay[k], 90), 1.4f * scale);
            dl->AddCircleFilled(pointAt(*other, i), 2.6f * scale, withAlpha(kOverlay[k], 90));
          }
        }
        for (int i = 1; i < n; i++) dl->AddLine(pointAt(*env, i - 1), pointAt(*env, i), withAlpha(kText, 255), 1.8f * scale);
        for (int i = 0; i < n; i++) dl->AddCircleFilled(pointAt(*env, i), (i == w.pending ? 5.0f : 3.5f) * scale, withAlpha(kText, 255));
        ink.reset();
        // the mouse
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const float grab = 7 * scale;
        const auto hit = [&]() { for (int i = 0; i < n; i++) { const ImVec2 p = pointAt(*env, i); if (std::hypot(p.x - mouse.x, p.y - mouse.y) <= grab) return i; } return -1; };
        const auto patchEnv = [&](const Json& next, bool fold) { patchIns({{kKinds[w.envKind], next}}, "IT envelope", fold); };
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
          const int index = hit();
          if (index >= 0) patchEnv(itmodel::removePoint(*env, index), false);
        } else if (ImGui::IsItemActivated()) {
          const int index = hit();
          w.envStepped = false;
          if (w.markMode != 0) {   // loop and sustain: two clicks on points
            if (index >= 0) {
              const char* kind = w.markMode == 1 ? "loop" : "sus";
              if (w.pending < 0) { w.pending = index; patchEnv(itmodel::setMarks(*env, kind, index, index), false); }
              else { patchEnv(itmodel::setMarks(*env, kind, w.pending, index), false); w.pending = -1; }
            }
          } else if (index >= 0) { w.heldPoint = index; w.heldSpan = span; }
          else {
            const itmodel::AddedPoint added = itmodel::addPoint(*env, tickAt(mouse.x), valueAt(mouse.y));
            if (added.index >= 0) { w.heldPoint = added.index; w.heldSpan = span; patchEnv(added.env, false); w.envStepped = true; }
          }
        }
        if (w.heldPoint >= 0 && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && (ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0)) {
          patchEnv(itmodel::movePoint(*env, w.heldPoint, tickAt(mouse.x), valueAt(mouse.y)), w.envStepped);
          w.envStepped = true;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && w.heldPoint >= 0) { w.heldPoint = -1; w.heldSpan = 0; w.envStepped = false; }
      }
    }
    ImGui::EndGroup();
  }
  ImGui::End();
  return changed;
}

}  // namespace wax::app
