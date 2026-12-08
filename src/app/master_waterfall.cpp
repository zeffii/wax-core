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

}  // namespace

void drawMasterWaterfall(ImDrawList* dl, ImVec2 min, ImVec2 max, OutputTap& tap, double sampleRate, bool playing) {
  static Waterfall w;
  tap.watch();
  const auto now = std::chrono::steady_clock::now();
  if (tap.written() != w.lastWritten && std::chrono::duration<double, std::milli>(now - w.lastLine).count() >= kEveryMs && tap.latest(w.samples.data(), kSize)) {
    w.lastWritten = tap.written();
    w.lastLine = now;
    addLine(w, sampleRate > 0 ? sampleRate : 48000);
  }
  const float strength = (playing ? 1.0f : 0.55f) * settings().patternBackdrop * 2;   // (the backdrop slider's middle is the look it was made with)
  if (w.lines.empty() || strength <= 0) return;

  // The newest line along the lower left; each older one a step back: to the right, up, a little narrower and lower, fainter and thinner.
  const float width = max.x - min.x, height = max.y - min.y, scale = ImGui::GetStyle().FontScaleDpi;
  const float frontLeft = min.x + 0.2f * width, frontWidth = 0.55f * width, frontBase = min.y + 0.74f * height, frontHigh = 0.34f * height;
  static std::vector<ImVec2> line(kPoints);
  dl->PushClipRect(min, max, true);
  const int count = static_cast<int>(w.lines.size());
  for (int k = 0; k < count; k++) {   // the oldest first, so the newer lines lie over them
    const float depth = static_cast<float>(count - 1 - k) / (kLines - 1);   // 0 for the newest
    const float left = frontLeft + depth * 0.22f * width, lineWidth = frontWidth * (1 - 0.18f * depth);
    const float base = frontBase - depth * 0.44f * height, high = frontHigh * (1 - 0.35f * depth);
    const std::array<float, kPoints>& h = w.lines[static_cast<std::size_t>(k)];
    for (int p = 0; p < kPoints; p++) line[static_cast<std::size_t>(p)] = ImVec2(left + static_cast<float>(p) / (kPoints - 1) * lineWidth, base - h[static_cast<std::size_t>(p)] * high);
    // the ground under the line hides the lines behind it (plain quads: no blended edges to show as seams between them)
    const ImDrawListFlags flags = dl->Flags;
    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    for (int p = 0; p + 1 < kPoints; p++) {
      const ImVec2 a = line[static_cast<std::size_t>(p)], b = line[static_cast<std::size_t>(p + 1)];
      dl->AddQuadFilled(a, b, ImVec2(b.x, base + 1), ImVec2(a.x, base + 1), kBg);
    }
    dl->Flags = flags;
    const float near = 1 - depth;
    const int alpha = std::min(255, static_cast<int>((10 + 70 * near * near + (k == count - 1 ? 40 : 0)) * strength));
    dl->AddPolyline(line.data(), kPoints, textAlpha(alpha), 0, (k == count - 1 ? 2.2f : 0.8f + 0.7f * near) * scale);
  }
  // where the frequencies are, under the newest line
  const int labelAlpha = std::min(255, static_cast<int>(70 * strength));
  ImFont* font = ImGui::GetFont();
  const float size = 12 * scale;
  for (const auto& [hz, text] : {std::pair{63.0, "63"}, std::pair{250.0, "250"}, std::pair{1000.0, "1K"}, std::pair{4000.0, "4K"}}) {
    const float x = frontLeft + pointOf(hz) * frontWidth, y = frontBase + 10 * scale + pointOf(hz) * 18 * scale;
    dl->AddLine(ImVec2(x, y), ImVec2(x, y + 5 * scale), textAlpha(labelAlpha), 1);
    const float tw = font->CalcTextSizeA(size, FLT_MAX, 0, text).x;
    dl->AddText(font, size, ImVec2(x - tw / 2, y + 7 * scale), textAlpha(labelAlpha), text);
  }
  dl->PopClipRect();
}

}  // namespace wax::app
