#include "app/itchan_window.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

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

bool drawItChanWindow(ItChanWindow& w, Document& doc, const Engine&) {
  if (!w.open) return false;
  const GraphNode* node = findNode(doc.project(), w.instrument, w.node);
  const Instrument* instrument = findInstrument(doc.project(), w.instrument);
  if (!node || !instrument || node->type != "itchan") { w.open = false; return false; }
  const bool it3 = node->data.is_object() && node->data.contains("it3") && node->data["it3"].is_boolean() && node->data["it3"].get<bool>();
  const float scale = ImGui::GetStyle().FontScaleDpi;
  ImGui::SetNextWindowSize(ImVec2(820 * scale, 400 * scale), ImGuiCond_FirstUseEver);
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
    for (std::size_t i = 0; i < ids.size(); i++) {
      char row[96];
      std::snprintf(row, sizeof row, "%02X  %s##slot%zu", static_cast<unsigned>(i), ids[i].c_str(), i);
      if (ImGui::Selectable(row, static_cast<int>(i) == w.slot)) { w.slot = static_cast<int>(i); w.dragKind = 0; }
    }
    if (ids.empty()) ImGui::TextColored(dim, "no samples: Add sample");
    ImGui::Separator();
    if (!ids.empty()) {   // the chosen slot's sample, from the loaded ones
      ImGui::TextColored(dim, "slot %02X plays", static_cast<unsigned>(w.slot));
      ImGui::SetNextItemWidth(-1);
      if (ImGui::BeginCombo("##slotsample", ids[static_cast<std::size_t>(w.slot)].c_str())) {
        for (const std::string& id : pool) if (ImGui::Selectable(id.c_str(), id == ids[static_cast<std::size_t>(w.slot)])) { newList[static_cast<std::size_t>(w.slot)] = id; listChanged = true; }
        ImGui::EndCombo();
      }
    }
    if (!pool.empty() && textButton("Add sample")) { newList.push_back(pool.front()); w.slot = static_cast<int>(newList.size()) - 1; listChanged = true; }
    if (ids.size() > 1) { ImGui::SameLine(0, 10 * scale); if (textButton("Remove")) { newList.erase(newList.begin() + w.slot); listChanged = true; } }
    if (pool.empty()) ImGui::TextColored(dim, "load a sample in the Samples tab");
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
    draw->AddRectFilled(origin, ImVec2(origin.x + canvasW, origin.y + canvasH), withAlpha(kText, 13));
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
      loopRow("loop", "loop", loops.loop, kLoopColour);
      loopRow("sustain", "sus", loops.sus, kSusColour);
      if (it3) {   // how the width of the sustain loop follows the pitch of the note
        const itmodel::LoopInfo& sus = loops.sus;
        static const char* kModes[] = {"constant", "centre", "left", "right"};
        static const char* kKeys[] = {"", "center", "left", "right"};
        int mode = 0;
        for (int i = 0; i < 4; i++) if (sus.trackMode == kKeys[i]) mode = i;
        ImGui::TextColored(colourOf(kSusColour), "sustain pitch");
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
      ImGui::PushStyleColor(ImGuiCol_Text, dim);
      ImGui::TextWrapped("drag a dark edge: play a stretch - drag a marker or a band: move a loop - drag across the wave: make a loop (Shift: sustain)");
      ImGui::PopStyleColor();
    } else if (!bankId.empty()) ImGui::TextColored(dim, "this sample cannot be read");
    ImGui::EndGroup();
  }
  ImGui::End();
  return changed;
}

}  // namespace wax::app
