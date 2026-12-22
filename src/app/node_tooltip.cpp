#include "app/node_tooltip.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

#include "app/insert_menu.h"
#include "app/node_help.h"
#include "app/theme.h"
#include "imgui.h"

namespace wax::app {
namespace {

#include "app/node_blurbs.inc"

std::string blurbOf(const std::string& type) {
  for (const auto& b : kNodeBlurbs) if (type == b.type) return b.blurb;
  return nodeSummary(type);
}

// What the picture shows. Most types take their insert-menu group's picture; a few have one of their own.
enum class Picture { Hit, Tone, Pluck, Noise, Sample, Envelope, Wobble, Steps, Filter, Eq, Dynamics, Modulation, Delay, Space, Reverb,
                     Spectral, Distortion, Fan, Speaker, Level, Notes, Route, Code, Operator };

Picture pictureOf(const std::string& type) {
  static const struct { const char* type; Picture picture; } kOwn[] = {
      {"djembe", Picture::Hit}, {"drumsynth", Picture::Hit}, {"drumsynth2", Picture::Hit}, {"bongo", Picture::Hit}, {"membrane", Picture::Hit},
      {"clap", Picture::Noise}, {"hat808", Picture::Noise}, {"hat2", Picture::Noise}, {"woodblock", Picture::Hit}, {"combperc", Picture::Hit},
      {"clang", Picture::Hit}, {"snarl", Picture::Noise}, {"piano", Picture::Pluck}, {"piano2", Picture::Pluck}, {"piano3", Picture::Pluck}, {"pianosim", Picture::Pluck}, {"pianostring", Picture::Pluck}, {"string", Picture::Pluck}, {"orrery", Picture::Wobble},
      {"jawharp", Picture::Pluck}, {"noise", Picture::Noise}, {"sampler", Picture::Sample}, {"granular", Picture::Sample},
      {"itchan", Picture::Sample}, {"modchan", Picture::Sample}, {"xmchan", Picture::Sample}, {"env", Picture::Envelope},
      {"env2", Picture::Envelope}, {"lfo", Picture::Wobble}, {"random", Picture::Steps}, {"voices", Picture::Fan}, {"out", Picture::Speaker},
      {"gain", Picture::Level}, {"mix", Picture::Level}, {"pan", Picture::Level}, {"vecmix", Picture::Level}, {"eq", Picture::Eq},
      {"follower", Picture::Envelope}, {"ctrl", Picture::Operator}, {"notetrig", Picture::Notes}, {"msg", Picture::Operator},
      {"oscout", Picture::Route}, {"sidechain", Picture::Route}, {"listen", Picture::Route}, {"bus-in", Picture::Route}};
  for (const auto& own : kOwn) if (type == own.type) return own.picture;
  const std::string group = menuGroupOf(type);
  static const struct { const char* group; Picture picture; } kGroups[] = {
      {"Synths", Picture::Tone}, {"Basic", Picture::Tone}, {"Modulators", Picture::Wobble}, {"Routing", Picture::Route},
      {"Filter & EQ", Picture::Filter}, {"Dynamics", Picture::Dynamics}, {"Modulation", Picture::Modulation}, {"Delay", Picture::Delay},
      {"Space", Picture::Space}, {"Reverb", Picture::Reverb}, {"Spectral", Picture::Spectral}, {"Distortion", Picture::Distortion},
      {"Code", Picture::Code}, {"Operators", Picture::Operator}, {"Notes", Picture::Notes}};
  for (const auto& g : kGroups) if (group == g.group) return g.picture;
  return Picture::Route;
}

const char* labelOf(Picture picture) {
  switch (picture) {
    case Picture::Hit: return "drum"; case Picture::Tone: return "synth"; case Picture::Pluck: return "struck string";
    case Picture::Noise: return "noise"; case Picture::Sample: return "samples"; case Picture::Envelope: return "envelope";
    case Picture::Wobble: return "modulator"; case Picture::Steps: return "random steps"; case Picture::Filter: return "filter";
    case Picture::Eq: return "equaliser"; case Picture::Dynamics: return "dynamics"; case Picture::Modulation: return "modulation";
    case Picture::Delay: return "delay"; case Picture::Space: return "space"; case Picture::Reverb: return "reverb";
    case Picture::Spectral: return "spectral"; case Picture::Distortion: return "distortion"; case Picture::Fan: return "voices";
    case Picture::Speaker: return "output"; case Picture::Level: return "level"; case Picture::Notes: return "notes";
    case Picture::Route: return "routing"; case Picture::Code: return "code"; case Picture::Operator: return "control";
  }
  return "";
}

// A curve through x from 0 to 1 (y from -1 to 1, up is +), drawn into the box.
template <typename F>
void curve(ImDrawList* dl, ImVec2 lo, ImVec2 hi, ImU32 colour, F f, int steps = 96, float thickness = 1.4f) {
  std::vector<ImVec2> points;
  for (int i = 0; i <= steps; i++) {
    const float x = static_cast<float>(i) / static_cast<float>(steps);
    const float y = std::clamp(f(x), -1.0f, 1.0f);
    points.push_back(ImVec2(lo.x + x * (hi.x - lo.x), (lo.y + hi.y) * 0.5f - y * (hi.y - lo.y) * 0.5f));
  }
  dl->AddPolyline(points.data(), static_cast<int>(points.size()), colour, ImDrawFlags_None, thickness);
}

float noise(float x) { return std::sin(x * 7919.0f) * std::cos(x * 3271.0f + 1.3f); }   // a fixed scribble, the same every frame

void drawPicture(ImDrawList* dl, Picture picture, ImVec2 lo, ImVec2 hi) {
  const ImU32 wave = IM_COL32(93, 202, 165, 255), second = IM_COL32(239, 159, 39, 255), dim = IM_COL32(120, 120, 120, 120);
  const float w = hi.x - lo.x, h = hi.y - lo.y;
  const ImVec2 mid(lo.x, (lo.y + hi.y) * 0.5f);
  const auto box = [&](float x0, float x1) { return std::pair(ImVec2(lo.x + x0 * w, lo.y), ImVec2(lo.x + x1 * w, hi.y)); };
  dl->AddLine(mid, ImVec2(hi.x, mid.y), dim);   // the zero line
  constexpr float pi = 3.14159265f;
  switch (picture) {
    case Picture::Hit: {   // a struck skin dying away, its pitch falling
      curve(dl, lo, ImVec2(lo.x + w * 0.62f, hi.y), wave, [&](float x) { return std::exp(-5 * x) * std::sin(2 * pi * (9 * x - 3 * x * x)); });
      const auto [a, b] = box(0.62f, 1.0f);
      curve(dl, a, b, second, [](float x) { return 0.8f - 1.4f * (1 - std::exp(-4 * x)); });
      break;
    }
    case Picture::Tone: curve(dl, lo, hi, wave, [&](float x) { const float p = std::fmod(x * 4, 1.0f); return 0.8f * (1 - 2 * p); }, 240); break;   // a saw
    case Picture::Pluck: curve(dl, lo, hi, wave, [&](float x) { return std::exp(-3 * x) * (0.7f * std::sin(2 * pi * 10 * x) + 0.3f * std::sin(2 * pi * 20.3f * x)); }, 240); break;
    case Picture::Noise: curve(dl, lo, hi, wave, [&](float x) { return 0.8f * std::exp(-2 * x) * noise(x); }, 200, 1.0f); break;
    case Picture::Sample: {
      for (int i = 0; i < 60; i++) {   // a recording's outline, with a playhead
        const float x = lo.x + w * static_cast<float>(i) / 60.0f, a = std::fabs(noise(i * 0.013f)) * (0.3f + 0.7f * std::exp(-static_cast<float>(i) / 30.0f)) * h * 0.45f;
        dl->AddLine(ImVec2(x, mid.y - a), ImVec2(x, mid.y + a), wave);
      }
      dl->AddLine(ImVec2(lo.x + w * 0.38f, lo.y), ImVec2(lo.x + w * 0.38f, hi.y), second, 1.5f);
      break;
    }
    case Picture::Envelope: curve(dl, lo, hi, second, [](float x) { return x < 0.08f ? -1 + 2 * x / 0.08f : x < 0.3f ? 1 - 0.8f * (x - 0.08f) / 0.22f : x < 0.7f ? 0.2f : 0.2f - 1.2f * (x - 0.7f) / 0.3f; }); break;
    case Picture::Wobble: curve(dl, lo, hi, second, [&](float x) { return 0.75f * std::sin(2 * pi * 2.5f * x); }); break;
    case Picture::Steps: curve(dl, lo, hi, second, [](float x) { return 0.8f * noise(std::floor(x * 8) * 0.37f); }, 400); break;
    case Picture::Filter: curve(dl, lo, hi, second, [](float x) { const float f = x / 0.55f; return x < 0.55f ? -0.2f + 0.7f * std::exp(-30 * (f - 1) * (f - 1)) : -0.2f + 0.7f * std::exp(-30 * (f - 1) * (f - 1)) - 3 * (x - 0.55f); }); break;
    case Picture::Eq: curve(dl, lo, hi, second, [&](float x) { return 0.35f * std::sin(2 * pi * 1.5f * x) * std::exp(-x) + 0.25f * std::exp(-80 * (x - 0.7f) * (x - 0.7f)); }); break;
    case Picture::Dynamics: {   // in against out: straight, then bending over at the threshold
      dl->AddLine(ImVec2(lo.x, hi.y), ImVec2(hi.x, lo.y), dim);
      curve(dl, lo, hi, second, [](float x) { const float in = x * 2 - 1; return in < 0.1f ? in : 0.1f + (in - 0.1f) * 0.25f; });
      break;
    }
    case Picture::Modulation:
      curve(dl, lo, hi, wave, [&](float x) { return 0.6f * std::sin(2 * pi * 5 * x); }, 160);
      curve(dl, lo, hi, second, [&](float x) { return 0.6f * std::sin(2 * pi * 5 * x + 1.2f * std::sin(2 * pi * x)); }, 160, 1.0f);
      break;
    case Picture::Delay:
      for (int i = 0; i < 6; i++) {   // the dry hit and its repeats, each quieter
        const float x = lo.x + w * (0.04f + 0.17f * static_cast<float>(i)), a = h * 0.45f * std::pow(0.62f, static_cast<float>(i));
        dl->AddLine(ImVec2(x, mid.y - a), ImVec2(x, mid.y + a), i == 0 ? wave : second, 2.0f);
      }
      break;
    case Picture::Reverb:
      for (int i = 0; i < 90; i++) {   // a dense tail
        const float x = lo.x + w * (0.03f + 0.95f * static_cast<float>(i) / 90.0f), a = h * 0.45f * std::exp(-static_cast<float>(i) / 28.0f) * (0.5f + 0.5f * std::fabs(noise(i * 0.021f)));
        dl->AddLine(ImVec2(x, mid.y - a), ImVec2(x, mid.y + a), i == 0 ? wave : second);
      }
      break;
    case Picture::Space: {   // a source placed round a listener
      const ImVec2 c(lo.x + w * 0.5f, mid.y);
      dl->AddCircle(c, h * 0.42f, dim, 32);
      dl->AddCircleFilled(c, 3.0f, wave);
      dl->AddCircleFilled(ImVec2(c.x + h * 0.42f * 0.7f, c.y - h * 0.42f * 0.7f), 4.0f, second);
      break;
    }
    case Picture::Spectral:
      for (int i = 0; i < 40; i++) {   // a spectrum as bars
        const float x = lo.x + w * static_cast<float>(i) / 40.0f, a = h * (0.15f + 0.8f * std::fabs(noise(i * 0.05f)) * std::exp(-static_cast<float>(i) / 25.0f));
        dl->AddRectFilled(ImVec2(x, hi.y - a), ImVec2(x + w / 50.0f, hi.y), i % 7 == 3 ? second : wave);
      }
      break;
    case Picture::Distortion:
      curve(dl, lo, hi, dim, [&](float x) { return 0.95f * std::sin(2 * pi * 2 * x); }, 120, 1.0f);
      curve(dl, lo, hi, second, [&](float x) { return 0.8f * std::tanh(3.0f * std::sin(2 * pi * 2 * x)); }, 120);
      break;
    case Picture::Fan:
      for (int i = 0; i < 5; i++) dl->AddLine(ImVec2(lo.x + w * 0.2f, mid.y), ImVec2(lo.x + w * 0.8f, lo.y + h * (0.1f + 0.2f * static_cast<float>(i))), wave, 1.4f);
      break;
    case Picture::Speaker:
      for (int i = 0; i < 12; i++) {   // a level meter
        const float x = lo.x + w * (0.05f + 0.075f * static_cast<float>(i));
        dl->AddRectFilled(ImVec2(x, mid.y - h * 0.25f), ImVec2(x + w * 0.05f, mid.y + h * 0.25f), i < 9 ? wave : i < 11 ? second : dim, 2);
      }
      break;
    case Picture::Level:
      curve(dl, lo, hi, dim, [&](float x) { return 0.9f * std::sin(2 * pi * 3 * x); }, 120, 1.0f);
      curve(dl, lo, hi, wave, [&](float x) { return 0.45f * std::sin(2 * pi * 3 * x); }, 120);
      break;
    case Picture::Notes:
      for (int i = 0; i < 7; i++) {   // a short run of notes
        const float x = lo.x + w * (0.05f + 0.13f * static_cast<float>(i)), y = lo.y + h * (0.75f - 0.1f * static_cast<float>((i * 3) % 6));
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w * 0.1f, y + h * 0.12f), i % 3 == 0 ? second : wave, 2);
      }
      break;
    case Picture::Route: case Picture::Code: case Picture::Operator:
      dl->AddLine(ImVec2(lo.x + w * 0.1f, mid.y), ImVec2(lo.x + w * 0.85f, mid.y), wave, 1.6f);   // a signal passing through
      dl->AddTriangleFilled(ImVec2(lo.x + w * 0.9f, mid.y), ImVec2(lo.x + w * 0.83f, mid.y - 5), ImVec2(lo.x + w * 0.83f, mid.y + 5), wave);
      dl->AddRect(ImVec2(lo.x + w * 0.4f, mid.y - h * 0.25f), ImVec2(lo.x + w * 0.6f, mid.y + h * 0.25f), second, 3, 0, 1.4f);
      break;
  }
}

}  // namespace

void drawNodeTooltip(const std::string& type) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const Picture picture = pictureOf(type);
  const float width = 240 * scale;
  ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0), ImVec2(width, FLT_MAX));
  ImGui::BeginTooltip();
  ImGui::TextUnformatted(type.c_str());
  const char* kind = labelOf(picture);
  ImGui::SameLine(width - ImGui::CalcTextSize(kind).x - ImGui::GetStyle().WindowPadding.x);
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "%s", kind);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float pictureW = width - 2 * ImGui::GetStyle().WindowPadding.x, pictureH = 54 * scale;
  ImGui::Dummy(ImVec2(pictureW, pictureH));
  drawPicture(ImGui::GetWindowDrawList(), picture, ImVec2(at.x + 2, at.y + 4 * scale), ImVec2(at.x + pictureW - 2, at.y + pictureH - 4 * scale));
  const std::string summary = blurbOf(type);
  if (!summary.empty()) {
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + pictureW);
    ImGui::PushStyleColor(ImGuiCol_Text, kDimText);
    ImGui::TextWrapped("%s", summary.c_str());
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
  }
  ImGui::EndTooltip();
}

}  // namespace wax::app
