#include "app/master_waterfall.h"

#include "app/config.h"
#include "app/theme.h"
#include "nodes/fft.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace wax::app {

namespace {

constexpr int kSize = 4096;              // samples per spectrum
constexpr int kPoints = 160;             // points along each line, spaced evenly in log frequency
constexpr double kLow = 25, kHigh = 20000;
constexpr int kLines = 36;               // lines kept (the newest in front)
constexpr double kEveryMs = 33;          // a new line about 30 times a second
constexpr double kFloorDb = -66, kTopDb = -6;

double frequencyAt(int point) { return kLow * std::pow(kHigh / kLow, static_cast<double>(point) / (kPoints - 1)); }
float pointOf(double hz) { return static_cast<float>(std::log(hz / kLow) / std::log(kHigh / kLow)); }   // 0..1 along a line

struct Waterfall {
  std::deque<std::array<float, kPoints>> lines;   // heights 0..1, newest at the back of the deque
  std::array<float, kPoints> smooth{};
  std::size_t lastWritten = 0;
  std::chrono::steady_clock::time_point lastLine{};
  std::vector<float> samples = std::vector<float>(kSize);
  std::vector<double> re = std::vector<double>(kSize), im = std::vector<double>(kSize), window = std::vector<double>(kSize);
  Waterfall() {
    for (int i = 0; i < kSize; i++) window[static_cast<std::size_t>(i)] = 0.5 - 0.5 * std::cos(2 * 3.14159265358979323846 * i / (kSize - 1));
  }
};

// A new line from the newest output: the spectrum (Hann window), each point the power of the bins it covers (between the two nearest, low
// down), with a gentle lift towards the highs so a mix doesn't just slope away, smoothed a little along the line (a ridge, not grass) and
// over time (it breathes rather than flickers).
void addLine(Waterfall& w, double sampleRate) {
  const FftPlan& plan = fftPlan(kSize);
  for (int i = 0; i < kSize; i++) { w.re[static_cast<std::size_t>(i)] = w.samples[static_cast<std::size_t>(i)] * w.window[static_cast<std::size_t>(i)]; w.im[static_cast<std::size_t>(i)] = 0; }
  plan.run(w.re.data(), w.im.data());
  const double binHz = sampleRate / kSize, norm = 4.0 / kSize;   // (a full-scale sine reads about 0 dB)
  const auto magnitude = [&](int bin) { const std::size_t b = static_cast<std::size_t>(std::clamp(bin, 1, kSize / 2 - 1)); return std::hypot(w.re[b], w.im[b]) * norm; };
  std::array<float, kPoints> fresh{};
  for (int p = 0; p < kPoints; p++) {
    const double f = frequencyAt(p), lo = frequencyAt(std::max(0, p - 1)), hi = frequencyAt(std::min(kPoints - 1, p + 1));
    const int b0 = static_cast<int>(std::floor((f + lo) / 2 / binHz)), b1 = static_cast<int>(std::ceil((f + hi) / 2 / binHz));
    double m = 0;
    if (b1 - b0 <= 1) {   // finer than the bins: between the two nearest
      const double at = f / binHz, t = at - std::floor(at);
      m = magnitude(static_cast<int>(at)) * (1 - t) + magnitude(static_cast<int>(at) + 1) * t;
    } else {   // the bins' power added up (a band's loudness, so wide bands up high don't read quieter)
      double power = 0;
      for (int b = b0; b <= b1; b++) power += magnitude(b) * magnitude(b);
      m = std::sqrt(power);
    }
    const double db = 20 * std::log10(m + 1e-9) + 1.5 * std::log2(f / 1000);   // +1.5 dB an octave around 1 kHz
    fresh[static_cast<std::size_t>(p)] = static_cast<float>(std::clamp((db - kFloorDb) / (kTopDb - kFloorDb), 0.0, 1.0));
  }
  for (int pass = 0; pass < 4; pass++) {   // along the line: each point with its neighbours (1/4, 1/2, 1/4)
    std::array<float, kPoints> was = fresh;
    for (int p = 1; p + 1 < kPoints; p++) fresh[static_cast<std::size_t>(p)] = 0.25f * was[static_cast<std::size_t>(p - 1)] + 0.5f * was[static_cast<std::size_t>(p)] + 0.25f * was[static_cast<std::size_t>(p + 1)];
  }
  std::array<float, kPoints> line{};
  for (std::size_t p = 0; p < static_cast<std::size_t>(kPoints); p++) {
    w.smooth[p] += (fresh[p] - w.smooth[p]) * (fresh[p] > w.smooth[p] ? 0.7f : 0.35f);
    line[p] = w.smooth[p];
  }
  w.lines.push_back(line);
  while (w.lines.size() > static_cast<std::size_t>(kLines)) w.lines.pop_front();
}


// The picture of one output into [min, max]; `labels`: the frequencies along the front (the big one has them, the small ones not).
void drawWaterfall(Waterfall& w, ImDrawList* dl, ImVec2 min, ImVec2 max, OutputTap& tap, double sampleRate, bool playing, bool labels) {
  tap.watch();
  const auto now = std::chrono::steady_clock::now();
  if (tap.written() != w.lastWritten && std::chrono::duration<double, std::milli>(now - w.lastLine).count() >= kEveryMs && tap.latest(w.samples.data(), kSize)) {
    w.lastWritten = tap.written();
    w.lastLine = now;
    addLine(w, sampleRate > 0 ? sampleRate : 48000);
  }
  const float strength = (playing ? 1.0f : 0.55f) * settings().patternBackdrop * 2;   // (the backdrop slider's middle is the look it was made with)
  if (w.lines.empty() || strength <= 0) return;

  // Drawn as a 3D plot at an angle: frequency runs along the ground down to the right at 30 degrees, time runs back up to the right at 30
  // degrees (the newest line in front), and the level stands straight up from the ground. Older lines are fainter and thinner.
  const float width = max.x - min.x, height = max.y - min.y, scale = ImGui::GetStyle().FontScaleDpi;
  constexpr float kCos = 0.8660254f, kSin = 0.5f;
  // the frequency axis's length and the depth's, fitted to the area: across, (L + D) cos; down, (L + D) sin + the highest level
  const float across = 0.86f * width, freqShare = 0.72f;
  float lengthF = across * freqShare / kCos, depth = across * (1 - freqShare) / kCos, high = 0.30f * height;
  const float tall = (lengthF + depth) * kSin + high;
  if (tall > 0.86f * height) { const float shrink = 0.86f * height / tall; lengthF *= shrink; depth *= shrink; high *= shrink; }
  const float usedW = (lengthF + depth) * kCos, usedH = (lengthF + depth) * kSin + high;
  const ImVec2 front(min.x + (width - usedW) / 2, min.y + (height - usedH) / 2 + high + depth * kSin);   // where the newest line starts (its low end)
  const auto ground = [&](float along, float back) { return ImVec2(front.x + (along * lengthF + back * depth) * kCos, front.y + (along * lengthF - back * depth) * kSin); };
  static std::vector<ImVec2> line(kPoints), floorLine(kPoints);
  dl->PushClipRect(min, max, true);
  const int count = static_cast<int>(w.lines.size());
  for (int k = 0; k < count; k++) {   // the oldest first (furthest back), so the newer lines lie over them
    if (!labels && (count - 1 - k) % 3 != 0) continue;   // (small: every third line, so it doesn't fill in)
    const float back = static_cast<float>(count - 1 - k) / (kLines - 1);   // 0 for the newest
    const std::array<float, kPoints>& h = w.lines[static_cast<std::size_t>(k)];
    for (int p = 0; p < kPoints; p++) {
      const ImVec2 g = ground(static_cast<float>(p) / (kPoints - 1), back);
      floorLine[static_cast<std::size_t>(p)] = g;
      line[static_cast<std::size_t>(p)] = ImVec2(g.x, g.y - h[static_cast<std::size_t>(p)] * high);
    }
    // the face under the line hides the lines behind it (plain quads: no blended edges to show as seams between them)
    const ImDrawListFlags flags = dl->Flags;
    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    for (int p = 0; p + 1 < kPoints; p++) {
      const std::size_t i = static_cast<std::size_t>(p);
      dl->AddQuadFilled(line[i], line[i + 1], ImVec2(floorLine[i + 1].x, floorLine[i + 1].y + 1), ImVec2(floorLine[i].x, floorLine[i].y + 1), kBg);
    }
    dl->Flags = flags;
    const float near = 1 - back;
    const int alpha = std::min(255, static_cast<int>((10 + 70 * near * near + (k == count - 1 ? 40 : 0)) * strength));
    const float thick = (k == count - 1 ? 2.2f : 0.8f + 0.7f * near) * (labels ? 1.0f : 0.6f);   // (small: thinner)
    dl->AddPolyline(line.data(), kPoints, textAlpha(labels ? alpha : alpha * 3 / 4), 0, thick * scale);
  }
  if (!labels) { dl->PopClipRect(); return; }
  // where the frequencies are, along the front edge of the ground
  const int labelAlpha = std::min(255, static_cast<int>(70 * strength));
  ImFont* font = ImGui::GetFont();
  const float size = 12 * scale;
  for (const auto& [hz, text] : {std::pair{63.0, "63"}, std::pair{250.0, "250"}, std::pair{1000.0, "1K"}, std::pair{4000.0, "4K"}}) {
    const ImVec2 g = ground(pointOf(hz), 0);
    const ImVec2 tick(g.x + 3 * scale * kSin, g.y + 3 * scale * kCos), out(g.x + 8 * scale * kSin, g.y + 8 * scale * kCos);   // a short mark square to the edge, towards the viewer
    dl->AddLine(tick, out, textAlpha(labelAlpha), 1);
    dl->AddText(font, size, ImVec2(out.x - 2 * scale, out.y + 1 * scale), textAlpha(labelAlpha), text);
  }
  dl->PopClipRect();
}

}  // namespace

void drawMasterWaterfall(ImDrawList* dl, ImVec2 min, ImVec2 max, OutputTap& tap, double sampleRate, bool playing) {
  static Waterfall w;
  drawWaterfall(w, dl, min, max, tap, sampleRate, playing, true);
}

void drawInstrumentWaterfall(ImDrawList* dl, ImVec2 min, ImVec2 max, const std::string& instrument, OutputTap& tap, double sampleRate, bool playing) {
  static std::map<std::string, Waterfall> pictures;   // (one per instrument looked at: each keeps its own last second)
  drawWaterfall(pictures[instrument], dl, min, max, tap, sampleRate, playing, false);
}

}  // namespace wax::app
