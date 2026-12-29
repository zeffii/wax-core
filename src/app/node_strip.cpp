#include "app/node_strip.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "app/config.h"
#include "app/envelope_window.h"
#include "app/node_envelope.h"
#include "app/node_pictures.h"
#include "app/cardinal_picture.h"
#include "app/picture_slot.h"
#include "app/rack_controls.h"
#include "app/rack_pictures.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "core/node_registry.h"
#include "nodes/drawings.h"

namespace wax::app {

namespace {

// The unit's preset menu: a right-click anywhere on it that nothing else answers (a dial has its own menu, a drawing its own).
bool presetMenu(ParamPanelState& panel, Document& doc, const Engine& engine, const Instrument& instrument, const GraphNode& node, ImVec2 min, ImVec2 max) {
  const bool answered = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
  if (ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !answered && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(min, max)) ImGui::OpenPopup("nodepresets");
  if (!ImGui::BeginPopup("nodepresets")) return false;
  const bool changed = drawNodePresetMenu(panel.presets, doc, engine, instrument, node);
  ImGui::EndPopup();
  return changed;
}

constexpr float kGripHeight = 6;                         // points
constexpr float kHideBelow = 20, kMinShown = 60;         // web pixels: under the first the strip hides; the strip is never shorter than the second
constexpr float kDefaultHeight = Settings::kStripHeight, kTallHeight = 414;  // web pixels: the strip's usual height, and what a double-click on the grip opens it to from there
constexpr float kHeaderHeight = 22, kSectionTitle = 15;  // a unit's header, and the line of the group names over its controls
constexpr float kSpineWidth = 28;                        // a folded unit
constexpr float kUnitGap = 6, kPadding = 7;              // between units, and inside one
constexpr float kFontScale = 0.76f;                      // the rack's text against the normal size
constexpr float kDrawingWidth = 200;                     // one drawing's canvas
constexpr float kHitCellWidth = 330;                     // a cell of the drawn-hit grid (a drawing or a hit)
constexpr float kButtonsWidth = 120;
constexpr float kGap = 10;                               // between the columns of a unit
constexpr float kSmallestPicture = 0.3f;                 // a picture is never drawn smaller than this part of its size

struct Layout {
  float scale = 1;
  float contentHeight = 0;   // under the headers, inside the padding
};

const GraphNode* findNode(const Instrument& instrument, const std::string& id) {
  for (const GraphNode& node : instrument.graph.nodes) if (node.id == id) return &node;
  return nullptr;
}

// The grip: a thin accent line along the strip's top edge with a short handle in the middle. Drag for the height (up is taller); all the way
// down hides the strip, and the same drag from the hidden strip brings it back. A double-click goes back to the standard height.
void drawGrip(NodeStripState& state, ImVec2 at, float width, float scale) {
  Settings& cfg = settings();
  ImGui::SetCursorScreenPos(at);
  ImGui::InvisibleButton("##stripgrip", ImVec2(width, kGripHeight * scale));
  const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
  if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
  if (ImGui::IsItemActivated()) state.dragHeight = cfg.stripShown ? cfg.stripHeight : 0;
  if (ImGui::IsItemActive()) {
    state.dragHeight -= ImGui::GetIO().MouseDelta.y / scale;
    if (state.dragHeight < kHideBelow) cfg.stripShown = false;
    else {
      cfg.stripShown = true;
      cfg.stripHeight = std::clamp(state.dragHeight, kMinShown, std::max(kMinShown, ImGui::GetIO().DisplaySize.y / scale * 0.6f));
    }
  }
  if (ImGui::IsItemDeactivated()) saveSettings();
  if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {   // a double-click: the usual height, and from there the tall one (the big pictures and the drawn-hit grids need the room), then back
    const bool usual = cfg.stripShown && std::fabs(cfg.stripHeight - kDefaultHeight) < 1;
    cfg.stripShown = true;
    cfg.stripHeight = usual ? kTallHeight : kDefaultHeight;
    saveSettings();
  }
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const float y = std::floor(at.y) + 0.5f;
  draw->AddLine(ImVec2(at.x, y), ImVec2(at.x + width, y), kAccent, 1.0f);
  const float mid = at.x + width * 0.5f, half = 18 * scale;
  draw->AddLine(ImVec2(mid - half, y), ImVec2(mid + half, y), kAccent, hot ? 4.0f : 3.0f);
}

// The picture column of a node: `size` in web pixels is fitted into the content height (never above the normal scale). Returns the width used.
template <typename DrawPicture>
float drawPictureColumn(ImDrawList* dl, PictureSize size, ImVec2 at, const Layout& layout, DrawPicture&& draw) {
  const float fit = std::clamp(layout.contentHeight / (size.h * layout.scale), kSmallestPicture, 1.0f);
  const float shown = layout.scale * fit;
  const ImVec2 lo = at, hi(at.x + size.w * shown, at.y + layout.contentHeight);
  const ScreenInk ink;   // (on a skin a picture is a screen)
  dl->AddRectFilled(lo, hi, rackColours().well, cornerRadius(3 * layout.scale));
  dl->PushClipRect(lo, hi, true);
  pictureSlot() = {true, lo};
  draw(shown, lo, hi);
  pictureSlot() = {};
  dl->PopClipRect();
  sunkenEdge(dl, lo, hi);
  return size.w * shown;
}

bool showsInStrip(const GraphNode& node) {
  const NodeType* type = builtinNodes().find(node.type);
  return type && node.type != "out" && (!type->params.empty() || hasStripUi(node.type));
}

// What a unit's header asks for.
struct HeaderClick { bool fold = false, light = false, pick = false; };

// The header: the light (effects only: it is their bypass), the node's name (click to pick it) and type, and the fold arrow.
HeaderClick drawHeader(const GraphNode& node, bool hasLight, bool on, bool picked, bool silent, ImVec2 min, float width, float scale) {
  HeaderClick click;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float height = kHeaderHeight * scale, middle = min.y + height / 2, textY = std::floor(middle - ImGui::GetTextLineHeight() / 2);
  float x = min.x + 8 * scale;
  if (hasLight) {
    ImGui::SetCursorScreenPos(ImVec2(min.x + 2 * scale, min.y));
    ImGui::InvisibleButton("##light", ImVec2(20 * scale, height));
    click.light = ImGui::IsItemClicked();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", on ? "Bypass" : "Switch on");
    drawRackLight(dl, ImVec2(min.x + 12.5f * scale, middle), on, scale);
    x = min.x + 24 * scale;
  }
  const float arrowW = 22 * scale;
  ImGui::SetCursorScreenPos(ImVec2(x, min.y));
  ImGui::InvisibleButton("##pick", ImVec2(std::max(1.0f, min.x + width - arrowW - x), height));
  click.pick = ImGui::IsItemClicked();
  if (silent && ImGui::IsItemHovered()) ImGui::SetTooltip("No signal reaches its input.");
  dl->PushClipRect(min, ImVec2(min.x + width - arrowW, min.y + height), true);
  dl->AddText(ImVec2(x, textY), picked ? kAccent : on ? kText : kDimText, node.id.c_str());
  if (node.id != node.type) dl->AddText(ImVec2(x + ImGui::CalcTextSize(node.id.c_str()).x + 8 * scale, textY), on ? kSoft : kDimText, node.type.c_str());
  dl->PopClipRect();
  ImGui::SetCursorScreenPos(ImVec2(min.x + width - arrowW, min.y));
  ImGui::InvisibleButton("##fold", ImVec2(arrowW, height));
  click.fold = ImGui::IsItemClicked();
  const float ax = min.x + width - arrowW / 2;
  const ImVec2 arrow[3] = {{ax + 2 * scale, middle - 4 * scale}, {ax - 2 * scale, middle}, {ax + 2 * scale, middle + 4 * scale}};
  dl->AddPolyline(arrow, 3, ImGui::IsItemHovered() ? kText : kSoft, 0, std::max(1.0f, 1.4f * scale));
  return click;
}

// A folded unit: its light and its name up the spine. True when clicked (it opens again).
HeaderClick drawSpine(const GraphNode& node, bool hasLight, bool on, bool picked, bool silent, ImVec2 min, ImVec2 max, float scale) {
  HeaderClick click;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  drawRackPlate(dl, min, max, 0, scale, isHelperNode(node.type));
  const float lightH = hasLight ? 22 * scale : 0;
  if (hasLight) {
    ImGui::SetCursorScreenPos(min);
    ImGui::InvisibleButton("##light", ImVec2(max.x - min.x, lightH));
    click.light = ImGui::IsItemClicked();
    drawRackLight(dl, ImVec2((min.x + max.x) / 2, min.y + 12 * scale), on, scale);
  }
  ImGui::SetCursorScreenPos(ImVec2(min.x, min.y + lightH));
  ImGui::InvisibleButton("##fold", ImVec2(max.x - min.x, max.y - min.y - lightH));
  click.fold = ImGui::IsItemClicked();
  const ImVec2 foot((min.x + max.x) / 2, max.y - 10 * scale);
  dl->PushClipRect(ImVec2(min.x, min.y + lightH), max, true);
  const float up = drawTextUpwards(dl, foot, node.id, picked ? kAccent : on ? kText : kDimText);
  if (node.id != node.type) drawTextUpwards(dl, ImVec2(foot.x, foot.y - up - 8 * scale), node.type, on ? kSoft : kDimText);
  dl->PopClipRect();
  if (silent) drawRackVeil(dl, min, max, scale);
  return click;
}

// The parameters: the sections of rack_layout side by side, from `at`. Returns the width used.
float drawControls(NodeStripState& state, NodeStripResult& result, Document& doc, const Engine& engine, const std::string& instrumentId, const GraphNode& node,
                   const NodeType& type, ImVec2 at, const Layout& layout, bool off) {
  const float scale = layout.scale;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const int rows = static_cast<int>((layout.contentHeight - kSectionTitle * scale + 4 * scale) / (kRackRow * scale));
  const std::vector<RackSection> sections = layoutRack(type, rows);
  float x = at.x;
  bool first = true;
  for (const RackSection& section : sections) {
    if (!first) {   // a groove between two groups
      dl->AddLine(ImVec2(std::floor(x) + 0.5f, at.y + 2 * scale), ImVec2(std::floor(x) + 0.5f, at.y + layout.contentHeight), rackColours().edge, 1);
      x += 6 * scale;
    }
    first = false;
    const float cellW = rackCellWidth(section, scale);
    if (!section.title.empty()) dl->AddText(ImVec2(std::floor(x + 2 * scale), at.y - 2 * scale), off ? kDimText : kText, section.title.c_str());
    for (const RackCell& cell : section.cells) {
      const ImVec2 corner(x + cell.column * cellW, at.y + (kSectionTitle + static_cast<float>(cell.row) * kRackRow) * scale);
      if (drawRackParam(state.dial, doc, engine, instrumentId, node, cell, corner, cellW * static_cast<float>(cell.span), off)) result.paramsChanged = true;
    }
    x += cellW * static_cast<float>(section.columns) + 6 * scale;
  }
  return x - at.x;
}

}  // namespace

bool hasStripUi(const std::string& nodeType) {
  return nodeType != "out" && (hasPicture(nodeType) || hasResponse(nodeType) || hasEditorWindow(nodeType));
}

float nodeStripHeight(const Document& doc, const std::string& instrumentId, float areaHeight) {
  for (const Instrument& instrument : doc.project().instruments) {
    if (instrument.id != instrumentId) continue;
    const bool any = std::any_of(instrument.graph.nodes.begin(), instrument.graph.nodes.end(), showsInStrip);
    if (!any) return 0;
    const float scale = ImGui::GetStyle().FontScaleDpi;
    return settings().stripShown ? std::min(settings().stripHeight * scale, areaHeight * 0.9f) : kGripHeight * scale;
  }
  return 0;
}

NodeStripResult drawNodeStrip(NodeStripState& state, ParamPanelState& panel, Document& doc, const Engine& engine, LiveRing& ring, bool songPlays, const std::string& instrumentId, ImVec2 areaMin, ImVec2 areaMax,
                              const std::function<std::shared_ptr<SpectrumProbe>(const std::string& instrument, const std::string& node)>& probeOf) {
  NodeStripResult result;
  const Instrument* instrument = nullptr;
  for (const Instrument& candidate : doc.project().instruments) if (candidate.id == instrumentId) instrument = &candidate;
  if (!instrument) return result;
  const NodeRegistry& types = builtinNodes();
  std::vector<const GraphNode*> shown;
  for (const GraphNode* node : signalOrder(instrument->graph)) if (showsInStrip(*node)) shown.push_back(node);
  state.response.list.clear();
  if (shown.empty()) return result;

  const float scale = ImGui::GetStyle().FontScaleDpi;
  Settings& cfg = settings();
  const float grip = kGripHeight * scale;
  const float width = areaMax.x - areaMin.x;
  const float height = cfg.stripShown ? std::min(cfg.stripHeight * scale, (areaMax.y - areaMin.y) * 0.9f) : grip;
  ImGui::SetNextWindowPos(ImVec2(areaMin.x, areaMax.y - height));
  ImGui::SetNextWindowSize(ImVec2(width, height));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(cfg.stripShown ? withAlpha(kBg, 245) : withAlpha(kBg, 0)));
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse;
  const bool visible = ImGui::Begin("##nodestrip", nullptr, flags);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
  if (!visible) { ImGui::End(); return result; }

  drawGrip(state, ImGui::GetWindowPos(), width, scale);
  if (!cfg.stripShown) { ImGui::End(); return result; }

  ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * kFontScale);
  Layout layout;
  layout.scale = scale;
  const float unitHeight = height - grip - 6 * scale - ImGui::GetStyle().ScrollbarSize - 4 * scale;   // (the strip's own scrollbar runs along the bottom)
  layout.contentHeight = unitHeight - (kHeaderHeight + 2 * kPadding) * scale;
  const PictureTiming timing{60000.0 / (std::max(1.0, doc.project().song.bpm) * std::max(1, doc.project().song.ticksPerBeat)), std::max(1, doc.project().song.ticksPerBeat), &doc.project(), instrumentId, doc.revision(), probeOf};

  ImGui::SetCursorScreenPos(ImVec2(areaMin.x, areaMax.y - height + grip));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * scale, 0));
  ImGui::BeginChild("##stripscroll", ImVec2(width, height - grip), false, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoNav);
  ImGui::PopStyleVar();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImFont* font = ImGui::GetFont();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  float x = 0;   // how far along the strip, from `origin`

  const std::set<std::string> withoutSignal = nodesWithoutSignal(instrument->graph);
  for (const GraphNode* node : shown) {
    const bool silent = withoutSignal.count(node->id) > 0;
    const NodeType& type = *types.find(node->type);
    ImGui::PushID(node->id.c_str());
    const std::string foldKey = instrumentId + "/" + node->id;
    const bool isPicked = panel.node == node->id, hasLight = type.paramIndex("bypass") >= 0;
    const auto bypass = std::find_if(type.params.begin(), type.params.end(), [](const ParamSpec& spec) { return spec.name == "bypass"; });
    const bool on = !hasLight || liveParam(engine, instrumentId, *node, *bypass) < 0.5;
    const ImVec2 unitMin(std::floor(origin.x + x), origin.y + 6 * scale);
    const bool ownPanel = node->type == "squelch", inWindow = ownPanel && state.squelch.inWindow.count(foldKey) > 0;
    const auto act = [&](const HeaderClick& click) {
      if (click.pick) panel.node = node->id;
      if (click.light) { doc.apply(std::make_unique<SetParam>(instrumentId, node->id, "bypass", on ? 1 : 0)); result.paramsChanged = true; }
      if (click.fold && !state.squelch.inWindow.erase(foldKey) && !state.folded.erase(foldKey)) state.folded.insert(foldKey);   // (a panel in a window comes back)
    };
    const auto presets = [&](ImVec2 max) {   // (a recalled preset can bring its drawings too)
      if (presetMenu(panel, doc, engine, *instrument, *node, unitMin, max)) result.paramsChanged = result.dataChanged = true;
    };
    if (inWindow || state.folded.count(foldKey)) {
      act(drawSpine(*node, hasLight, on, isPicked, silent, unitMin, ImVec2(unitMin.x + kSpineWidth * scale, unitMin.y + unitHeight), scale));
      presets(ImVec2(unitMin.x + kSpineWidth * scale, unitMin.y + unitHeight));
      x += (kSpineWidth + kUnitGap) * scale;
      ImGui::PopID();
      continue;
    }

    // the unit's width is only known once its contents are drawn: they go on a layer above, the plate goes under them afterwards
    ImDrawListSplitter layers;
    layers.Split(dl, 2);
    layers.SetCurrentChannel(dl, 1);
    const float unitStart = x;
    const float top = unitMin.y + (kHeaderHeight + kPadding) * scale;
    x += kPadding * scale;

    if (ownPanel) {   // a drawn front in place of the dials
      const SquelchPanelFit fit = fitSquelchPanel(layout.contentHeight, scale);
      if (drawSquelchPanel(state.squelch, doc, engine, ring, songPlays, instrumentId, *node, ImVec2(origin.x + x, top), fit)) result.paramsChanged = true;
      x += squelchPanelWidth(fit.size) + (kPadding - 2) * scale;
    }

    // the pictures
    if (hasResponse(node->type)) {
      x += drawPictureColumn(dl, kResponseSize, ImVec2(origin.x + x, top), layout, [&](float shownScale, ImVec2 lo, ImVec2 hi) {
             drawNodeResponse(dl, font, *node, type, lo, lo, lo, hi, shownScale, state.response);
           }) + kGap * scale;
    }
    if (const float pictureW = rackPictureWidth(node->type) * scale; pictureW > 0) {
      const ImVec2 lo(origin.x + x, top), hi(lo.x + pictureW, top + layout.contentHeight);
      const ScreenInk ink;
      dl->AddRectFilled(lo, hi, rackColours().well, cornerRadius(3 * scale));
      drawRackPicture(dl, *node, type, lo, hi, scale);
      sunkenEdge(dl, lo, hi);
      x += pictureW + kGap * scale;
    }
    if (node->type == "cardinal" && layout.contentHeight < kCardinalHeight * 0.8f * scale) {   // too low for its four panels: the two that say most
      x += drawPictureColumn(dl, {kCardinalWidth, kCardinalShortHeight}, ImVec2(origin.x + x, top), layout, [&](float shownScale, ImVec2 lo, ImVec2) {
             drawCardinalShort(dl, font, *node, type, lo, shownScale, state.response);
           }) + kGap * scale;
    } else if (hasPicture(node->type) && !hasDrawnHitGrid(node->type)) {
      x += drawPictureColumn(dl, pictureSize(node->type), ImVec2(origin.x + x, top), layout, [&](float shownScale, ImVec2 lo, ImVec2 hi) {
             drawNodePicture(dl, font, *node, type, lo, lo, lo, hi, shownScale, timing, state.response);
           }) + kGap * scale;
    }
    if (hasEnvelopes(node->type) && node->type != "cardinal") {   // (cardinal's own picture has them)
      x += drawPictureColumn(dl, kEnvelopeSize, ImVec2(origin.x + x, top), layout, [&](float shownScale, ImVec2 lo, ImVec2 hi) {
             drawNodeEnvelopes(dl, font, *node, type, lo, lo, lo, hi, shownScale);
           }) + kGap * scale;
    }

    // the parameters
    if (!type.params.empty() && !ownPanel) x += drawControls(state, result, doc, engine, instrumentId, *node, type, ImVec2(origin.x + x, top), layout, !on || silent);

    // the drawings: one canvas each, edited here; the tools (point types, shapes, snap) are in the window
    const auto drawingCanvas = [&](const DrawingInfo& info, ImVec2 at, ImVec2 size) {
      ImGui::SetCursorScreenPos(at);
      ImGui::PushID(info.name.c_str());
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
      ImGui::BeginChild("##drawing", size, false, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
      ImGui::PopStyleVar();
      bezier::Spline spline = bezier::drawingOf(&node->data, info.name.c_str(), defaultDrawing(node->type, info.name));
      const EnvelopeSpec spec = envelopeSpecFor(*node, info, engine, instrumentId);
      EnvelopeView& view = state.views[node->id + "/" + info.name];
      const EnvelopeResult edit = drawEnvelopeCanvas(view, info.name.c_str(), spline, spec, size);
      if (edit.changed) {
        doc.apply(std::make_unique<SetDrawing>(instrumentId, node->id, info.name, bezier::toJson(spline)), edit.fold);
        result.dataChanged = true;
      }
      if (silent) drawRackVeil(ImGui::GetWindowDrawList(), at, ImVec2(at.x + size.x, at.y + size.y), 0);
      ImGui::EndChild();
      ImGui::PopID();
    };
    const std::vector<DrawingInfo>& drawings = drawingsOf(node->type);
    if (hasDrawnHitGrid(node->type)) {
      // two columns of two cells, each one drawing or one hit: a drum's pitch over its volume, then its noise over the hit; a hat's two drawings, then its two hits
      const float cellW = kHitCellWidth * scale, cellH = layout.contentHeight / 2;
      const bool hat = node->type == "hat2";
      for (int column = 0; column < 2; column++)
        for (int row = 0; row < 2; row++) {
          const ImVec2 at(origin.x + x + static_cast<float>(column) * (cellW + kGap * scale), top + static_cast<float>(row) * cellH);
          const int index = column * 2 + row;   // pitch, volume, noise, hit (a hat: closed, open, closed hit, open hit)
          if (index < static_cast<int>(drawings.size())) drawingCanvas(drawings[static_cast<std::size_t>(index)], at, ImVec2(cellW, cellH));
          else drawHitCell(dl, font, ImGui::GetFontSize(), *node, type, ImVec2(at.x, at.y + 2 * scale), ImVec2(at.x + cellW, at.y + cellH), scale, hat ? index - 2 : 0);
        }
      x += 2 * cellW + 2 * kGap * scale;
    } else {
      for (const DrawingInfo& info : drawings) {
        const bool wide = node->type == "env2" || node->type == "djembe";   // long drawings (env2's envelopes, the djembe's pitch) get three times the room, wider than tall as in the web
        const float canvasWidth = (wide ? 3 * kDrawingWidth : kDrawingWidth) * scale;
        drawingCanvas(info, ImVec2(origin.x + x, top), ImVec2(canvasWidth, layout.contentHeight));
        x += canvasWidth + kGap * scale;
      }
    }

    // the buttons of the node's editor windows
    if (hasEditorWindow(node->type)) {
      ImGui::SetCursorScreenPos(ImVec2(origin.x + x, top));
      ImGui::BeginGroup();
      drawEditorButtons(panel, *node);
      ImGui::EndGroup();
      x += kButtonsWidth * scale;
    }
    const float unitWidth = std::max(std::ceil((x - unitStart) + 2 * scale), 120 * scale);
    act(drawHeader(*node, hasLight, on, isPicked, silent, unitMin, unitWidth, scale));
    if (silent) drawRackVeil(dl, unitMin, ImVec2(unitMin.x + unitWidth, unitMin.y + unitHeight), scale);
    layers.SetCurrentChannel(dl, 0);
    drawRackPlate(dl, unitMin, ImVec2(unitMin.x + unitWidth, unitMin.y + unitHeight), kHeaderHeight * scale, scale, isHelperNode(node->type));
    layers.Merge(dl);
    presets(ImVec2(unitMin.x + unitWidth, unitMin.y + unitHeight));
    ImGui::PopID();
    x = unitStart + unitWidth + kUnitGap * scale;
  }
  ImGui::SetCursorScreenPos(ImVec2(origin.x + x, origin.y));
  ImGui::Dummy(ImVec2(1, 1));

  if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::GetIO().MouseWheel != 0) ImGui::SetScrollX(ImGui::GetScrollX() - ImGui::GetIO().MouseWheel * 80 * scale);   // the wheel moves along the rack

  // the pictures' handles (a dot of the response, the room's source...): pressed, one is dragged as one undo step
  const ImGuiIO& io = ImGui::GetIO();
  if (state.responseDrag >= 0 && state.responseDrag < static_cast<int>(state.response.list.size())) {
    const ResponseHandles::Handle& handle = state.response.list[static_cast<std::size_t>(state.responseDrag)];
    const GraphNode* node = findNode(*instrument, handle.node);
    const NodeType* type = node ? types.find(node->type) : nullptr;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && node && type) {
      for (const auto& [name, value] : dragResponse(state.response, handle, *node, *type, handleDragPoint(state.response, io.MousePos, io.KeyShift))) {
        if (value == node->param(name, value + 1)) continue;
        doc.apply(std::make_unique<SetParam>(instrumentId, handle.node, name, value), !state.responseFresh);
        state.responseFresh = false;
        result.paramsChanged = true;
      }
    } else state.responseDrag = -1;
  } else if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    float best = 10 * scale;
    for (std::size_t i = 0; i < state.response.list.size(); i++) {
      const ImVec2 d(state.response.list[i].pos.x - io.MousePos.x, state.response.list[i].pos.y - io.MousePos.y);
      const float distance = std::sqrt(d.x * d.x + d.y * d.y);
      if (distance < best) { best = distance; state.responseDrag = static_cast<int>(i); state.responseFresh = true; }
    }
    if (state.responseDrag >= 0) beginHandleDrag(state.response, io.MousePos);
    if (state.responseDrag >= 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {   // a double-click puts what the handle edits back to its default
      const ResponseHandles::Handle& handle = state.response.list[static_cast<std::size_t>(state.responseDrag)];
      const GraphNode* node = findNode(*instrument, handle.node);
      const NodeType* type = node ? types.find(node->type) : nullptr;
      if (node && type) {
        for (const auto& [name, value] : resetHandle(state.response, handle, *node, *type)) { doc.apply(std::make_unique<SetParam>(instrumentId, handle.node, name, value)); result.paramsChanged = true; }
        state.responseDrag = -1;
      }
    }
    if (state.responseDrag >= 0 && state.response.list[static_cast<std::size_t>(state.responseDrag)].param == "@draw") {   // a drawing's title: its window
      panel.drawNode = state.response.list[static_cast<std::size_t>(state.responseDrag)].node;
      state.responseDrag = -1;
    }
    if (state.responseDrag >= 0 && state.response.list[static_cast<std::size_t>(state.responseDrag)].once) {   // a click that acts at once (a step of a pattern)
      const ResponseHandles::Handle& handle = state.response.list[static_cast<std::size_t>(state.responseDrag)];
      const GraphNode* node = findNode(*instrument, handle.node);
      const NodeType* type = node ? types.find(node->type) : nullptr;
      if (node && type)
        for (const auto& [name, value] : dragResponse(state.response, handle, *node, *type, io.MousePos)) { doc.apply(std::make_unique<SetParam>(instrumentId, handle.node, name, value)); result.paramsChanged = true; }
      state.responseDrag = -1;
    }
  }
  ImGui::EndChild();
  ImGui::PopFont();
  ImGui::End();
  return result;
}

}  // namespace wax::app
