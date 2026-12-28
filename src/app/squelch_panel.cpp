#include "app/squelch_panel.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <tuple>
#include <vector>

#include "app/param_panel.h"
#include "app/theme.h"
#include "app/units.h"
#include "app/widgets.h"
#include "core/node_registry.h"
#include "core/probe.h"
#include "imgui_internal.h"

namespace wax::app {
namespace {

struct PanelLine { short x1, y1, x2, y2; };
struct KnobStroke { float x1, y1, x2, y2; };
struct PanelButton { float x, y, w, h; };
enum class LabelInk { Grey, White, Red };
struct PanelLabel {
  float x, y, size;    // y is the middle of the letters
  float boxW, boxH;    // a grey tag behind it (0: none)
  bool centred;        // x is its middle (else its left)
  LabelInk ink;
  const char* text;
};
#include "app/squelch_panel_lines.inc"

// The part of the drawing shown: from its left and top edge, down to the keyboard or past it.
constexpr float kLeft = 4, kTop = 20, kWidth = 1102, kKnobsHeight = 268, kFullHeight = 533;
constexpr float kKeysFrom = 0.6f;    // the smallest size the keyboard is shown at
constexpr float kLargest = 0.95f;    // in the rack the panel grows no further
constexpr float kPi = 3.14159265f;
constexpr float kKeyStep = 59.5f;
constexpr int kFirstOctave = 2, kKeys = 13;

constexpr ImU32 grey(int v, int alpha = 255) { return IM_COL32(v, v, v, alpha); }
constexpr ImU32 kFace = IM_COL32(187, 190, 194, 255), kStroke = grey(34, 200), kSolid = grey(38);   // one flat grey, fine dark lines, and what is filled in
constexpr ImU32 kLetters = grey(48), kRedLetters = IM_COL32(168, 48, 36, 255), kColumnInk = IM_COL32(176, 72, 12, 255);   // (the last: a pattern column, as the rack's amber, readable here)
constexpr ImU32 kLampOn = IM_COL32(236, 38, 22, 255);

constexpr bool kBlack[kKeys] = {false, true, false, true, false, false, true, false, true, false, true, false, false};

// Where a key is, in the drawing's units.
float whiteKeyX(int key) { int before = 0; for (int k = 0; k < key; k++) before += kBlack[k] ? 0 : 1; return 249 + kKeyStep * static_cast<float>(before); }   // its left edge
float blackKeyX(int key) { return whiteKeyX(key) - 17; }

// The four modes on the panel, plain to mod: the angle of each one's dot, and where its name is.
struct ModePlace { float angle, x, y; };
constexpr ModePlace kModes[4] = {{0.786f, 530, 244}, {0.27f, 537, 223}, {-0.253f, 537, 195}, {-0.776f, 530, 173}};

// What the note lamps show: what the node says it is playing.
struct Playing { int note = -1; bool accent = false, slide = false; };

Playing playingNow(const Engine& engine, const std::string& instrumentId, const std::string& nodeId) {
  Playing now;
  const std::shared_ptr<PlayheadProbe> probe = const_cast<Engine&>(engine).runtime().playheads(instrumentId, nodeId);
  if (!probe) return now;
  probe->watch();
  for (const PlayheadVoice& voice : probe->read()) now = {voice.uid, (voice.slot & 1) != 0, (voice.slot & 2) != 0};
  return now;
}

class Panel {
public:
  Panel(SquelchPanelState& state, Document& doc, const Engine& engine, LiveRing& ring, const std::string& instrumentId, const GraphNode& node, ImVec2 at, float size)
      : state_(state), doc_(doc), engine_(engine), ring_(ring), instrument_(instrumentId), node_(node), at_(at), size_(size), type_(*builtinNodes().find(node.type)),
        dl_(ImGui::GetWindowDrawList()), now_(playingNow(engine, instrumentId, node.id)) {}

  bool changed = false;

  void knobs() {
    dl_->AddRectFilled(pos(kLeft, kTop), pos(kLeft + kWidth, kTop + kKnobsHeight), kFace);
    lines(kTopLines, std::size(kTopLines));
    labels(kTopLabels, std::size(kTopLabels));

    const struct { const char* param; const char* label; } top[] = {{"tune", "TUNING"}, {"cutoff", "CUT OFF FREQ."}, {"res", "RESONANCE"}, {"envmod", "ENV MOD"}, {"decay", "DECAY"}, {"accent", "ACCENT"}};
    for (int i = 0; i < 6; i++) knob(top[i].param, top[i].label, 330.55f + 81.65f * static_cast<float>(i), 82, KnobShape::Small, 37, 9);
    // squelch has no tempo or pattern group: those two knobs turn what it does have
    knob("slide", "SLIDE", 167, 217, KnobShape::Round, 145, 12);
    knob("drive", "DRIVE", 330, 217, KnobShape::Bar, 145, 12);
    modeKnob();
    knob("level", "VOLUME", 963, 217, KnobShape::Round, 145, 12);
    letters(122, 263, "SHORT", 9, kLetters, true);
    letters(211, 263, "LONG", 9, kLetters, true);
    waveSwitch();
    slider("vel", "VELOCITY", 661, 99);
    slider("rel", "RELEASE", 768, 100);
    lampWithMenu("acc", "ACCENT", 672, now_.accent);
    lampWithMenu("sld", "SLIDE", 770, now_.slide);
    nameSlot();
  }

  // Under the knobs: the whole of the drawing. The note keys play, DOWN and UP move them by an octave, RUN / STOP is the song's; the other
  // buttons are only drawn.
  void keyboard(bool songPlays) {
    fill(kLeft, 288, kWidth, kTop + kFullHeight - 288, kFace);
    lines(kKeyLines, std::size(kKeyLines));
    signs();

    int& octave = state_.octave.try_emplace(instrument_ + "/" + node_.id, kFirstOctave).first->second;
    const bool down = pressable("DOWN", 745, 411, 25, 46), downHeld = ImGui::IsItemActive();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The keys start at C-%d", octave);
    const bool up = pressable("UP", 804.5f, 411, 25, 46), upHeld = ImGui::IsItemActive();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The keys start at C-%d", octave);
    octave = std::clamp(octave + (up ? 1 : 0) - (down ? 1 : 0), 0, 7);
    if (pressable("RUN", 51, 412, 69, 46)) state_.runStop = true;
    const bool runHeld = ImGui::IsItemActive();
    for (const PanelButton& b : kButtons) if ((b.x == 745 && downHeld) || (b.x == 804.5f && upHeld) || (b.x == 51 && runHeld)) press(b.x, b.y, b.w, b.h);

    const int first = 12 * (octave + 1);
    const int pressed = keysPressed(first);
    const int sounding = pressed >= 0 ? pressed : now_.note;
    for (int key = 0; key < kKeys; key++) {
      // the note's own key, or in another octave the key of its name (never the upper C then)
      const bool lit = sounding >= 0 && (sounding == first + key || ((sounding < first || sounding >= first + kKeys) && key < 12 && sounding % 12 == key));
      const float centre = kBlack[key] ? blackKeyX(key) + 15 : whiteKeyX(key) + 29.5f;
      if (!lit) continue;
      press(centre - 12.5f, kBlack[key] ? 342.0f : 412.0f, 24, 45);
      lamp(centre, kBlack[key] ? 328.0f : 398.5f, true);
    }
    lamp(85.5f, 398.5f, songPlays);
    lamp(758.5f, 398.5f, octave < kFirstOctave);
    lamp(818, 398.5f, octave > kFirstOctave);
    lamp(878, 398.5f, now_.accent);
    lamp(938, 398.5f, now_.slide);
    labels(kKeyLabels, std::size(kKeyLabels));
  }

private:
  // ---- the drawing's units to the screen ----
  ImVec2 pos(float x, float y) const { return ImVec2(at_.x + (x - kLeft) * size_, at_.y + (y - kTop) * size_); }
  void fill(float x, float y, float w, float h, ImU32 colour, float round = 0) { dl_->AddRectFilled(pos(x, y), pos(x + w, y + h), colour, round * size_); }
  float pixels(float height) const { return std::max(8.0f, std::round(height * 1.28f * size_)); }   // (whole sizes at whole places: small letters stay crisp)
  void text(float x, float y, const char* what, float height, ImU32 ink) {
    const ImVec2 p = pos(x, y);
    dl_->AddText(ImGui::GetFont(), pixels(height), ImVec2(std::round(p.x), std::round(p.y)), ink, what);
  }
  float widthOf(const char* what, float height) const { return ImGui::GetFont()->CalcTextSizeA(pixels(height), FLT_MAX, 0, what).x / size_; }
  // Letters by their middle line, as the drawing gives them.
  void letters(float x, float y, const char* what, float height, ImU32 ink, bool centred) { text(centred ? x - widthOf(what, height) / 2 : x, y - pixels(height) / size_ / 2, what, height, ink); }

  void labels(const PanelLabel* list, std::size_t count) {
    for (std::size_t i = 0; i < count; i++) {
      const PanelLabel& l = list[i];
      letters(l.x, l.y, l.text, l.size, l.ink == LabelInk::Red ? kRedLetters : kLetters, l.centred);
    }
  }

  // The note signs: filled shapes, so many corners that they are cut into triangles by the draw list.
  void signs() {
    const struct { const ImVec2* points; std::size_t count; float x, y; } shapes[] = {
      {kSign1, std::size(kSign1), 759, -206}, {kSign1, std::size(kSign1), 813, -206}, {kSign2, std::size(kSign2), 806, -198}, {kSign3, std::size(kSign3), 878, -203},
      {kSign4, std::size(kSign4), 803, -75}, {kSign4, std::size(kSign4), 811, -75}, {kSign4, std::size(kSign4), 819, -75}};
    for (const auto& shape : shapes) {
      std::vector<ImVec2> points;
      for (std::size_t i = 0; i < shape.count; i++) points.push_back(pos(shape.points[i].x + shape.x, shape.points[i].y + shape.y));
      dl_->AddConcavePolyFilled(points.data(), static_cast<int>(points.size()), kLetters);
    }
    dl_->AddCircleFilled(pos(750, 342), 4 * size_, kLetters);
  }

  bool pressable(const char* id, float x, float y, float w, float h) {
    ImGui::SetCursorScreenPos(pos(x, y));
    return ImGui::InvisibleButton(id, ImVec2(w * size_, h * size_));
  }

  void lines(const PanelLine* list, std::size_t count) {   // hairlines: one pixel, on whole pixels where they are straight
    for (std::size_t i = 0; i < count; i++) {
      const ImVec2 a = pos(list[i].x1, list[i].y1), b = pos(list[i].x2, list[i].y2);
      if (list[i].x1 == list[i].x2 || list[i].y1 == list[i].y2) {
        const ImVec2 lo(std::floor(std::min(a.x, b.x)), std::floor(std::min(a.y, b.y))), hi(std::floor(std::max(a.x, b.x)), std::floor(std::max(a.y, b.y)));
        dl_->AddRectFilled(lo, ImVec2(hi.x + 1, hi.y + 1), kStroke);
      } else dl_->AddLine(a, b, kStroke, 1);
    }
  }

  // The drawing has a ring for every lamp: a lit one is filled, and glows a little.
  void lamp(float x, float y, bool on) {
    if (!on) return;
    dl_->AddCircleFilled(pos(x, y), 10.5f * size_, withAlpha(kLampOn, 60));
    dl_->AddCircleFilled(pos(x, y), 6 * size_, kLampOn);
  }

  void press(float x, float y, float w, float h) { fill(x, y, w, h, kSolid); }

  // ---- parameters ----
  const ParamSpec& spec(const char* param) const { return type_.params[static_cast<std::size_t>(type_.paramIndex(param))]; }
  ParamLinks links(const char* param) const { return paramLinks(*doc_.project().findInstrument(instrument_), node_, param); }
  ImU32 inkOf(const char* param) const { return links(param).exposed ? kColumnInk : kLetters; }

  void set(const char* param, double value, bool fold) {
    doc_.apply(std::make_unique<SetParam>(instrument_, node_.id, param, value), fold);
    changed = true;
  }

  // What is under the mouse shows its value in place of its name; its menu and hint are those of the rack. Call after the control's item.
  const char* faceOf(const char* param, const char* label, double value, bool over) {
    shown_ = displayValue(node_.type, spec(param), value);
    if (paramMenu(doc_, instrument_, node_, spec(param), links(param), shown_)) changed = true;
    return over ? shown_.c_str() : label;
  }

  enum class KnobShape { Small, Round, Bar };

  void knob(const char* param, const char* label, float x, float y, KnobShape shape, float labelY, float labelSize) {
    const ParamSpec& s = spec(param);
    const float reach = shape == KnobShape::Small ? 28.0f : 43.5f;
    double value = liveParam(engine_, instrument_, node_, s);
    ImGui::PushID(param);
    ImGui::SetCursorScreenPos(pos(x - reach, y - reach));
    ImGui::InvisibleButton("knob", ImVec2(2 * reach * size_, 2 * reach * size_));
    if (const DialMove move = dragDial(state_.dial, doc_, node_, s, value); move.moved) { set(param, move.value, move.fold); state_.dial.changed = ImGui::IsItemActive(); value = move.value; }
    const bool over = ImGui::IsItemHovered() || ImGui::IsItemActive();
    const char* face = faceOf(param, label, value, over);
    ImGui::PopID();
    letters(x, labelY, face, over ? labelSize * 1.15f : labelSize, inkOf(param), true);
    const bool steps = shape == KnobShape::Bar && s.isInt;   // (the mode: its places are the dots at its right)
    drawKnob(x, y, shape, steps ? kModes[std::clamp(static_cast<int>(std::lround(value)), 0, 3)].angle : kPi * (0.75f + 1.5f * static_cast<float>(paramToUnit(s, value))));
  }

  // The mode: the knob points at one of four dots, and the names beside them can be clicked too.
  void modeKnob() {
    knob("mode", "MODE", 493, 217, KnobShape::Bar, 145, 12);
    for (int i = 0; i < 4; i++) {
      ImGui::PushID(i);
      if (pressable("mode", kModes[i].x, kModes[i].y, 48, 18)) set("mode", i, false);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", choicesOf(node_.type, "mode")[static_cast<std::size_t>(i)].c_str());
      ImGui::PopID();
    }
  }

  // A knob in its author's own strokes, turned so that its pointer is at `angle`; only the pointer is filled in.
  void drawKnob(float x, float y, KnobShape shape, float angle) {
    const float turn = angle + kPi / 2, c = std::cos(turn), d = std::sin(turn);   // (the strokes have it pointing up)
    const auto at = [&](float a, float b) { return pos(x + a * c - b * d, y + a * d + b * c); };
    const auto draw = [&](const KnobStroke* strokes, std::size_t count) { for (std::size_t i = 0; i < count; i++) dl_->AddLine(at(strokes[i].x1, strokes[i].y1), at(strokes[i].x2, strokes[i].y2), kStroke, 1); };
    const auto pointer = [&](float from, float to) {
      ImVec2 corners[4] = {at(-2.5f, -from), at(2.5f, -from), at(2.5f, -to), at(-2.5f, -to)};
      for (ImVec2& corner : corners) { corner.x += 0.5f; corner.y += 0.5f; }   // (AddLine moves its lines by half a pixel, a filled shape stays where it is)
      dl_->AddConvexPolyFilled(corners, 4, kSolid);
    };
    if (shape == KnobShape::Small) { draw(kSmallKnob, std::size(kSmallKnob)); pointer(9, 19.5f); }
    else if (shape == KnobShape::Round) { draw(kRoundKnob, std::size(kRoundKnob)); pointer(12, 37); }
    else { draw(kBarKnob, std::size(kBarKnob)); pointer(19, 37); }
  }

  void waveSwitch() {   // in the slot under the drawing's two wave shapes: left the saw, right the square
    const bool square = liveParam(engine_, instrument_, node_, spec("wave")) >= 0.5;
    ImGui::PushID("wave");
    if (pressable("switch", 100, 34, 144, 76)) set("wave", square ? 0 : 1, false);
    if (ImGui::IsItemHovered() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) ImGui::SetTooltip("%s", square ? "square" : "saw");
    faceOf("wave", "", square ? 1 : 0, false);
    ImGui::PopID();
    grip(square ? 181.0f : 117.0f, 83, 60, 23);
  }

  // The sliding part of a switch or slider: a box with its middle line filled in.
  void grip(float x, float y, float w, float h) {
    fill(x, y, w, h, kFace);
    dl_->AddRect(pos(x, y), pos(x + w, y + h), kStroke);
    fill(x + w / 2 - 1.5f, y + 2, 3, h - 4, kSolid);
  }

  // A slider `width` long at `from`, its name and value over it. A double-click resets it.
  void slider(const char* param, const char* label, float from, float width) {
    constexpr float kGrip = 16;
    const ParamSpec& s = spec(param);
    double value = liveParam(engine_, instrument_, node_, s);
    ImGui::PushID(param);
    pressable("slider", from, 212, width, 32);
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { set(param, s.def, false); value = s.def; ImGui::ClearActiveID(); }
    else if (ImGui::IsItemActive()) {
      const double unit = std::clamp((ImGui::GetIO().MousePos.x - pos(from + kGrip / 2, 0).x) / ((width - kGrip) * size_), 0.0f, 1.0f), exact = paramFromUnit(s, unit);
      const double next = s.max <= 1 ? std::round(exact * 100) / 100 : exact;   // (hundredths are fine enough here, and short to read)
      if (next != value) { set(param, next, !ImGui::IsItemActivated() && state_.dial.changed); state_.dial.changed = true; value = next; }
    }
    if (ImGui::IsItemDeactivated()) state_.dial.changed = false;
    faceOf(param, "", value, false);
    ImGui::PopID();
    dl_->AddRect(pos(from, 222), pos(from + width, 238), kStroke);
    grip(from + (width - kGrip) * static_cast<float>(paramToUnit(s, value)), 217, kGrip, 26);
    letters(from, 209, label, 9, inkOf(param), false);
    letters(from + width - widthOf(shown_.c_str(), 9), 209, shown_.c_str(), 9, kLetters, false);
  }

  // The Acc and Sld columns: nothing to turn, but they have the menu of any parameter.
  void lampWithMenu(const char* param, const char* label, float x, bool on) {
    ImGui::PushID(param);
    pressable("lamp", x - 10, 164, 84, 24);
    if (ImGui::IsItemHovered() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) paramTooltip(node_.type, spec(param));
    faceOf(param, "", liveParam(engine_, instrument_, node_, spec(param)), false);
    ImGui::PopID();
    dl_->AddCircle(pos(x, 176), 6 * size_, kStroke);
    lamp(x, 176, on);
    letters(x + 13, 176, label, 10, inkOf(param), false);
  }

  // The name, and beside it the button that takes the panel out of the rack or puts it back.
  void nameSlot() {
    letters(920, 91.5f, node_.id.c_str(), std::min(14.0f, 14 * 165 / std::max(165.0f, widthOf(node_.id.c_str(), 14))), kLetters, true);
    const std::string key = instrument_ + "/" + node_.id;
    const bool out = state_.inWindow.count(key) > 0;
    if (pressable("move", 1010, 78, 32, 27) && !state_.inWindow.erase(key)) state_.inWindow.insert(key);
    const bool over = ImGui::IsItemHovered();
    if (over) ImGui::SetTooltip("%s", out ? "Back into the rack" : "Show in a window");
    const ImU32 ink = over ? grey(0) : grey(70);
    const float w = std::max(1.0f, 1.5f * size_);
    // a box open at its corner, and an arrow through it: out of it, or back in
    const ImVec2 box[5] = {pos(1025, 85), pos(1018, 85), pos(1018, 99), pos(1032, 99), pos(1032, 92)};
    dl_->AddPolyline(box, 5, ink, 0, w);
    const ImVec2 tip = out ? pos(1024, 93) : pos(1035, 82), tail = out ? pos(1035, 82) : pos(1024, 93);
    dl_->AddLine(tail, tip, ink, w);
    const float s = (out ? 1.0f : -1.0f) * 6 * size_;
    dl_->AddLine(tip, ImVec2(tip.x + s, tip.y), ink, w);
    dl_->AddLine(tip, ImVec2(tip.x, tip.y - s), ink, w);
  }

  // The drawn keys, played with the mouse (held down, it can move from key to key). Returns the note held, or -1.
  int keysPressed(int first) {
    ImGui::SetCursorScreenPos(pos(247, 317));
    ImGui::InvisibleButton("keys", ImVec2(479 * size_, 149 * size_));
    int note = -1;
    if (ImGui::IsItemActive()) {
      const ImVec2 mouse = ImGui::GetIO().MousePos;
      const float x = (mouse.x - at_.x) / size_ + kLeft, y = (mouse.y - at_.y) / size_ + kTop;
      for (int key = 0; key < kKeys && note < 0; key++) if (kBlack[key] && y < 405 && x >= blackKeyX(key) && x < blackKeyX(key) + 30) note = first + key;
      for (int key = 0; key < kKeys && note < 0; key++) if (!kBlack[key] && x >= whiteKeyX(key) && x < whiteKeyX(key) + kKeyStep) note = first + key;
      if (note < 0 || note > 127) note = state_.playing;   // (off the keys with the button down: the last one holds)
      if (note != state_.playing) {
        if (state_.playing >= 0) ring_.push({LiveCommand::NoteOff, state_.playing, 0});
        ring_.push(noteOnFor(instrument_, note, 0.8));
        state_.playing = note;
        state_.playingOn = instrument_;
      }
    }
    return state_.playingOn == instrument_ ? note : -1;
  }

  SquelchPanelState& state_;
  Document& doc_;
  const Engine& engine_;
  LiveRing& ring_;
  const std::string& instrument_;
  const GraphNode& node_;
  ImVec2 at_;
  float size_;
  const NodeType& type_;
  ImDrawList* dl_;
  Playing now_;
  std::string shown_;   // the last value asked for, as text
};

}  // namespace

SquelchPanelFit fitSquelchPanel(float height, float scale) {
  if (height >= kFullHeight * kKeysFrom * scale) return {std::min(height / kFullHeight, kLargest * scale), true};
  return {std::min(height / kKnobsHeight, kLargest * scale), false};
}

float squelchPanelWidth(float size) { return kWidth * size; }

bool drawSquelchPanel(SquelchPanelState& state, Document& doc, const Engine& engine, LiveRing& ring, bool songPlays, const std::string& instrumentId, const GraphNode& node, ImVec2 at, SquelchPanelFit fit) {
  ImGui::PushID("squelchpanel");
  Panel panel(state, doc, engine, ring, instrumentId, node, at, fit.size);
  panel.knobs();
  if (fit.keys) panel.keyboard(songPlays);
  ImGui::PopID();
  return panel.changed;
}

bool drawSquelchWindows(SquelchPanelState& state, Document& doc, Engine& engine, LiveRing& ring, bool songPlays, bool shown) {
  if (state.playing >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {   // the drawn key is let go (wherever the panel is, or was)
    ring.push({LiveCommand::NoteOff, state.playing, 0});
    state.playing = -1;
  }
  bool changed = false;
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const std::set<std::string> open = state.inWindow;   // (a window's own button takes it out of the list)
  for (const std::string& key : open) {
    const std::size_t slash = key.rfind('/');
    const std::string instrumentId = key.substr(0, slash), nodeId = key.substr(slash + 1);
    const Instrument* instrument = doc.project().findInstrument(instrumentId);
    const GraphNode* node = nullptr;
    if (instrument) for (const GraphNode& n : instrument->graph.nodes) if (n.id == nodeId && n.type == "squelch") node = &n;
    if (!node) { state.inWindow.erase(key); continue; }   // (the node or its machine is gone)
    if (!shown) continue;

    // the window keeps the drawing's shape: its width is what the mouse sets
    const float bar = ImGui::GetFrameHeight(), first = std::min(scale, 0.72f * ImGui::GetIO().DisplaySize.x / kWidth);
    ImGui::SetNextWindowSize(ImVec2(kWidth * first, kFullHeight * first + bar), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x / 2, ImGui::GetIO().DisplaySize.y * 0.4f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    float titleBar = bar;
    ImGui::SetNextWindowSizeConstraints(ImVec2(500 * scale, 200 * scale), ImVec2(kWidth * 2 * scale, FLT_MAX), [](ImGuiSizeCallbackData* data) {
      data->DesiredSize.y = data->DesiredSize.x * kFullHeight / kWidth + *static_cast<float*>(data->UserData);
    }, &titleBar);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool keep = true;
    const std::string title = instrumentId + " \xC2\xB7 " + nodeId + "###squelch " + key;
    const bool visible = ImGui::Begin(title.c_str(), &keep, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (visible) changed |= drawSquelchPanel(state, doc, engine, ring, songPlays, instrumentId, *node, ImVec2(ImGui::GetWindowPos().x, ImGui::GetWindowPos().y + bar), {ImGui::GetWindowWidth() / kWidth, true});
    ImGui::End();
    if (!keep) state.inWindow.erase(key);   // closed: back into the rack
  }
  return changed;
}

}  // namespace wax::app
