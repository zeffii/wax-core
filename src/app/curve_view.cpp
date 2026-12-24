#include "app/curve_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/config.h"
#include "app/theme.h"

namespace wax::app {

namespace {

const Json& curvesOf(const Lane& lane) {
  static const Json none = Json::array();
  if (!lane.raw.is_object() || !lane.raw.contains("curves") || !lane.raw["curves"].is_array()) return none;
  return lane.raw["curves"];
}

double distance(ImVec2 a, ImVec2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

}  // namespace

int CurveView::shownIndex(const Lane& lane) const {
  const int count = static_cast<int>(curvesOf(lane).size());
  const auto it = shown_.find(lane.id);
  return count == 0 ? 0 : std::clamp(it == shown_.end() ? 0 : it->second, 0, count - 1);
}

const Json* CurveView::shownCurve(const Lane& lane) const {
  const Json& curves = curvesOf(lane);
  return curves.empty() ? nullptr : &curves[static_cast<std::size_t>(shownIndex(lane))];
}

float CurveView::xOf(const LaneBox& box, double v) const {
  const float pad = 5 * scale_;
  return box.left + pad + static_cast<float>(v) * std::max(1.0f, box.width - 2 * pad);
}

double CurveView::valueOf(const LaneBox& box, float x) const {
  const float pad = 5 * scale_;
  return std::clamp(static_cast<double>((x - box.left - pad) / std::max(1.0f, box.width - 2 * pad)), 0.0, 1.0);
}

// The pointer is over the sequence. The sheet under the curves is one big button that becomes the active item on the very click that
// should grab an anchor, so the active item must not count against the hover.
static bool sheetHovered() { return ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem); }

void CurveView::frame(const Project& project, std::vector<LaneBox> boxes, float top, float rowHeight, int cell, int firstTick, int lastTick, float scale) {
  project_ = &project;
  boxes_ = std::move(boxes);
  top_ = top;
  rowHeight_ = rowHeight;
  cell_ = std::max(1, cell);
  firstTick_ = firstTick;
  lastTick_ = lastTick;
  scale_ = scale;
  hover_ = Hit();
  if (!drag_.active && sheetHovered()) {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool inBox = segBox_.lane >= 0 && mouse.x >= segBox_.min.x && mouse.x < segBox_.max.x && mouse.y >= segBox_.min.y && mouse.y < segBox_.max.y;
    hover_ = inBox ? Hit{Hit::Segment, segBox_.lane, segBox_.index} : hitTest(mouse);
  }
}

int CurveView::laneUnder(ImVec2 mouse) const {
  if (mouse.y < top_) return -1;
  for (std::size_t i = 0; i < boxes_.size(); i++)
    if (mouse.x >= boxes_[i].left && mouse.x < boxes_[i].left + boxes_[i].width) return static_cast<int>(i);
  return -1;
}

CurveView::Hit CurveView::hitTest(ImVec2 mouse) const {
  Hit best;
  double bestDistance = 1e9;
  if (mouse.y < top_) return best;
  for (std::size_t li = 0; li < boxes_.size(); li++) {
    const LaneBox& box = boxes_[li];
    const Json* json = box.lane ? shownCurve(*box.lane) : nullptr;
    if (!json || mouse.x < box.left - 4 * scale_ || mouse.x > box.left + box.width + 4 * scale_) continue;
    const LaneCurve curve = readLaneCurve(*json);
    for (std::size_t i = 0; i < curve.pts.size(); i++) {   // anchors first: they are small and sit on the line
      const double d = distance(mouse, ImVec2(xOf(box, curve.pts[i].v), yOf(curve.pts[i].t)));
      if (d < 7 * scale_ && d < bestDistance) { bestDistance = d; best = {Hit::Anchor, static_cast<int>(li), static_cast<int>(i)}; }
    }
    if (best.kind == Hit::Anchor) continue;
    const double t = tickOf(mouse.y);
    for (std::size_t i = 0; i + 1 < curve.pts.size(); i++) {
      const CurvePoint &a = curve.pts[i], &b = curve.pts[i + 1];
      if (t < a.t || t > b.t) continue;
      const char kind = curve.kindAt(i);
      const double v = kind == 'g' ? a.v + (b.v - a.v) * (b.t > a.t ? (t - a.t) / (b.t - a.t) : 0) : curveSegmentValue(a.t, a.v, b.t, b.v, kind, t);
      const double d = std::abs(mouse.x - xOf(box, v));
      if (d < 6 * scale_ && d < bestDistance) { bestDistance = d; best = {Hit::Segment, static_cast<int>(li), static_cast<int>(i)}; }
    }
  }
  return best;
}

void CurveView::draw(ImDrawList* draw, const Lane& lane, bool selected) {
  const auto at = std::find_if(boxes_.begin(), boxes_.end(), [&](const LaneBox& b) { return b.lane == &lane; });
  const Json* json = shownCurve(lane);
  if (at == boxes_.end() || !json) return;
  const int li = static_cast<int>(at - boxes_.begin());
  const LaneBox& box = *at;
  const LaneCurve curve = readLaneCurve(*json);
  if (curve.pts.empty()) return;
  const bool on = !(json->contains("on") && (*json)["on"].is_boolean() && !(*json)["on"].get<bool>());
  // as the web: a hairline in the text colour (the accent on the lane being edited), a faint veil between it and the lane's 0
  const ImU32 ink = selected ? withAlpha(kAccent, 235) : withAlpha(kText, 128);
  const float thin = 1.4f * scale_;
  const int ticks0 = std::max(0, firstTick_), ticks1 = std::min(static_cast<int>(project_->song.length), lastTick_);
  const auto pointAt = [&](std::size_t i, double tick) { return ImVec2(xOf(box, curveSegmentValue(curve.pts[i].t, curve.pts[i].v, curve.pts[i + 1].t, curve.pts[i + 1].v, curve.kindAt(i), tick)), yOf(tick)); };
  const auto dotted = [&](ImVec2 p, ImVec2 q, ImU32 colour) {   // round dots, one every 5 pixels (the web's 1 4 dash with round caps)
    const int dots = std::max(1, static_cast<int>(distance(p, q) / (5 * scale_)));
    for (int d = 0; d <= dots; d++) draw->AddCircleFilled(ImVec2(p.x + (q.x - p.x) * d / dots, p.y + (q.y - p.y) * d / dots), 1.1f * scale_, colour, 8);
  };
  // the samples of segment i inside the view, at four a row
  const auto samples = [&](std::size_t i) {
    std::vector<ImVec2> out;
    const double from = std::max<double>(curve.pts[i].t, ticks0), to = std::min<double>(curve.pts[i + 1].t, ticks1);
    if (to <= from) return out;
    const int steps = std::max(2, static_cast<int>((to - from) / cell_ * 4));
    for (int k = 0; k <= steps; k++) out.push_back(pointAt(i, from + (to - from) * k / steps));
    return out;
  };

  if (!on) {   // switched off: a dotted line only
    for (std::size_t i = 0; i + 1 < curve.pts.size(); i++) {
      const std::vector<ImVec2> line = samples(i);
      for (std::size_t k = 1; k < line.size(); k++) dotted(line[k - 1], line[k], withAlpha(kText, 77));
    }
    return;
  }
  // the veil, one per section (a run of anchors without a gap): trapezoids down to the lane's 0, without edge smoothing so they meet cleanly
  const ImDrawListFlags flags = draw->Flags;
  draw->Flags &= ~ImDrawListFlags_AntiAliasedFill;
  const float zeroX = xOf(box, 0);
  for (const auto& [a, b] : curveSections(curve)) {
    for (int i = a; i < b; i++) {
      if (curve.kindAt(static_cast<std::size_t>(i)) == 'g') continue;
      const std::vector<ImVec2> line = samples(static_cast<std::size_t>(i));
      for (std::size_t k = 1; k < line.size(); k++)
        draw->AddQuadFilled(line[k - 1], line[k], ImVec2(zeroX, line[k].y), ImVec2(zeroX, line[k - 1].y), withAlpha(kText, 18));
    }
  }
  draw->Flags = flags;
  for (std::size_t i = 0; i + 1 < curve.pts.size(); i++) {
    const CurvePoint &a = curve.pts[i], &b = curve.pts[i + 1];
    if (b.t < ticks0 || a.t > ticks1) continue;
    if (curve.kindAt(i) == 'g') {   // a gap: the parameter holds; a dotted chord shows where it would go
      dotted(ImVec2(xOf(box, a.v), yOf(a.t)), ImVec2(xOf(box, b.v), yOf(b.t)), withAlpha(kText, 150));
      continue;
    }
    const bool picked = selected_.kind == Hit::Segment && selected_.lane == li && selected_.index == static_cast<int>(i);
    const bool hovered = hover_.kind == Hit::Segment && hover_.lane == li && hover_.index == static_cast<int>(i);
    const std::vector<ImVec2> line = samples(i);
    if (picked || hovered) for (std::size_t k = 1; k < line.size(); k++) draw->AddLine(line[k - 1], line[k], withAlpha(kText, picked ? 71 : 41), 8 * scale_);
    for (std::size_t k = 1; k < line.size(); k++) draw->AddLine(line[k - 1], line[k], ink, thin);
  }
  // the box beside the selected segment (else the hovered one): what it is, a curve, a straight line or a gap; a click goes to the next
  const Hit boxed = selected_.kind == Hit::Segment && selected_.lane == li ? selected_ : hover_.kind == Hit::Segment && hover_.lane == li ? hover_ : Hit();
  if (segBox_.lane == li) segBox_.lane = -1;
  double midT = 0, midV = 0;
  if (boxed.kind == Hit::Segment && segmentMiddle(curve, static_cast<std::size_t>(boxed.index), midT, midV) && midT >= ticks0 && midT <= ticks1) {
    const float bx = std::min(xOf(box, midV) + 12 * scale_, box.left + box.width - 24 * scale_), by = yOf(midT) - 8 * scale_;
    const ImVec2 b0(bx, by), b1(bx + 14 * scale_, by + 16 * scale_);
    draw->AddRectFilled(b0, b1, kBg);
    draw->AddRect(b0, b1, withAlpha(kText, 153));
    const float ox = bx + 2 * scale_;
    const char kind = curve.kindAt(static_cast<std::size_t>(boxed.index));
    if (kind == 'c') draw->AddBezierCubic(ImVec2(ox + 3 * scale_, by + 2 * scale_), ImVec2(ox + 3 * scale_, by + 8 * scale_), ImVec2(ox + 11 * scale_, by + 6 * scale_), ImVec2(ox + 11 * scale_, by + 12 * scale_), kText, 1.6f * scale_);
    else if (kind == 'l') draw->AddLine(ImVec2(ox + 3 * scale_, by + 2 * scale_), ImVec2(ox + 11 * scale_, by + 12 * scale_), kText, 1.6f * scale_);
    else for (const float dy : {2.5f, 6.0f, 9.5f, 13.0f}) draw->AddCircleFilled(ImVec2(ox + 7 * scale_, by + dy * scale_), 0.9f * scale_, kText);
    segBox_ = {li, boxed.index, b0, b1};
  }
  // dragging onto a pattern edge: a dashed guide across the lane, and a badge naming the edge
  if (drag_.active && drag_.moved && drag_.lane == li && drag_.point < static_cast<int>(curve.pts.size())) {
    const CurvePoint& p = curve.pts[static_cast<std::size_t>(drag_.point)];
    if (p.pin != CurvePin::None) {
      const float gy = yOf(p.t);
      for (float gx = box.left; gx < box.left + box.width; gx += 8 * scale_)
        draw->AddLine(ImVec2(gx, gy), ImVec2(std::min(gx + 5 * scale_, box.left + box.width), gy), kAccent, 1.2f * scale_);
      for (const CurveSpan& span : curveSpans(lane)) {
        if ((p.pin == CurvePin::Start ? span.start : span.start + span.length) != static_cast<int>(p.t)) continue;
        const auto found = std::find_if(lane.patterns.begin(), lane.patterns.end(), [&](const Pattern& q) { return q.id == span.pattern; });
        if (found == lane.patterns.end()) break;
        char text[96];
        std::snprintf(text, sizeof text, "%s of %02d %s \u00b7 %04d", p.pin == CurvePin::Start ? "start" : "end", found->index, found->name.c_str(), static_cast<int>(p.t));
        const ImVec2 size = ImGui::CalcTextSize(text);
        const ImVec2 t0(xOf(box, p.v) + 10 * scale_, gy - 9 * scale_);
        draw->AddRectFilled(t0, ImVec2(t0.x + size.x + 10 * scale_, t0.y + 16 * scale_), kAccent);
        draw->AddText(ImVec2(t0.x + 5 * scale_, t0.y + (16 * scale_ - size.y) * 0.5f), kHiFg, text);
        break;
      }
    }
  }
  // the anchors, as the web: a diamond when pinned to a pattern edge, a square at an end or a straight line's corner, else a dot;
  // hollow in the background colour, filled with the selection colour when picked or under the pointer
  for (std::size_t i = 0; i < curve.pts.size(); i++) {
    const CurvePoint& p = curve.pts[i];
    if (p.t < ticks0 || p.t > ticks1) continue;
    const ImVec2 c(xOf(box, p.v), yOf(p.t));
    const bool hot = (hover_.kind == Hit::Anchor && hover_.lane == li && hover_.index == static_cast<int>(i)) || (drag_.active && drag_.lane == li && drag_.point == static_cast<int>(i));
    const bool picked = selected_.kind == Hit::Anchor && selected_.lane == li && selected_.index == static_cast<int>(i);
    const bool corner = i == 0 || i + 1 == curve.pts.size() || (i > 0 && curve.kindAt(i - 1) == 'l') || (i + 1 < curve.pts.size() && curve.kindAt(i) == 'l');
    const ImU32 fill = hot || picked ? kAccent : p.pin != CurvePin::None ? kText : kBg;
    const ImU32 edge = hot || picked ? kAccent : p.pin != CurvePin::None ? kBg : withAlpha(kText, 204);
    const float w = 1.3f * scale_;
    if (p.pin != CurvePin::None) {
      const float r = 5.5f * scale_;
      draw->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), fill);
      draw->AddQuad(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), edge, w);
    } else if (corner) {
      const float r = 3.6f * scale_;
      draw->AddRectFilled(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), fill);
      draw->AddRect(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), edge, 0, 0, w);
    } else {
      draw->AddCircleFilled(c, 3.6f * scale_, fill);
      draw->AddCircle(c, 3.6f * scale_, edge, 0, w);
    }
  }
}

CurveEditRequest CurveView::replaced(int laneIndex, int curveIndex, const LaneCurve& curve, const std::string& label, bool fold) const {
  CurveEditRequest request;
  const Lane& lane = *boxes_[static_cast<std::size_t>(laneIndex)].lane;
  request.any = true;
  request.lane = lane.id;
  request.curves = curvesOf(lane);
  request.curves[static_cast<std::size_t>(curveIndex)] = writeLaneCurve(curve);
  request.label = label;
  request.fold = fold;
  return request;
}

CurveEditRequest CurveView::interact(const Targets& targets) {
  CurveEditRequest request;
  if (!project_) return request;
  const ImGuiIO& io = ImGui::GetIO();
  const bool inside = sheetHovered();
  const int length = project_->song.length;
  const int reach = std::max(1, static_cast<int>(6 * scale_ / rowHeight_ * cell_));   // 6 pixels, in ticks

  // dragging an anchor
  if (drag_.active) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      drag_ = Drag();
    } else {
      if (!drag_.moved && distance(io.MousePos, drag_.from) > 3 * scale_) drag_.moved = true;
      if (drag_.moved) {
        const LaneBox& box = boxes_[static_cast<std::size_t>(drag_.lane)];
        const int ci = shownIndex(*box.lane);
        LaneCurve curve = readLaneCurve(curvesOf(*box.lane)[static_cast<std::size_t>(ci)]);
        const CurveSnap snap = snapTick(*box.lane, tickOf(io.MousePos.y), !io.KeyAlt, io.KeyAlt ? 0 : cell_, reach, length);
        movePoint(curve, drag_.point, snap.t, valueOf(box, io.MousePos.x));
        if (snap.pin != CurvePin::None && curve.pts[static_cast<std::size_t>(drag_.point)].t == snap.t) curve.pts[static_cast<std::size_t>(drag_.point)].pin = snap.pin;
        request = replaced(drag_.lane, ci, curve, "Move anchor", drag_.edited);
        drag_.edited = true;
      }
    }
    return request;
  }

  if (inside && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hover_.kind == Hit::Anchor) {
    drag_ = Drag();
    drag_.active = true;
    drag_.lane = hover_.lane;
    drag_.point = hover_.index;
    drag_.from = io.MousePos;
    selected_ = hover_;
    return request;
  }
  const bool onBox = segBox_.lane >= 0 && io.MousePos.x >= segBox_.min.x && io.MousePos.x < segBox_.max.x && io.MousePos.y >= segBox_.min.y && io.MousePos.y < segBox_.max.y;
  if (inside && onBox && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {   // the segment's box: curve, then straight, then a gap, then a curve again
    const LaneBox& box = boxes_[static_cast<std::size_t>(segBox_.lane)];
    const int ci = shownIndex(*box.lane);
    LaneCurve curve = readLaneCurve(curvesOf(*box.lane)[static_cast<std::size_t>(ci)]);
    const std::size_t i = static_cast<std::size_t>(segBox_.index);
    if (i + 1 < curve.pts.size()) {
      if (curve.kinds.size() < curve.pts.size() - 1) curve.kinds.resize(curve.pts.size() - 1, 'c');
      const char k = curve.kindAt(i);
      curve.kinds[i] = k == 'c' ? 'l' : k == 'l' ? 'g' : 'c';
      return replaced(segBox_.lane, ci, curve, "Curve segment");
    }
  }
  if (inside && hover_.kind == Hit::Segment) {
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {   // a new anchor on the line
      const LaneBox& box = boxes_[static_cast<std::size_t>(hover_.lane)];
      const int ci = shownIndex(*box.lane);
      LaneCurve curve = readLaneCurve(curvesOf(*box.lane)[static_cast<std::size_t>(ci)]);
      const CurveSnap snap = snapTick(*box.lane, tickOf(io.MousePos.y), !io.KeyAlt, io.KeyAlt ? 0 : cell_, reach, length);
      double v = curveValueAt(curve, snap.t);
      if (std::isnan(v)) v = valueOf(box, io.MousePos.x);
      const int added = addPoint(curve, snap.t, v, snap.pin);
      selected_ = {Hit::Anchor, hover_.lane, added};
      return replaced(hover_.lane, ci, curve, "Add anchor");
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) selected_ = hover_;
  } else if (inside && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hover_.kind == Hit::None) {
    selected_ = Hit();
  }
  if (hover_.kind == Hit::Anchor && inside) {   // what the anchor is, near the pointer
    const LaneBox& box = boxes_[static_cast<std::size_t>(hover_.lane)];
    const Json& json = curvesOf(*box.lane)[static_cast<std::size_t>(shownIndex(*box.lane))];
    const LaneCurve curve = readLaneCurve(json);
    const CurvePoint& p = curve.pts[static_cast<std::size_t>(hover_.index)];
    std::string text = "tick " + std::to_string(static_cast<int>(p.t));
    for (const CurveTarget& t : targets(*box.lane))
      if (t.id == curve.target()) { char value[48]; std::snprintf(value, sizeof value, "  %s %.4g", t.label.c_str(), curveScaled(t, p.v)); text += value; }
    if (p.pin != CurvePin::None) text += p.pin == CurvePin::Start ? "  (pinned to a pattern's start)" : "  (pinned to a pattern's end)";
    ImGui::SetTooltip("%s", text.c_str());
  }

  if (inside && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
    const int lane = hover_.kind != Hit::None ? hover_.lane : laneUnder(io.MousePos);
    if (lane >= 0) {
      menu_ = {lane, hover_.kind, hover_.index, tickOf(io.MousePos.y), valueOf(boxes_[static_cast<std::size_t>(lane)], io.MousePos.x)};
      ImGui::OpenPopup("curvemenu");
    }
  }
  if (ImGui::BeginPopup("curvemenu")) {
    request = menu(targets);
    ImGui::EndPopup();
  }
  return request;
}

CurveEditRequest CurveView::menu(const Targets& targets) {
  CurveEditRequest request;
  if (menu_.lane < 0 || menu_.lane >= static_cast<int>(boxes_.size())) return request;
  const LaneBox& box = boxes_[static_cast<std::size_t>(menu_.lane)];
  const Lane& lane = *box.lane;
  const Json& curves = curvesOf(lane);
  const int length = project_->song.length;
  const int reach = std::max(1, static_cast<int>(6 * scale_ / rowHeight_ * cell_));
  const bool has = !curves.empty();
  const int ci = shownIndex(lane);
  LaneCurve curve = has ? readLaneCurve(curves[static_cast<std::size_t>(ci)]) : LaneCurve();
  const std::vector<CurveTarget> all = targets(lane);
  const auto labelOf = [&](const std::string& id) {
    for (const CurveTarget& t : all) if (t.id == id) return t.label;
    return id;
  };
  const auto kindItems = [&](int segment) {
    static const struct { char kind; const char* name; } kinds[] = {{'c', "Curve"}, {'l', "Straight line"}, {'g', "Gap (holds the value)"}};
    for (const auto& k : kinds)
      if (ImGui::MenuItem(k.name, nullptr, curve.kindAt(static_cast<std::size_t>(segment)) == k.kind)) {
        curve.kinds[static_cast<std::size_t>(segment)] = k.kind;
        request = replaced(menu_.lane, ci, curve, "Change segment");
      }
  };

  if (has && menu_.kind == Hit::Anchor && menu_.index < static_cast<int>(curve.pts.size())) {
    const int i = menu_.index;
    if (ImGui::MenuItem("Delete anchor")) {
      removePoint(curve, i);
      if (curve.pts.empty()) {   // the last anchor goes: the curve with it
        request.any = true;
        request.lane = lane.id;
        request.curves = curves;
        request.curves.erase(request.curves.begin() + ci);
        request.label = "Delete curve";
      } else {
        request = replaced(menu_.lane, ci, curve, "Delete anchor");
      }
      selected_ = Hit();
    }
    if (curve.pts[static_cast<std::size_t>(i)].pin != CurvePin::None) {
      if (ImGui::MenuItem("Let go of the pin")) { curve.pts[static_cast<std::size_t>(i)].pin = CurvePin::None; request = replaced(menu_.lane, ci, curve, "Unpin anchor"); }
    } else {
      const CurveSnap edge = snapTick(lane, curve.pts[static_cast<std::size_t>(i)].t, true, 0, reach * 3, length);
      if (ImGui::MenuItem("Pin to the nearest pattern edge", nullptr, false, edge.pin != CurvePin::None)) {
        movePoint(curve, i, edge.t, curve.pts[static_cast<std::size_t>(i)].v);
        curve.pts[static_cast<std::size_t>(i)].pin = edge.pin;
        request = replaced(menu_.lane, ci, curve, "Pin anchor");
      }
    }
    if (i + 1 < static_cast<int>(curve.pts.size())) { ImGui::Separator(); ImGui::TextDisabled("The segment after it"); kindItems(i); }
    if (i + 1 == static_cast<int>(curve.pts.size())) {
      ImGui::Separator();
      LaneCurve grown = curve;
      const bool canExtend = extendCurve(lane, grown, i, length) >= 0;
      LaneCurve skipped = curve;
      const bool canSkip = skipCurve(lane, skipped, i, length) >= 0;
      if (ImGui::MenuItem("Extend over the next pattern", nullptr, false, canExtend)) request = replaced(menu_.lane, ci, grown, "Extend curve");
      if (ImGui::MenuItem("Skip a pattern, then carry on", nullptr, false, canSkip)) request = replaced(menu_.lane, ci, skipped, "Skip a pattern");
    }
    ImGui::Separator();
  } else if (has && menu_.kind == Hit::Segment && menu_.index + 1 < static_cast<int>(curve.pts.size())) {
    ImGui::TextDisabled("This segment");
    kindItems(menu_.index);
    ImGui::Separator();
  }

  // the lane's curves
  if (!all.empty() && ImGui::BeginMenu("Add a curve for")) {
    for (const CurveTarget& t : all) {
      bool taken = false;
      for (const Json& c : curves) if (c.value("target", std::string()) == t.id) taken = true;
      if (!ImGui::MenuItem(t.label.c_str(), nullptr, false, !taken)) continue;
      // as the web: over the pattern under the pointer, pinned to both its edges; else four rows from the row there
      const int row = static_cast<int>(std::floor(menu_.tick / cell_)) * cell_;
      const CurveSpan* span = nullptr;
      const std::vector<CurveSpan> spans = curveSpans(lane);
      for (const CurveSpan& s : spans) if (row >= s.start && row < s.start + s.length) span = &s;
      const double v = t.id == "out.gain" ? 0.8 : 0.5;
      const double t0 = span ? span->start : row, t1 = span ? span->start + span->length : std::min(length, row + 4 * cell_);
      LaneCurve made = newLaneCurve(t.id, t0, v);
      made.raw["rest"] = curveNormalise(t, t.dflt);
      made.pts.push_back({t1, v, CurvePin::None});
      made.kinds.push_back('c');
      if (span) { made.pts[0].pin = CurvePin::Start; made.pts[1].pin = CurvePin::End; }
      selected_ = {Hit::Anchor, menu_.lane, 1};
      request.any = true;
      request.lane = lane.id;
      request.curves = curves.is_array() ? curves : Json::array();
      request.curves.push_back(writeLaneCurve(made));
      request.label = "Add curve";
      shown_[lane.id] = static_cast<int>(request.curves.size()) - 1;
    }
    ImGui::EndMenu();
  }
  if (has && curves.size() > 1 && ImGui::BeginMenu("Show")) {
    for (std::size_t i = 0; i < curves.size(); i++)
      if (ImGui::MenuItem(labelOf(curves[i].value("target", std::string())).c_str(), nullptr, static_cast<int>(i) == ci)) { shown_[lane.id] = static_cast<int>(i); selected_ = Hit(); }
    ImGui::EndMenu();
  }
  if (has) {
    const bool on = !(curve.raw.contains("on") && curve.raw["on"].is_boolean() && !curve.raw["on"].get<bool>());
    if (ImGui::MenuItem(("Curve on: " + labelOf(curve.target())).c_str(), nullptr, on)) {
      curve.raw["on"] = !on;
      request = replaced(menu_.lane, ci, curve, on ? "Switch curve off" : "Switch curve on");
    }
    if (!all.empty() && ImGui::BeginMenu(("Destination: " + labelOf(curve.target())).c_str())) {   // the same line, moving another parameter
      for (const CurveTarget& t : all) {
        const bool current = t.id == curve.target();
        const bool taken = !current && std::any_of(curves.begin(), curves.end(), [&](const Json& c) { return c.value("target", std::string()) == t.id; });
        if (!ImGui::MenuItem(t.label.c_str(), nullptr, current, !taken) || current) continue;
        request.any = true;
        request.lane = lane.id;
        request.curves = curves;
        request.curves[static_cast<std::size_t>(ci)] = retargetCurve(curves[static_cast<std::size_t>(ci)], t);
        request.label = "Change curve destination";
      }
      ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Delete this curve")) {
      request.any = true;
      request.lane = lane.id;
      request.curves = curves;
      request.curves.erase(request.curves.begin() + ci);
      request.label = "Delete curve";
      selected_ = Hit();
    }
  } else if (all.empty()) {
    ImGui::TextDisabled("This machine has nothing to draw a curve for");
  }
  return request;
}

// The web's curve keys (curveview.js key()): a selected segment takes C, L, G and Esc; a selected anchor E, Shift+E, C/L/G, B, [ ], Left/Right,
// Delete and Esc.
CurveView::KeyResult CurveView::keys(const Targets& targets) {
  KeyResult out;
  const ImGuiIO& io = ImGui::GetIO();
  if (!project_ || selected_.kind == Hit::None || io.KeyCtrl || io.KeyAlt) return out;
  if (selected_.lane < 0 || selected_.lane >= static_cast<int>(boxes_.size())) { selected_ = Hit(); return out; }
  const LaneBox& box = boxes_[static_cast<std::size_t>(selected_.lane)];
  const Lane& lane = *box.lane;
  const Json* json = shownCurve(lane);
  if (!json) { selected_ = Hit(); return out; }
  const int ci = shownIndex(lane);
  LaneCurve curve = readLaneCurve(*json);
  const int last = static_cast<int>(curve.pts.size()) - 1;
  const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, true); };
  const char kind = pressed(ImGuiKey_C) ? 'c' : pressed(ImGuiKey_L) ? 'l' : pressed(ImGuiKey_G) ? 'g' : 0;
  const auto setKind = [&](int i, char k) {
    if (curve.kinds.size() < curve.pts.size() - 1) curve.kinds.resize(curve.pts.size() - 1, 'c');
    curve.kinds[static_cast<std::size_t>(i)] = k;
    out.edit = replaced(selected_.lane, ci, curve, "Curve segment");
  };
  const auto kindSay = [](char k, bool after) {
    const std::string what = k == 'c' ? "a bezier." : k == 'l' ? "a straight line." : "a gap: the parameter holds where the curve left it.";
    return std::string(after ? "The segment after this anchor is " : "That part of the curve is ") + what;
  };
  std::string targetLabel = curve.target();
  for (const CurveTarget& t : targets(lane)) if (t.id == curve.target()) targetLabel = t.label;
  const auto pick = [&](const LaneCurve& c, int i) {
    selected_ = {Hit::Anchor, selected_.lane, i};
    const CurvePoint& p = c.pts[static_cast<std::size_t>(i)];
    char text[160];
    std::snprintf(text, sizeof text, "%s anchor %d/%d: %d%% at tick %d%s", targetLabel.c_str(), i + 1, static_cast<int>(c.pts.size()), static_cast<int>(std::lround(p.v * 100)), static_cast<int>(p.t),
                  p.pin == CurvePin::Start ? " (start of a pattern)" : p.pin == CurvePin::End ? " (end of a pattern)" : "");
    out.say = text;
  };

  if (selected_.kind == Hit::Segment) {
    if (selected_.index >= last) { selected_ = Hit(); return out; }
    if (kind) { setKind(selected_.index, kind); out.used = true; out.say = kindSay(kind, false); }
    else if (pressed(ImGuiKey_Escape)) { selected_ = Hit(); out.used = true; }
    return out;
  }
  const int i = selected_.index;
  if (i < 0 || i > last) { selected_ = Hit(); return out; }
  const bool nudge = pressed(ImGuiKey_LeftArrow) || pressed(ImGuiKey_RightArrow);
  if (!nudge) nudged_ = -1;
  if (pressed(ImGuiKey_E)) {
    out.used = true;
    const int made = io.KeyShift ? skipCurve(lane, curve, i, project_->song.length) : extendCurve(lane, curve, i, project_->song.length);
    if (made < 0) out.say = i != last ? "E works on the last anchor of the curve: ] gets there." : io.KeyShift ? "No pattern further on to start a new section on." : "No pattern end further on.";
    else {
      out.edit = replaced(selected_.lane, ci, curve, io.KeyShift ? "Skip a pattern" : "Extend curve");
      pick(curve, made);
      out.say = io.KeyShift ? "Skipped a pattern: a gap, then a new section over the next one." : "Extended to the end of the next pattern.";
    }
  } else if (kind && i < last) {
    setKind(i, kind); out.used = true; out.say = kindSay(kind, true);
  } else if (pressed(ImGuiKey_B)) {
    out.used = true;
    if (toggleGap(curve, i)) {
      out.edit = replaced(selected_.lane, ci, curve, "Curve gap");
      out.say = curve.kindAt(static_cast<std::size_t>(i)) == 'g' ? "A gap after this anchor: the parameter holds there." : "Joined to the next anchor.";
    } else out.say = "Nothing after this anchor to break.";
  } else if (pressed(ImGuiKey_RightBracket)) { out.used = true; if (i < last) pick(curve, i + 1); }
  else if (pressed(ImGuiKey_LeftBracket)) { out.used = true; if (i > 0) pick(curve, i - 1); }
  else if (nudge) {
    out.used = true;
    const double d = (pressed(ImGuiKey_RightArrow) ? 1 : -1) * (io.KeyShift ? 0.1 : 0.02);
    CurvePoint& p = curve.pts[static_cast<std::size_t>(i)];
    p.v = std::clamp(p.v + d, 0.0, 1.0);
    out.edit = replaced(selected_.lane, ci, curve, "Nudge anchor", nudged_ == i);
    nudged_ = i;
    pick(curve, i);
  } else if (pressed(ImGuiKey_Delete) || pressed(ImGuiKey_Backspace)) {
    out.used = true;
    if (curve.pts.size() > 1 && removePoint(curve, i)) {
      out.edit = replaced(selected_.lane, ci, curve, "Delete anchor");
      selected_.index = std::min(i, static_cast<int>(curve.pts.size()) - 1);
    }
  } else if (pressed(ImGuiKey_Escape)) { selected_ = Hit(); out.used = true; }
  return out;
}

}  // namespace wax::app
