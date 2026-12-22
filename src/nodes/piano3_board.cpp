#include "nodes/piano3_board.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <iterator>
#include <map>
#include <mutex>

#include "nodes/piano3_strings.h"

namespace wax::piano3 {
namespace {

using Complex = std::complex<double>;

struct Noise {   // steady normal random numbers
  std::uint32_t x;
  double next() {
    double sum = 0;
    for (int i = 0; i < 6; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; sum += x / 4294967296.0 - 0.5; }
    return sum * 1.4142;
  }
};

int powerOfTwoFrom(std::size_t n) { int p = 1; while (static_cast<std::size_t>(p) < n) p *= 2; return p; }

// The first `length` samples of a times b.
std::vector<double> convolve(const std::vector<double>& a, const std::vector<double>& b, std::size_t length) {
  const int n = powerOfTwoFrom(a.size() + b.size());
  const FftPlan& plan = fftPlan(n);
  std::vector<double> re(static_cast<std::size_t>(n)), im(static_cast<std::size_t>(n));   // a in the real part, b in the imaginary
  std::copy(a.begin(), a.end(), re.begin());
  std::copy(b.begin(), b.end(), im.begin());
  plan.run(re.data(), im.data());
  std::vector<double> outRe(re.size()), outIm(re.size());
  for (std::size_t k = 0; k < re.size(); k++) {
    const std::size_t m = (re.size() - k) % re.size();
    const Complex x(re[k], im[k]), y(re[m], -im[m]), product = (x + y) * 0.5 * (x - y) * Complex(0, -0.5);
    outRe[k] = product.real();
    outIm[k] = product.imag();
  }
  plan.run(outRe.data(), outIm.data(), true);
  outRe.resize(length);
  return outRe;
}

// The plate's response at one place on the bridge, for both microphones: every mode of the plate is a decaying tone.
void plateResponse(int zone, double sampleRate, std::size_t length, std::vector<double> (&out)[2]) {
  constexpr std::size_t modes = std::size(kModeHz);
  for (auto& o : out) o.assign(length, 0.0);
  for (std::size_t m = 0; m < modes; m++) {
    if (kModeHz[m] > 0.46 * sampleRate) continue;
    const double size = kModeSize[m] / sampleRate * kModeZones[static_cast<std::size_t>(zone) * modes + m] / 32000.0 / 32000.0;
    const Complex left = size * Complex(kModeMics[m], kModeMics[modes + m]), right = size * Complex(kModeMics[2 * modes + m], kModeMics[3 * modes + m]);
    const Complex turn = std::exp(Complex(-kModeFade[m], kTwoPi * kModeHz[m]) / sampleRate);
    const std::size_t end = std::min(length, static_cast<std::size_t>(12 / kModeFade[m] * sampleRate));   // down 104 dB
    Complex z = 1;
    for (std::size_t i = 0; i < end; i++) {
      out[0][i] += (left * z).real();
      out[1][i] += (right * z).real();
      z *= turn;
    }
  }
  const std::size_t fade = length / 8;
  for (std::size_t i = 0; i < fade; i++) for (auto& o : out) o[length - 1 - i] *= static_cast<double>(i) / static_cast<double>(fade);
}

// Row 0 to 2 of a set of the bloom's reflections (set 0 for the bass, 1 for the treble), brought to this sample rate.
std::vector<double> bloomRow(int set, int row, double sampleRate) {
  const double step = 48000 / sampleRate;
  std::vector<double> out(static_cast<std::size_t>(kBloomLength / step));
  const std::int16_t* from = kBloomNoise + (set * 3 + row) * kBloomLength;
  for (std::size_t i = 0; i < out.size(); i++) {
    const double at = static_cast<double>(i) * step;
    const int k = static_cast<int>(at);
    const auto take = [&](int j) { return j < 0 || j >= kBloomLength ? 0.0 : static_cast<double>(from[j]); };
    const double t = at - k, a = take(k - 1), b = take(k), c = take(k + 1), d = take(k + 2);
    out[i] = (b + 0.5 * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)))) * kBloomScale * step;
  }
  return out;
}

double between(double x, double x0, double y0, double x1, double y1) { return y0 + std::clamp((x - x0) / (x1 - x0), 0.0, 1.0) * (y1 - y0); }

// Noise with a level and a length for each of six bands: the second of quiet ringing round the piano.
std::vector<double> airResponse(int ear, double sampleRate) {
  static constexpr double kEdges[7] = {60, 500, 1000, 2000, 4000, 8000, 14000};
  const std::size_t length = static_cast<std::size_t>(1.5 * sampleRate);
  const int n = powerOfTwoFrom(length);
  const FftPlan& plan = fftPlan(n);
  Noise noise{static_cast<std::uint32_t>(90001 + ear * 7717)};
  std::vector<double> re(static_cast<std::size_t>(n)), im(static_cast<std::size_t>(n)), out(length);
  for (double& x : re) x = noise.next();
  plan.run(re.data(), im.data());
  double centre[6];
  for (int b = 0; b < 6; b++) centre[b] = std::log2(std::sqrt(kEdges[b] * kEdges[b + 1]));
  for (int b = 0; b < 6; b++) {
    std::vector<double> bandRe(re.size()), bandIm(re.size());
    for (std::size_t k = 1; k < re.size(); k++) {
      const double hz = static_cast<double>(std::min(k, re.size() - k)) * sampleRate / n, octave = std::log2(hz);
      double w = octave < centre[b] ? (b == 0 ? 1 / (1 + std::pow(35 / hz, 4)) : 1 - (centre[b] - octave) / (centre[b] - centre[b - 1]))
                                    : 1 - (octave - centre[b]) / (b == 5 ? 1 : centre[b + 1] - centre[b]);
      w = std::max(0.0, w);
      bandRe[k] = re[k] * w;
      bandIm[k] = im[k] * w;
    }
    plan.run(bandRe.data(), bandIm.data(), true);
    const double level = std::pow(10.0, kAirLevel[b] / 20) / std::sqrt(sampleRate);
    for (std::size_t i = 0; i < length; i++) { const double t = static_cast<double>(i) / sampleRate; out[i] += bandRe[i] * level * std::exp(-6.9 * t / kAirTime[b]) * std::min(1.0, t / 0.006); }
  }
  return out;
}

std::vector<float> toFloat(const std::vector<double>& x, double gain = 1) {
  std::vector<float> out(x.size());
  for (std::size_t i = 0; i < x.size(); i++) out[i] = static_cast<float>(x[i] * gain);
  return out;
}

std::shared_ptr<const PianoResponses> makeResponses(double sampleRate) {
  auto made = std::make_shared<PianoResponses>();
  for (auto& ear : made->board.to) ear.resize(kBoardInputs);
  const std::size_t length = static_cast<std::size_t>(0.36 * sampleRate);
  std::vector<double> bloom[2][3];
  for (int set = 0; set < 2; set++) for (int row = 0; row < 3; row++) bloom[set][row] = bloomRow(set, row, sampleRate);
  static constexpr int kWideZone[kWides] = {1, 4, 7};   // the zones whose sound opens wide at the strike (see the wide inputs in piano3.cpp)
  for (int zone = 0; zone < kZones; zone++) {
    std::vector<double> plate[2];
    plateResponse(zone, sampleRate, length, plate);
    std::vector<double> mid(length), side(length);
    for (std::size_t i = 0; i < length; i++) { mid[i] = (plate[0][i] + plate[1][i]) / 2; side[i] = (plate[0][i] - plate[1][i]) / 2; }
    const double key = kZoneKeys[zone], turn = between(key, 48, 0, 57, kPi / 2);
    const auto mixed = [&](int row) {   // the bass's reflections pass into the treble's
      std::vector<double> out(bloom[0][row].size());
      for (std::size_t i = 0; i < out.size(); i++) out[i] = std::cos(turn) * bloom[0][row][i] + std::sin(turn) * bloom[1][row][i];
      return out;
    };
    const double bloomLevel = 0.9, amount = bloomLevel * (key < 54 ? between(key, 40, 1, 54, 0.75) : between(key, 54, 0.75, 66, 0.7));
    std::vector<double> bloomMid = convolve(mid, mixed(0), length), bloomSide = convolve(side, mixed(2), length);
    const double spread = between(key, 58, 1, 72, 0.62), narrow = 0.5 * 0.7 * between(key, 42, 1, 60, 0), smooth = 1 - std::exp(-kTwoPi * 260 / sampleRate);
    double low = 0;
    std::vector<double> left(length), right(length);
    for (std::size_t i = 0; i < length; i++) {
      const double m = mid[i] * 0.8 + bloomMid[i] * amount;
      double s = side[i] * 0.8 + bloomSide[i] * bloomLevel;
      low += smooth * (s - low);
      s = (s - narrow * low) * spread;   // the bass gathers towards the middle
      left[i] = m + s;
      right[i] = m - s;
    }
    made->board.to[0][static_cast<std::size_t>(zone)] = toFloat(left);
    made->board.to[1][static_cast<std::size_t>(zone)] = toFloat(right);
    for (int w = 0; w < kWides; w++) {
      if (kWideZone[w] != zone) continue;
      const std::vector<double> wide = convolve(mid, mixed(1), length);
      const double level = bloomLevel * spread * (0.6 + 0.7 * between(key, 36, 1, 48, 0));
      made->board.to[0][static_cast<std::size_t>(kWideAt + w)] = toFloat(wide, level);
      made->board.to[1][static_cast<std::size_t>(kWideAt + w)] = toFloat(wide, -level);
    }
  }
  for (int ear = 0; ear < 2; ear++) made->air.to[ear].push_back(toFloat(airResponse(ear, sampleRate)));
  return made;
}

}  // namespace

std::shared_ptr<const PianoResponses> pianoResponses(double sampleRate) {
  static std::mutex guard;
  static std::map<double, std::shared_ptr<const PianoResponses>> known;
  const std::lock_guard<std::mutex> lock(guard);
  std::shared_ptr<const PianoResponses>& found = known[sampleRate];
  if (!found) found = makeResponses(sampleRate);
  return found;
}

ConvolutionBank::ConvolutionBank(const Responses& responses) : inputs_(static_cast<int>(responses.to[0].size())) {
  const std::size_t inputs = static_cast<std::size_t>(inputs_);
  std::size_t longest = 0;
  for (int ear = 0; ear < 2; ear++) {
    head_[ear].assign(inputs * kSmall, 0.0f);
    used_[ear].assign(inputs, 0);
    for (std::size_t i = 0; i < inputs; i++) {
      const std::vector<float>& h = responses.to[ear][i];
      longest = std::max(longest, h.size());
      used_[ear][i] = !h.empty();
      for (std::size_t k = 0; k < std::min<std::size_t>(kSmall, h.size()); k++) head_[ear][i * kSmall + (kSmall - 1 - k)] = h[k];
    }
    smallOut_[ear].assign(kSmall, 0.0f);
    bigOut_[ear].assign(kLarge, 0.0f);
    bigNext_[ear].assign(kLarge, 0.0f);
  }
  recent_.assign(inputs * kSmall * 2, 0.0f);
  bigIn_.assign(inputs, std::vector<float>(kLarge, 0.0f));
  workRe_.assign(2 * kLarge, 0.0);
  workIm_.assign(2 * kLarge, 0.0);
  setUp(small_, responses, kSmall, kSmall, kSmallParts);
  setUp(big_, responses, kLarge, kLargeFrom, longest > kLargeFrom ? static_cast<int>((longest - kLargeFrom + kLarge - 1) / kLarge) : 1);
}

void ConvolutionBank::setUp(Stage& stage, const Responses& responses, int block, int from, int parts) {
  const std::size_t bins = static_cast<std::size_t>(block + 1), inputs = static_cast<std::size_t>(inputs_), size = static_cast<std::size_t>(2 * block);
  const Spectrum empty{std::vector<float>(bins, 0.0f), std::vector<float>(bins, 0.0f)};
  stage.block = block;
  stage.parts = parts;
  stage.heard.assign(inputs * static_cast<std::size_t>(parts), empty);
  stage.last.assign(inputs, std::vector<double>(size, 0.0));
  const FftPlan& plan = fftPlan(2 * block);
  for (int ear = 0; ear < 2; ear++) {
    stage.sum[ear] = empty;
    stage.response[ear].assign(inputs * static_cast<std::size_t>(parts), Spectrum{});
    for (std::size_t i = 0; i < inputs; i++) {
      const std::vector<float>& h = responses.to[ear][i];
      for (int part = 0; part < parts; part++) {
        const std::size_t begin = static_cast<std::size_t>(from + part * block);
        if (begin >= h.size()) break;   // (what stays empty is skipped)
        std::vector<double> re(size, 0.0), im(size, 0.0);
        for (std::size_t k = 0; k < static_cast<std::size_t>(block) && begin + k < h.size(); k++) re[k] = h[begin + k];
        plan.run(re.data(), im.data());
        Spectrum& to = stage.response[ear][i * static_cast<std::size_t>(parts) + static_cast<std::size_t>(part)];
        to = empty;
        for (std::size_t k = 0; k < bins; k++) { to.re[k] = static_cast<float>(re[k]); to.im[k] = static_cast<float>(im[k]); }
      }
    }
  }
}

void ConvolutionBank::take(Stage& stage, int input) {
  const std::size_t size = static_cast<std::size_t>(2 * stage.block);
  std::copy(stage.last[static_cast<std::size_t>(input)].begin(), stage.last[static_cast<std::size_t>(input)].end(), workRe_.begin());
  std::fill(workIm_.begin(), workIm_.begin() + static_cast<std::ptrdiff_t>(size), 0.0);
  fftPlan(2 * stage.block).run(workRe_.data(), workIm_.data());
  Spectrum& to = stage.heard[static_cast<std::size_t>(input * stage.parts + stage.at)];
  for (std::size_t k = 0; k < to.re.size(); k++) { to.re[k] = static_cast<float>(workRe_[k]); to.im[k] = static_cast<float>(workIm_[k]); }
}

void ConvolutionBank::multiply(Stage& stage, int input) {
  const std::size_t bins = static_cast<std::size_t>(stage.block + 1);
  for (int ear = 0; ear < 2; ear++) {
    for (int part = 0; part < stage.parts; part++) {
      const Spectrum& h = stage.response[ear][static_cast<std::size_t>(input * stage.parts + part)];
      if (h.re.empty()) break;
      const Spectrum& x = stage.heard[static_cast<std::size_t>(input * stage.parts + (stage.at - part + stage.parts) % stage.parts)];
      const float *hr = h.re.data(), *hi = h.im.data(), *xr = x.re.data(), *xi = x.im.data();
      float *sr = stage.sum[ear].re.data(), *si = stage.sum[ear].im.data();
      for (std::size_t k = 0; k < bins; k++) {
        sr[k] += hr[k] * xr[k] - hi[k] * xi[k];
        si[k] += hr[k] * xi[k] + hi[k] * xr[k];
      }
    }
  }
}

void ConvolutionBank::give(Stage& stage, std::vector<float>* out) {   // both ears in one transform: left real, right imaginary
  const std::size_t block = static_cast<std::size_t>(stage.block), size = 2 * block;
  Spectrum &l = stage.sum[0], &r = stage.sum[1];
  for (std::size_t k = 0; k <= block; k++) {
    workRe_[k] = l.re[k] - r.im[k];
    workIm_[k] = l.im[k] + r.re[k];
    if (k > 0 && k < block) { workRe_[size - k] = l.re[k] + r.im[k]; workIm_[size - k] = -l.im[k] + r.re[k]; }
  }
  fftPlan(static_cast<int>(size)).run(workRe_.data(), workIm_.data(), true);
  for (std::size_t k = 0; k < block; k++) { out[0][k] = static_cast<float>(workRe_[block + k]); out[1][k] = static_cast<float>(workIm_[block + k]); }
  for (Spectrum* s : {&l, &r}) { std::fill(s->re.begin(), s->re.end(), 0.0f); std::fill(s->im.begin(), s->im.end(), 0.0f); }
}

void ConvolutionBank::smallBlock() {
  small_.at = (small_.at + 1) % small_.parts;
  for (int i = 0; i < inputs_; i++) {
    const std::size_t input = static_cast<std::size_t>(i);
    std::vector<double>& last = small_.last[input];
    std::copy(last.begin() + kSmall, last.end(), last.begin());
    for (std::size_t k = 0; k < kSmall; k++) {
      last[kSmall + k] = recent_[input * kSmall * 2 + k];
      bigIn_[input][static_cast<std::size_t>(large_) * kSmall + k] = recent_[input * kSmall * 2 + k];
    }
    take(small_, i);
    multiply(small_, i);
  }
  give(small_, smallOut_);
}

// A block of 1024 is due 1024 samples after it is full: eight steps of 128 to do the work in, the last for turning the sums into sound.
void ConvolutionBank::largeStep(int step) {
  constexpr int kSteps = kLarge / kSmall;
  for (int i = step; i < inputs_; i += kSteps - 1) if (step < kSteps - 1) { take(big_, i); multiply(big_, i); }
  if (step == kSteps - 1) give(big_, bigNext_);
}

void ConvolutionBank::clear() {
  for (Stage* stage : {&small_, &big_}) {
    for (Spectrum& s : stage->heard) { std::fill(s.re.begin(), s.re.end(), 0.0f); std::fill(s.im.begin(), s.im.end(), 0.0f); }
    for (Spectrum& s : stage->sum) { std::fill(s.re.begin(), s.re.end(), 0.0f); std::fill(s.im.begin(), s.im.end(), 0.0f); }
    for (std::vector<double>& last : stage->last) std::fill(last.begin(), last.end(), 0.0);
  }
  for (std::vector<float>& block : bigIn_) std::fill(block.begin(), block.end(), 0.0f);
  std::fill(recent_.begin(), recent_.end(), 0.0f);
  for (int ear = 0; ear < 2; ear++) for (std::vector<float>* v : {&smallOut_[ear], &bigOut_[ear], &bigNext_[ear]}) std::fill(v->begin(), v->end(), 0.0f);
}

void ConvolutionBank::next(const float* in, float& left, float& right) {
  const std::size_t at = static_cast<std::size_t>(write_);
  float sum[2] = {smallOut_[0][at] + bigOut_[0][static_cast<std::size_t>(large_) * kSmall + at], smallOut_[1][at] + bigOut_[1][static_cast<std::size_t>(large_) * kSmall + at]};
  for (int i = 0; i < inputs_; i++) {
    const std::size_t input = static_cast<std::size_t>(i);
    float* recent = recent_.data() + input * kSmall * 2;
    recent[at] = recent[at + kSmall] = in[i];
    const float* from = recent + at + 1;   // the last 128, oldest first
    for (int ear = 0; ear < 2; ear++) {
      if (!used_[ear][input]) continue;
      const float* h = head_[ear].data() + input * kSmall;
      float lane[8] = {};
      for (int k = 0; k < kSmall; k += 8) for (int j = 0; j < 8; j++) lane[j] += from[k + j] * h[k + j];
      for (const float x : lane) sum[ear] += x;
    }
  }
  left = sum[0];
  right = sum[1];
  if (++write_ < kSmall) return;
  write_ = 0;
  smallBlock();
  largeStep(large_);
  if (++large_ < kLarge / kSmall) return;
  large_ = 0;
  for (int ear = 0; ear < 2; ear++) std::swap(bigOut_[ear], bigNext_[ear]);
  big_.at = (big_.at + 1) % big_.parts;
  for (std::size_t i = 0; i < static_cast<std::size_t>(inputs_); i++) {
    std::vector<double>& last = big_.last[i];
    std::copy(last.begin() + kLarge, last.end(), last.begin());
    std::copy(bigIn_[i].begin(), bigIn_[i].end(), last.begin() + kLarge);
  }
}

}  // namespace wax::piano3
