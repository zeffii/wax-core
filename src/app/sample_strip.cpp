#include "app/sample_strip.h"

#include "app/sample_hex.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <functional>
#include <map>
#include <vector>

#include "app/config.h"
#include "app/theme.h"
#include "core/probe.h"
#include "project/samples.h"

namespace wax::app {

namespace {

constexpr int kColumns = 96;   // the picture's width in min/max pairs

// A sample's outline, kept until the sample changes (its data's length, or a few hundred of its characters, differ).
struct Outline {
  std::size_t key = 0;
  double frames = 0;
  std::vector<float> lo, hi;
};

std::size_t keyOf(const std::string& data) {
  std::size_t key = data.size();
  const std::size_t step = std::max<std::size_t>(1, data.size() / 256);
  for (std::size_t i = 0; i < data.size(); i += step) key = key * 131 + static_cast<unsigned char>(data[i]);
  return key;
}

const Outline* outlineOf(const Project& project, const std::string& id) {
  static std::map<std::string, Outline> outlines;
  if (!project.samples.is_object() || !project.samples.contains(id)) return nullptr;
  const Json& sample = project.samples[id];
  if (!sample.contains("data") || !sample["data"].is_string()) return nullptr;
  const std::string& data = sample["data"].get_ref<const std::string&>();
  Outline& o = outlines[id];
  const std::size_t key = keyOf(data);
  if (o.key == key && !o.lo.empty()) return &o;
  const std::vector<float> left = decodeSampleChannel(data, sample.value("encoding", std::string("pcm16")));
  o.key = key;
  o.frames = static_cast<double>(left.size());
  o.lo.assign(kColumns, 0);
  o.hi.assign(kColumns, 0);
  for (std::size_t i = 0; i < left.size(); i++) {
    const std::size_t c = std::min<std::size_t>(kColumns - 1, i * kColumns / std::max<std::size_t>(1, left.size()));
    o.lo[c] = std::min(o.lo[c], left[i]);
    o.hi[c] = std::max(o.hi[c], left[i]);
  }
  return &o;
}

ImU32 voiceColour(int uid) {   // the golden angle round the hue wheel: each voice far from the one before (as the IT channel's)
  float r = 0, g = 0, b = 0;
  ImGui::ColorConvertHSVtoRGB(std::fmod(uid * 137.508f, 360.0f) / 360.0f, 0.62f, 0.98f, r, g, b);
  return IM_COL32(static_cast<int>(r * 255), static_cast<int>(g * 255), static_cast<int>(b * 255), 255);
}

}  // namespace

void drawSampleStrip(ImDrawList* dl, ImVec2 min, ImVec2 max, const Project& project, const std::string& instrumentId, Engine& engine) {
  const Instrument* instrument = nullptr;
  for (const Instrument& i : project.instruments) if (i.id == instrumentId) instrument = &i;
  if (!instrument) return;
  if (!settings().sampleStrip) return;
  // every node that plays samples of its own (samplers, IT and XM channels): nodes with the same list share one row of pictures,
  // and the playheads of all of them are drawn on it
  struct Group { std::vector<std::string> ids; std::vector<std::string> nodes; };
  std::vector<Group> groups;
  for (const GraphNode& n : instrument->graph.nodes) {
    std::vector<std::string> list = sampleSlots(*instrument, n.id);
    std::erase_if(list, [](const std::string& id) { return isPoolSample(id); });
    if (list.empty()) continue;
    auto same = std::find_if(groups.begin(), groups.end(), [&](const Group& g) { return g.ids == list; });
    if (same == groups.end()) groups.push_back({std::move(list), {n.id}}); else same->nodes.push_back(n.id);
  }
  if (groups.empty()) return;
  std::vector<std::string> ids;
  std::vector<int> slotOf;   // each picture's slot in its node's list
  std::vector<std::vector<PlayheadVoice>> headsOf;   // per picture: the voices sounding from it
  for (const Group& g : groups) {
    std::vector<PlayheadVoice> voices;
    for (const std::string& n : g.nodes)
      if (const std::shared_ptr<PlayheadProbe> probe = engine.runtime().playheads(instrumentId, n)) {
        probe->watch();
        for (PlayheadVoice v : probe->read()) { v.uid = v.uid * 31 + static_cast<int>(std::hash<std::string>{}(n) & 0xffff); voices.push_back(v); }   // (each node's voices their own colours)
      }
    for (std::size_t k = 0; k < g.ids.size(); k++) {
      ids.push_back(g.ids[k]);
      slotOf.push_back(static_cast<int>(k));
      std::vector<PlayheadVoice> here;
      for (const PlayheadVoice& v : voices) if (v.slot == static_cast<int>(k)) here.push_back(v);
      headsOf.push_back(std::move(here));
    }
  }
  const float scale = ImGui::GetStyle().FontScaleDpi, gap = 8 * scale, pad = 10 * scale;
  const float tileH = 92 * scale, labelH = 13 * scale;
  const float tileW = std::clamp((max.x - min.x - 2 * pad - gap * (static_cast<float>(ids.size()) - 1)) / static_cast<float>(ids.size()), 80 * scale, 240 * scale);
  const float perRow = std::max(1.0f, std::floor((max.x - min.x - 2 * pad + gap) / (tileW + gap)));
  const int rows = static_cast<int>(std::ceil(static_cast<float>(ids.size()) / perRow));
  const float top = max.y - pad - rows * (tileH + labelH) - (rows - 1) * gap;


  ImFont* font = ImGui::GetFont();
  const float fontSize = 11 * scale;
  dl->PushClipRect(min, max, true);
  for (std::size_t k = 0; k < ids.size(); k++) {
    const int row = static_cast<int>(static_cast<float>(k) / perRow), col = static_cast<int>(k) - static_cast<int>(row * perRow);
    const ImVec2 at(min.x + pad + col * (tileW + gap), top + row * (tileH + labelH + gap));
    char label[48];
    std::snprintf(label, sizeof label, "%02X %s", slotOf[k], ids[k].c_str());
    dl->PushClipRect(at, ImVec2(at.x + tileW, at.y + labelH), true);
    dl->AddText(font, fontSize, at, textAlpha(150), label);
    dl->PopClipRect();
    const ImVec2 p0(at.x, at.y + labelH), p1(at.x + tileW, at.y + labelH + tileH);
    dl->AddRectFilled(p0, p1, withAlpha(kBg, 200));
    dl->AddLine(ImVec2(p0.x, p1.y), p1, textAlpha(50));   // a ground line, no box
    const float mid = (p0.y + p1.y) / 2, half = tileH / 2 - 2 * scale;
    const Outline* o = outlineOf(project, ids[k]);
    if (o) {
      for (int c = 0; c < kColumns; c++) {
        const float x = p0.x + (c + 0.5f) * tileW / kColumns;
        dl->AddLine(ImVec2(x, mid - o->hi[static_cast<std::size_t>(c)] * half), ImVec2(x, mid - o->lo[static_cast<std::size_t>(c)] * half + 1), textAlpha(110), std::max(1.0f, tileW / kColumns * 0.7f));
      }
      for (const PlayheadVoice& h : headsOf[k]) {   // the voices sounding from this sample: their place, the height their envelope
        if (o->frames <= 0) continue;
        const float x = std::round(p0.x + static_cast<float>(std::clamp(h.frame / o->frames, 0.0, 1.0)) * tileW);
        const float level = std::max(0.0f, std::min(1.0f, h.level)), topY = p1.y - std::max(2 * scale, level * tileH);
        const ImU32 colour = voiceColour(h.uid);
        dl->AddLine(ImVec2(x, p0.y), ImVec2(x, p1.y), withAlpha(colour, 60));
        dl->AddRectFilled(ImVec2(x - 1, topY), ImVec2(x + 1, p1.y), colour);
        dl->AddTriangleFilled(ImVec2(x - 3.5f * scale, topY), ImVec2(x + 3.5f * scale, topY), ImVec2(x, topY + 5 * scale), colour);
      }
      // Under the mouse: the place as the pattern writes it. The Off cell (0000..FFFF through the sample); a sample longer than
      // 65536 frames shows the extended form too, hh:hhhh (Cmd FF's block count, then the Off cell).
      const ImVec2 mouse = ImGui::GetIO().MousePos;
      if (o->frames > 1 && mouse.x >= p0.x && mouse.x < p1.x && mouse.y >= p0.y && mouse.y < p1.y) {
        const int frames = static_cast<int>(o->frames);
        const int frame = std::clamp(static_cast<int>(std::lround((mouse.x - p0.x) / tileW * (frames - 1))), 0, frames - 1);
        const std::string text = frames > 65536 ? frameHex(frame, frames) + "  " + sliceHex(frame, frames) : sliceHex(frame, frames);
        dl->AddLine(ImVec2(mouse.x, p0.y), ImVec2(mouse.x, p1.y), textAlpha(170));
        const ImVec2 size = font->CalcTextSizeA(fontSize, FLT_MAX, 0, text.c_str());
        const float boxX = std::clamp(mouse.x + 4 * scale, p0.x, p1.x - size.x - 6 * scale);   // (beside the line, kept inside the tile)
        dl->AddRectFilled(ImVec2(boxX, p0.y + 2 * scale), ImVec2(boxX + size.x + 6 * scale, p0.y + 4 * scale + size.y), withAlpha(kBg, 230));
        dl->AddText(font, fontSize, ImVec2(boxX + 3 * scale, p0.y + 3 * scale), kText, text.c_str());
      }
    }
  }
  dl->PopClipRect();
}

}  // namespace wax::app
