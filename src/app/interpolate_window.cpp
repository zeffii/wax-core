#include "app/interpolate_window.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "app/theme.h"
#include "app/widgets.h"
#include "imgui.h"

namespace wax::app {

namespace {

const ImU32 kCurveColour = IM_COL32(208, 64, 80, 255), kHandleColour = IM_COL32(154, 122, 24, 255), kCellColour = IM_COL32(32, 96, 208, 255);
const char* const kLabel = "Interpolate";

// The curve as it is now written into the cells: the last try taken back first, so each try starts from the cells as they were.
void tryCurve(InterpolateWindow& window, CellEditor& editor, Document& doc, bool& changed) {
  if (window.applied && doc.undoLabel() == kLabel) { doc.undo(); changed = true; }
  window.applied = false;
  window.tried = true;
  const int written = editor.interpolate(window.block, window.curve);
  window.applied = written > 0;
  changed |= window.applied;
  window.message = written ? "Interpolating " + std::to_string(written) + " cells."
                           : "Nothing to write: needs a value at both ends of a column (tick \"include empty cells\" to fill the gaps).";
}

void close(InterpolateWindow& window) {
  window.open = false;
  window.closedFrame = ImGui::GetFrameCount();
  window.painting = false;
  window.grabPoint = -1;
}

}  // namespace

bool InterpolateWindow::hasKeys() const { return open || closedFrame == ImGui::GetFrameCount(); }

std::string openInterpolate(InterpolateWindow& window, CellEditor& editor) {
  const CellEditor::Selection sel = editor.selection();
  CellEditor::Selection block = sel;
  if (!sel.active) { block.tick0 = block.tick1 = editor.tick(); block.cell0 = block.cell1 = editor.cell(); }
  if (block.tick1 - block.tick0 < 2) return "Select at least three rows to interpolate between.";
  const std::vector<CellEditor::InterpolateTarget> targets = editor.interpolateTargets(block, true);
  if (targets.empty()) return "Nothing to interpolate: each column needs a value at both ends (command columns are skipped).";
  std::set<double> xs;
  for (const auto& target : targets) for (const int t : target.ticks) xs.insert(static_cast<double>(t - target.ta) / (target.tb - target.ta));
  window.xs.assign(xs.begin(), xs.end());
  window.open = true;
  window.lane = editor.lane();
  window.block = block;
  window.applied = false;
  window.tried = false;
  window.placed = false;
  window.painting = false;
  window.grabPoint = -1;
  window.message.clear();
  return {};
}

bool drawInterpolateWindow(InterpolateWindow& window, CellEditor& editor, Document& doc) {
  if (!window.open) return false;
  bool changed = false, accept = false, cancel = false;
  if (editor.lane() != window.lane) cancel = true;   // (the editor moved away: nothing more to do here)
  seq::InterpCurve& curve = window.curve;
  if (!cancel && !window.tried) tryCurve(window, editor, doc, changed);   // the first look: the curve as it was left

  const float scale = ImGui::GetStyle().FontScaleDpi;
  if (!window.placed) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 12 * scale, viewport->WorkPos.y + 90 * scale), ImGuiCond_Always, ImVec2(1, 0));   // its right edge by the screen's
    ImGui::SetNextWindowFocus();
    window.placed = true;
  }
  bool keepOpen = true;
  if (ImGui::Begin("Interpolate###interpolate", &keepOpen, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse)) {
    const float W = 300 * scale, H = 160 * scale, pad = 10 * scale;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const auto X = [&](double x) { return origin.x + pad + static_cast<float>(x) * (W - 2 * pad); };
    const auto Y = [&](double y) { return origin.y + H - pad - static_cast<float>(y) * (H - 2 * pad); };
    const auto at = [&](ImVec2 mouse) { return ImVec2((mouse.x - origin.x - pad) / (W - 2 * pad), (origin.y + H - pad - mouse.y) / (H - 2 * pad)); };
    ImGui::InvisibleButton("curve", ImVec2(W, H));
    const bool canvasHovered = ImGui::IsItemHovered(), pressed = ImGui::IsItemActivated(), held = ImGui::IsItemActive();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 p = at(io.MousePos);
    bool curveChanged = false;

    // bezier: the anchor or handle nearest the pointer, within 10 pixels
    const auto hit = [&](int& index, char& part) {
      float best = 10 * scale;
      index = -1;
      for (int i = 0; i < static_cast<int>(curve.bezier.size()); i++) {
        const seq::BezierPoint& a = curve.bezier[static_cast<std::size_t>(i)];
        struct Candidate { char part; double x, y; };
        std::vector<Candidate> candidates = {{'a', a.x, a.y}};
        if (i > 0) candidates.push_back({'l', a.x + a.hlx, a.y + a.hly});
        if (i < static_cast<int>(curve.bezier.size()) - 1) candidates.push_back({'r', a.x + a.hrx, a.y + a.hry});
        for (const Candidate& c : candidates) {
          const float d = std::hypot(X(c.x) - io.MousePos.x, Y(c.y) - io.MousePos.y) - (c.part == 'a' ? 2 * scale : 0);
          if (d < best) { best = d; index = i; part = c.part; }
        }
      }
    };
    const auto bezierSet = [&]() { seq::bezierFix(curve.bezier); curve.table = seq::bezierTable(curve.bezier); curveChanged = true; };

    if (!curve.bezier.empty()) {
      if (canvasHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {   // double-click: an anchor goes, or a new one on the curve
        int index; char part = 0;
        hit(index, part);
        std::vector<seq::BezierPoint>& pts = curve.bezier;
        if (index >= 0 && part == 'a') {
          if (index > 0 && index < static_cast<int>(pts.size()) - 1) { pts.erase(pts.begin() + index); bezierSet(); }
        } else {
          const double x = std::clamp(static_cast<double>(p.x), 0.02, 0.98), y = seq::bezierValue(pts, x), d = 0.01;
          const double slope = (seq::bezierValue(pts, std::min(1.0, x + d)) - seq::bezierValue(pts, std::max(0.0, x - d))) / (2 * d);
          seq::BezierPoint added;
          added.x = x; added.y = y; added.hlx = -0.08; added.hly = -slope * 0.08; added.hrx = 0.08; added.hry = slope * 0.08;
          pts.push_back(added);
          bezierSet();
        }
        window.grabPoint = -1;
      } else if (pressed) {
        int index; char part = 0;
        hit(index, part);
        if (index >= 0 && io.KeyAlt && part == 'a') { curve.bezier[static_cast<std::size_t>(index)].smooth = !curve.bezier[static_cast<std::size_t>(index)].smooth; bezierSet(); }
        else if (index >= 0) { window.grabPoint = index; window.grabPart = part; }
      }
      if (held && window.grabPoint >= 0 && window.grabPoint < static_cast<int>(curve.bezier.size()) && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) {
        std::vector<seq::BezierPoint>& pts = curve.bezier;
        const std::size_t i = static_cast<std::size_t>(window.grabPoint);
        seq::BezierPoint& a = pts[i];
        const double y = std::clamp(static_cast<double>(p.y), 0.0, 1.0);
        if (window.grabPart == 'a') {
          if (i > 0 && i < pts.size() - 1) { a.x = std::clamp(static_cast<double>(p.x), pts[i - 1].x + 0.004, pts[i + 1].x - 0.004); a.y = y; }
        } else {
          const bool left = window.grabPart == 'l';
          double& mx = left ? a.hlx : a.hrx;
          double& my = left ? a.hly : a.hry;
          double& ox = left ? a.hrx : a.hlx;
          double& oy = left ? a.hry : a.hly;
          const double sign = left ? -1 : 1, room = left ? a.x - pts[i - 1].x : pts[i + 1].x - a.x;
          mx = sign * std::clamp(sign * (p.x - a.x), 0.0, room);
          my = std::clamp(y - a.y, -a.y, 1 - a.y);
          if (a.smooth && (left ? i < pts.size() - 1 : i > 0)) {   // the other side points the opposite way, keeping its length
            const double length = std::hypot(ox, oy) > 0 ? std::hypot(ox, oy) : 0.15, m = std::hypot(mx, my) > 0 ? std::hypot(mx, my) : 1e-6;
            const double otherRoom = left ? pts[i + 1].x - a.x : a.x - pts[i - 1].x;
            double nx = -mx / m * length, ny = -my / m * length;
            if (std::fabs(nx) > otherRoom) { const double f = otherRoom / std::fabs(nx); nx *= f; ny *= f; }
            ox = nx; oy = ny;
          }
        }
        bezierSet();
      }
      if (!held) window.grabPoint = -1;
    } else {   // drawing by hand
      if (pressed) {
        window.painting = true; window.paintX = p.x; window.paintY = p.y;
        curve.custom = true;
        seq::paintTable(curve.table, p.x, p.y, p.x, p.y);
        curveChanged = true;
      } else if (held && window.painting && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) {
        seq::paintTable(curve.table, window.paintX, window.paintY, p.x, p.y);
        window.paintX = p.x; window.paintY = p.y;
        curveChanged = true;
      }
      if (!held) window.painting = false;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRect(ImVec2(X(0), Y(1)), ImVec2(X(1), Y(0)), textAlpha(90));
    dl->AddLine(ImVec2(X(0), Y(0.5)), ImVec2(X(1), Y(0.5)), textAlpha(60));
    dl->AddLine(ImVec2(X(0.5), Y(0)), ImVec2(X(0.5), Y(1)), textAlpha(60));
    std::vector<ImVec2> line;
    for (int i = 0; i <= seq::kCurveN * 2; i++) { const double x = static_cast<double>(i) / (seq::kCurveN * 2); line.push_back(ImVec2(X(x), Y(seq::curveAt(curve, x)))); }
    dl->PushClipRect(origin, ImVec2(origin.x + W, origin.y + H), true);
    dl->AddPolyline(line.data(), static_cast<int>(line.size()), kCurveColour, 0, 2 * scale);
    if (!curve.bezier.empty()) {   // handles on stems, anchors as squares (a ring marks a broken anchor)
      const std::size_t last = curve.bezier.size() - 1;
      for (std::size_t i = 0; i < curve.bezier.size(); i++) {
        const seq::BezierPoint& a = curve.bezier[i];
        if (i > 0) { dl->AddLine(ImVec2(X(a.x), Y(a.y)), ImVec2(X(a.x + a.hlx), Y(a.y + a.hly)), kHandleColour); dl->AddCircleFilled(ImVec2(X(a.x + a.hlx), Y(a.y + a.hly)), 4 * scale, kHandleColour); }
        if (i < last) { dl->AddLine(ImVec2(X(a.x), Y(a.y)), ImVec2(X(a.x + a.hrx), Y(a.y + a.hry)), kHandleColour); dl->AddCircleFilled(ImVec2(X(a.x + a.hrx), Y(a.y + a.hry)), 4 * scale, kHandleColour); }
      }
      for (const seq::BezierPoint& a : curve.bezier) {
        dl->AddRectFilled(ImVec2(X(a.x) - 4 * scale, Y(a.y) - 4 * scale), ImVec2(X(a.x) + 4 * scale, Y(a.y) + 4 * scale), kText);
        if (!a.smooth) dl->AddRect(ImVec2(X(a.x) - 6 * scale, Y(a.y) - 6 * scale), ImVec2(X(a.x) + 6 * scale, Y(a.y) + 6 * scale), kCurveColour);
      }
    }
    for (const double x : window.xs) dl->AddCircleFilled(ImVec2(X(x), Y(seq::curveAt(curve, x))), 3 * scale, kCellColour);
    dl->PopClipRect();
    if (!curve.bezier.empty() && canvasHovered && !held) { int index; char part = 0; hit(index, part); ImGui::SetMouseCursor(index >= 0 ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_Arrow); }

    // the shapes, and bezier (two rows, so the window stays as wide as the curve)
    int shown = 0;
    for (const std::string& shape : seq::curveShapes()) {
      if (textButton(shape.c_str(), !curve.custom && curve.bezier.empty() && shape == curve.shape)) {
        curve.shape = shape; curve.table = seq::shapeTable(shape, curve.bend); curve.custom = false; curve.bezier.clear(); curveChanged = true;
      }
      if (++shown != 3) ImGui::SameLine(0, 8 * scale);
    }
    if (textButton("bezier", !curve.bezier.empty()) && curve.bezier.empty()) {
      curve.bezier = seq::bezierFrom(curve.custom ? "s-curve" : curve.shape);
      seq::bezierFix(curve.bezier);
      curve.table = seq::bezierTable(curve.bezier);
      curve.custom = false;
      curveChanged = true;
    }
    const float labelWidth = 90 * scale;
    const auto slider = [&](const char* label, const char* id, double& value, float lo, float hi, float step, const char* format) {
      ImGui::TextUnformatted(label);
      ImGui::SameLine(labelWidth);
      ImGui::SetNextItemWidth(W - labelWidth);
      float v = static_cast<float>(value);
      if (ImGui::SliderFloat(id, &v, lo, hi, format)) {
        const double snapped = std::clamp(static_cast<double>(std::round(v / step) * step), static_cast<double>(lo), static_cast<double>(hi));
        if (snapped != value) { value = snapped; return true; }
      }
      return false;
    };
    if (slider("Bend", "##bend", curve.bend, -1, 1, 0.05f, "%.2f")) { curve.table = seq::shapeTable(curve.shape, curve.bend); curve.custom = false; curve.bezier.clear(); curveChanged = true; }
    curveChanged |= slider("Wave cycles", "##cycles", curve.cycles, 0, 8, 0.5f, "%.1f");
    curveChanged |= slider("Wave depth", "##depth", curve.depth, 0, 0.5f, 0.01f, "%.2f");
    curveChanged |= checkbox("include empty cells", &curve.empties);
    ImGui::SameLine();
    helpMark("Drag on the curve to draw your own. Dots are the cells that change. Bezier: drag anchors and handles, double-click adds or removes an anchor, Alt-click breaks or joins its handles.");
    if (textButton("Apply (Enter)", false, true)) accept = true;
    ImGui::SameLine(0, 14 * scale);
    if (textButton("Cancel (Esc)")) cancel = true;

    if (curveChanged) tryCurve(window, editor, doc, changed);
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput) {
      if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) accept = true;
      if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) cancel = true;
    }
    // a click elsewhere keeps the curve (as the web)
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) accept = true;
  }
  ImGui::End();
  if (!keepOpen) cancel = true;
  if (cancel) {
    if (window.applied && doc.undoLabel() == kLabel) { doc.undo(); changed = true; }
    window.message = "Interpolation cancelled.";
    close(window);
  } else if (accept) {
    window.message = window.applied ? "Interpolated." : window.message;
    close(window);
  }
  return changed;
}

}  // namespace wax::app
