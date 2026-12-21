#include "app/circuit_symbols.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <vector>

namespace wax::app {

float circuitHeight(int rows) { return std::max(static_cast<float>(rows) * 16 + 8, 40.0f); }

namespace {

constexpr float kPi = 3.14159265f;

// A cell in web pixels, drawn at screen positions: the symbols are written as the web's circuit.js writes them.
struct Pen {
  ImDrawList* dl;
  ImVec2 origin;   // the cell's top left, on screen
  float s;         // screen pixels per web pixel
  ImU32 colour;
  float thick;
  float x, y, w, h;   // the cell in web pixels (x = y = 0)

  ImVec2 at(float px, float py) const { return ImVec2(origin.x + px * s, origin.y + py * s); }
  void path(const std::vector<ImVec2>& pts, bool close = false) const {
    std::vector<ImVec2> screen;
    for (const ImVec2& p : pts) screen.push_back(at(p.x, p.y));
    dl->AddPolyline(screen.data(), static_cast<int>(screen.size()), colour, close ? ImDrawFlags_Closed : ImDrawFlags_None, thick);
  }
  void line(float x0, float y0, float x1, float y1) const { path({ImVec2(x0, y0), ImVec2(x1, y1)}); }
  void ring(float cx, float cy, float r) const { dl->AddCircle(at(cx, cy), r * s, colour, 32, thick); }
  void rect(float x0, float y0, float x1, float y1) const { dl->AddRect(at(x0, y0), at(x1, y1), colour, 0, 0, thick); }
  void wave(float cx, float cy, float ww, float hh, const std::function<float(float)>& fn, int steps = 28) const {
    std::vector<ImVec2> pts;
    for (int i = 0; i <= steps; i++) { const float t = static_cast<float>(i) / steps; pts.push_back(ImVec2(cx - ww / 2 + t * ww, cy - fn(t) * hh / 2)); }
    path(pts);
  }
  // the short wires from the cell's edges to the symbol (a side without one: NAN)
  void leads(float l, float r) const {
    const float cy = h / 2;
    if (!std::isnan(l)) line(0, cy, l, cy);
    if (!std::isnan(r)) line(r, cy, w, cy);
  }
  void box(float inset = 8) const { rect(inset, 4, w - inset, h - 4); }
};

using Symbol = std::function<void(const Pen&)>;
constexpr float kNone = std::numeric_limits<float>::quiet_NaN();

// a source: a circle with what it makes inside, a lead out to the right
Symbol source(std::function<void(const Pen&, float, float, float)> inside) {
  return [inside](const Pen& p) {
    const float cx = p.w / 2, cy = p.h / 2, r = std::min(p.w, p.h) / 2 - 4;
    p.ring(cx, cy, r);
    p.leads(kNone, cx + r);
    inside(p, cx, cy, r);
  };
}
// an operator: a small circle with a sign (a summing junction, a multiplier)
Symbol junction(char sign) {
  return [sign](const Pen& p) {
    const float cx = p.w / 2, cy = p.h / 2, r = std::min(13.0f, p.h / 2 - 3);
    p.ring(cx, cy, r);
    p.leads(cx - r, cx + r);
    const float s = r * 0.55f;
    if (sign == '+') { p.line(cx - s, cy, cx + s, cy); p.line(cx, cy - s, cx, cy + s); }
    else if (sign == 'x') { const float k = s * 0.75f; p.line(cx - k, cy - k, cx + k, cy + k); p.line(cx - k, cy + k, cx + k, cy - k); }
    else p.path({ImVec2(cx + s * 0.6f, cy - s), ImVec2(cx - s * 0.6f, cy - s), ImVec2(cx + s * 0.1f, cy), ImVec2(cx - s * 0.6f, cy + s), ImVec2(cx + s * 0.6f, cy + s)});   // sigma
  };
}
// a filter: the block with stacked tildes, the crossed ones being what it takes away
Symbol filterSymbol(std::vector<int> crossed, int rungs = 3) {
  return [crossed, rungs](const Pen& p) {
    p.box();
    p.leads(8, p.w - 8);
    const float cx = p.w / 2, top = 4, inner = p.h - 8, tw = p.w - 28;
    for (int i = 0; i < rungs; i++) {
      const float cy = top + inner * static_cast<float>(i + 1) / static_cast<float>(rungs + 1);
      p.wave(cx, cy, tw, 4, [](float t) { return std::sin(t * kPi * 2); }, 14);
      if (std::find(crossed.begin(), crossed.end(), i) != crossed.end()) p.line(cx - 4, cy + 4, cx + 4, cy - 4);
    }
  };
}
// a shaper: the block with its transfer curve, drawn on a small cross of axes
Symbol shaper(std::function<float(float)> fn) {
  return [fn](const Pen& p) {
    p.box();
    p.leads(8, p.w - 8);
    const float cx = p.w / 2, cy = p.h / 2, s = std::min(p.w - 24, p.h - 14) / 2;
    Pen faint = p;
    faint.colour = (p.colour & 0x00FFFFFF) | (static_cast<ImU32>(((p.colour >> 24) & 0xFF) * 0.4f) << 24);
    faint.line(cx - s, cy, cx + s, cy);
    faint.line(cx, cy - s, cx, cy + s);
    std::vector<ImVec2> pts;
    for (int i = 0; i <= 24; i++) { const float u = static_cast<float>(i) / 12 - 1; pts.push_back(ImVec2(cx + u * s, cy - fn(u) * s)); }
    p.path(pts);
  };
}
// a control: a potentiometer (a resistor with the wiper's arrow), its lead out to the right
Symbol pot(bool arrow) {
  return [arrow](const Pen& p) {
    const float cy = p.h / 2, l = 12, r = p.w - 10;
    const int zig = 6;
    std::vector<ImVec2> pts = {ImVec2(6, cy), ImVec2(l, cy)};
    for (int i = 0; i < zig; i++) pts.push_back(ImVec2(l + (r - l) * (static_cast<float>(i) + 0.5f) / zig, cy + (i % 2 ? 5.0f : -5.0f)));
    pts.push_back(ImVec2(r, cy));
    pts.push_back(ImVec2(p.w, cy));
    p.path(pts);
    if (arrow) {
      const float m = p.w / 2;
      p.line(m - 9, cy + 11, m + 9, cy - 11);
      p.line(m + 9, cy - 11, m + 3, cy - 10);
      p.line(m + 9, cy - 11, m + 8, cy - 5);
    }
  };
}
// a modulator: the block (like a chip) with the shape it makes
Symbol chip(std::function<void(const Pen&, float, float, float, float)> fn) {
  return [fn](const Pen& p) {
    p.box(10);
    p.leads(kNone, p.w - 10);
    fn(p, p.w / 2, p.h / 2, p.w - 30, std::min(p.h - 18, 16.0f));
  };
}

const std::map<std::string, Symbol>& symbols() {
  static const std::map<std::string, Symbol> table = {
      {"osc", source([](const Pen& p, float cx, float cy, float r) { p.wave(cx, cy, r * 1.3f, r * 0.9f, [](float t) { return std::sin(t * kPi * 2); }); })},
      {"spreadosc", source([](const Pen& p, float cx, float cy, float r) {
         p.wave(cx, cy - 2, r * 1.3f, r * 0.6f, [](float t) { return std::sin(t * kPi * 2); });
         p.wave(cx, cy + 3, r * 1.3f, r * 0.6f, [](float t) { return std::sin(t * kPi * 2 + 1); });
       })},
      {"pulsetrain", source([](const Pen& p, float cx, float cy, float r) {
         const float a = r * 0.6f, b = r * 0.35f;
         p.path({ImVec2(cx - a, cy + b), ImVec2(cx - a * 0.4f, cy + b), ImVec2(cx - a * 0.4f, cy - b), ImVec2(cx + a * 0.2f, cy - b), ImVec2(cx + a * 0.2f, cy + b), ImVec2(cx + a, cy + b)});
       })},
      {"noise", source([](const Pen& p, float cx, float cy, float r) {
         const float k[] = {0.2f, -0.7f, 0.5f, -0.3f, 0.9f, -0.5f, 0.1f, -0.9f, 0.6f, -0.2f};
         std::vector<ImVec2> pts;
         for (int i = 0; i < 10; i++) pts.push_back(ImVec2(cx - r * 0.65f + static_cast<float>(i) * r * 1.3f / 9, cy - k[i] * r * 0.45f));
         p.path(pts);
       })},
      {"lfo", source([](const Pen& p, float cx, float cy, float r) { p.wave(cx, cy, r * 1.3f, r * 0.9f, [](float t) { return std::sin(t * kPi); }); })},
      {"random", source([](const Pen& p, float cx, float cy, float r) {
         const float a = r * 0.65f, steps[] = {0.4f, -0.5f, 0.7f, -0.1f};
         std::vector<ImVec2> pts;
         for (int i = 0; i < 4; i++) {
           pts.push_back(ImVec2(cx - a + static_cast<float>(i) * a / 2, cy - steps[i] * r * 0.5f));
           pts.push_back(ImVec2(cx - a + static_cast<float>(i + 1) * a / 2, cy - steps[i] * r * 0.5f));
         }
         p.path(pts);
       })},
      {"env", chip([](const Pen& p, float cx, float cy, float w, float h) {
         p.path({ImVec2(cx - w / 2, cy + h / 2), ImVec2(cx - w / 4, cy - h / 2), ImVec2(cx, cy), ImVec2(cx + w / 4, cy), ImVec2(cx + w / 2, cy + h / 2)});
       })},
      {"env2", chip([](const Pen& p, float cx, float cy, float w, float h) {
         p.path({ImVec2(cx - w / 2, cy + h / 2), ImVec2(cx - w / 3, cy - h / 2), ImVec2(cx - w / 8, cy - h / 6), ImVec2(cx + w / 6, cy), ImVec2(cx + w / 4, cy), ImVec2(cx + w / 2, cy + h / 2)});
       })},
      {"filter", filterSymbol({0})},   // lowpass: the top (high) tilde crossed
      {"ladder", filterSymbol({0, 1}, 4)},
      {"twin", filterSymbol({0, 2})},
      {"sweep", filterSymbol({1})},
      {"eq", filterSymbol({})},
      {"comb", [](const Pen& p) {
         p.box();
         p.leads(8, p.w - 8);
         const float base = p.h / 2 + 7;
         for (int i = 0; i < 5; i++) { const float tx = 16 + static_cast<float>(i) * (p.w - 32) / 4; p.line(tx, base, tx, base - 13); }
         p.line(14, base, p.w - 14, base);
       }},
      {"dcblock", [](const Pen& p) {   // a capacitor in series
         const float cx = p.w / 2, cy = p.h / 2;
         p.leads(cx - 3, cx + 3);
         p.line(cx - 3, cy - 10, cx - 3, cy + 10);
         p.line(cx + 3, cy - 10, cx + 3, cy + 10);
       }},
      {"gain", [](const Pen& p) {   // an amplifier
         const float cy = p.h / 2, l = 12, r = p.w - 10, s = std::min(14.0f, p.h / 2 - 3);
         p.leads(l, r);
         p.path({ImVec2(l, cy - s), ImVec2(r, cy), ImVec2(l, cy + s)}, true);
       }},
      {"pan", [](const Pen& p) {   // an amplifier that forks
         const float cy = p.h / 2, l = 10, r = p.w - 18, s = std::min(12.0f, p.h / 2 - 3);
         p.leads(l, kNone);
         p.path({ImVec2(l, cy - s), ImVec2(r, cy), ImVec2(l, cy + s)}, true);
         p.path({ImVec2(r, cy), ImVec2(p.w - 8, cy - 7), ImVec2(p.w, cy - 7)});
         p.path({ImVec2(r, cy), ImVec2(p.w - 8, cy + 7), ImVec2(p.w, cy + 7)});
       }},
      {"mix", junction('S')},
      {"vecmix", junction('S')},
      {"add", junction('+')},
      {"times", junction('x')},
      {"ringmod", junction('x')},
      {"distortion", [](const Pen& p) {   // two diodes back to back, clipping to ground
         const float cx = p.w / 2, cy = p.h / 2;
         p.leads(8, p.w - 8);
         p.line(8, cy, p.w - 8, cy);
         p.line(cx, cy, cx, cy + 4);
         p.path({ImVec2(cx - 5, cy + 4), ImVec2(cx + 5, cy + 4), ImVec2(cx, cy + 11)}, true);
         p.line(cx - 5, cy + 11, cx + 5, cy + 11);
         p.line(cx - 6, cy + 15, cx + 6, cy + 15);
         p.line(cx - 3, cy + 18, cx + 3, cy + 18);
       }},
      {"saturator", shaper([](float u) { return std::tanh(u * 2.2f) / std::tanh(2.2f); })},
      {"waveshaper", shaper([](float u) { const float k = std::sin(u * kPi / 2); return k * k * k * 0.4f + u * 0.6f; })},
      {"wavefolder", shaper([](float u) { return std::sin(u * kPi * 1.5f) * 0.9f; })},
      {"crusher", shaper([](float u) { return std::round(u * 3) / 3; })},
      {"range", shaper([](float u) { return 0.2f + u * 0.6f; })},
      {"follower", [](const Pen& p) {   // a diode into a capacitor: an envelope detector
         const float cy = p.h / 2, cx = p.w / 2 - 4;
         p.leads(cx - 6, cx + 5);
         p.path({ImVec2(cx - 6, cy - 6), ImVec2(cx + 4, cy), ImVec2(cx - 6, cy + 6)}, true);
         p.line(cx + 5, cy - 6, cx + 5, cy + 6);
         p.line(cx + 14, cy, cx + 14, cy + 6);
         p.line(cx + 9, cy + 6, cx + 19, cy + 6);
         p.line(cx + 9, cy + 10, cx + 19, cy + 10);
       }},
      {"int", pot(false)},
      {"float", pot(false)},
      {"ctrl", pot(true)},
      {"bildout", [](const Pen& p) {   // the patch's out: a speaker
         const float cy = p.h / 2, l = 14;
         p.leads(l, kNone);
         p.path({ImVec2(l, cy - 6), ImVec2(l + 8, cy - 6), ImVec2(l + 8, cy + 6), ImVec2(l, cy + 6)}, true);
         p.path({ImVec2(l + 8, cy - 6), ImVec2(l + 20, cy - 14), ImVec2(l + 20, cy + 14), ImVec2(l + 8, cy + 6)});
       }},
  };
  return table;
}

}  // namespace

void drawCircuitSymbol(ImDrawList* dl, const std::string& type, ImVec2 min, ImVec2 max, ImU32 colour, float thickness, float scale) {
  Pen pen{dl, min, scale, colour, thickness, 0, 0, (max.x - min.x) / scale, (max.y - min.y) / scale};
  const auto found = symbols().find(type);
  if (found != symbols().end()) found->second(pen);
  else pen.box();   // (a block without a symbol yet)
}

}  // namespace wax::app
