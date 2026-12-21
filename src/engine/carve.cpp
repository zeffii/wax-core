#include "engine/carve.h"

#include <algorithm>
#include <cmath>

#include "core/js_math.h"
#include "nodes/fft.h"

namespace wax {
namespace {
constexpr double kF0 = 40;   // the lowest band edge, in Hz (everything below belongs to the first band)
constexpr double kPi = 3.141592653589793;
}  // namespace

Carve::Carve(double sampleRate, int maxBlock) : sampleRate_(sampleRate), maxBlock_(maxBlock), plan_(fftPlan(kCarveN)), window_(kCarveN) {
  for (int i = 0; i < kCarveN; i++) window_[static_cast<std::size_t>(i)] = std::sqrt(0.5 - 0.5 * js::cos(2 * kPi * (i + 0.5) / kCarveN));   // sqrt-hann: used going in and coming out
  reset();
  sumRe_.assign(kCarveN, 0.0);
  sumIm_.assign(kCarveN, 0.0);
}

void Carve::reset() {
  written_ = 0;
  outL_.assign(kCarveN, 0.0);
  outR_.assign(kCarveN, 0.0);
  for (auto& s : lanes_) {
    std::fill(s->l.begin(), s->l.end(), 0.0f);
    std::fill(s->r.begin(), s->r.end(), 0.0f);
    std::fill(s->band.begin(), s->band.end(), 0.0);
    s->staged = false;
  }
}

Carve::Lane& Carve::lane(const std::string& id) {
  for (auto& s : lanes_) if (s->id == id) return *s;
  auto s = std::make_unique<Lane>();
  s->id = id;
  s->l.assign(kCarveN, 0.0f); s->r.assign(kCarveN, 0.0f);
  s->sl.assign(static_cast<std::size_t>(maxBlock_), 0.0f); s->sr.assign(static_cast<std::size_t>(maxBlock_), 0.0f);
  s->re.assign(kCarveN, 0.0); s->im.assign(kCarveN, 0.0);
  s->band.assign(128, 0.0); s->db.assign(128, 0.0); s->cur.assign(128, 0.0);
  lanes_.push_back(std::move(s));
  return *lanes_.back();
}

void Carve::push(const std::string& id, const float* left, const float* right, int n, bool lead) {
  Lane& s = lane(id);
  std::copy(left, left + n, s.sl.begin());
  std::copy(right, right + n, s.sr.begin());
  s.staged = true;
  s.lead = lead;
}

void Carve::layout(double bandsPerOctave) {
  if (bandsPerOctave_ == bandsPerOctave) return;
  bandsPerOctave_ = bandsPerOctave;
  const int half = kCarveN / 2;
  bandOf_.assign(static_cast<std::size_t>(half + 1), 0.0f);
  double top = 0;
  for (int k = 0; k <= half; k++) {
    const double f = std::max(static_cast<double>(k), 0.5) * sampleRate_ / kCarveN;
    bandOf_[static_cast<std::size_t>(k)] = static_cast<float>(f <= kF0 ? 0.0 : bandsPerOctave * js::log2(f / kF0));
    top = std::max(top, static_cast<double>(bandOf_[static_cast<std::size_t>(k)]));
  }
  bands_ = std::min(127, static_cast<int>(std::floor(top)) + 1);
}

// One window: looks at every lane, works out how far each is dipped in each band, adds them in the spectrum, and adds the result to the
// output rings.
void Carve::frame(double amount, double depth, double bandsPerOctave) {
  const int N = kCarveN, half = N / 2, at = static_cast<int>(written_ % N);
  layout(bandsPerOctave);
  const int bands = bands_;
  std::fill(sumRe_.begin(), sumRe_.end(), 0.0);
  std::fill(sumIm_.begin(), sumIm_.end(), 0.0);
  for (auto& lanePtr : lanes_) {
    Lane& s = *lanePtr;
    for (int i = 0; i < N; i++) {
      const std::size_t p = static_cast<std::size_t>((at + i) % N), ui = static_cast<std::size_t>(i);
      s.re[ui] = static_cast<double>(s.l[p]) * window_[ui];
      s.im[ui] = static_cast<double>(s.r[p]) * window_[ui];
    }
    plan_.run(s.re.data(), s.im.data(), false);
    std::fill(s.cur.begin(), s.cur.end(), 0.0);
    for (int k = 0; k <= half; k++) {
      const std::size_t j = static_cast<std::size_t>((N - k) % N), uk = static_cast<std::size_t>(k);
      const double ar = s.re[uk], ai = s.im[uk], br = s.re[j], bi = s.im[j];
      // left = (X[k] + conj X[N-k]) / 2, right = (X[k] - conj X[N-k]) / 2i
      const double lr = (ar + br) / 2, li = (ai - bi) / 2, rr = (ai + bi) / 2, ri = (br - ar) / 2;
      s.cur[static_cast<std::size_t>(std::min(bands - 1, static_cast<int>(std::floor(bandOf_[uk]))))] += lr * lr + li * li + rr * rr + ri * ri;
    }
    for (int b = 0; b < bands; b++) {   // quick to rise, slower to let go
      const std::size_t ub = static_cast<std::size_t>(b);
      s.band[ub] += (s.cur[ub] - s.band[ub]) * (s.cur[ub] > s.band[ub] ? 0.7 : 0.25);
    }
  }
  // the dip of every lane in every band, in dB (0 or below)
  const double K = 10 / 2.302585092994046;   // (10 / Math.LN10)
  for (auto& lanePtr : lanes_) {
    Lane& s = *lanePtr;
    for (int b = 0; b < bands; b++) {
      const std::size_t ub = static_cast<std::size_t>(b);
      double rival = 0;
      for (auto& other : lanes_) if (other.get() != &s) rival = std::max(rival, other->band[ub] * (other->lead ? 4 : 1));
      const double own = s.band[ub];
      double d = 0;
      if (!s.lead && rival > 1) {
        const double over = K * js::log(rival / (own + 1));
        if (over > 0) d = -amount * depth * (1 - js::exp(-over / 6));
      }
      s.db[ub] = d;
    }
  }
  for (auto& lanePtr : lanes_) {
    const Lane& s = *lanePtr;
    for (int k = 0; k <= half; k++) {
      const std::size_t uk = static_cast<std::size_t>(k);
      const double p = std::max(0.0, static_cast<double>(bandOf_[uk]) - 0.5);
      const int b0 = std::min(bands - 1, static_cast<int>(std::floor(p))), b1 = std::min(bands - 1, b0 + 1);
      const double t = p - std::floor(p);
      const double d0 = s.db[static_cast<std::size_t>(b0)], d1 = s.db[static_cast<std::size_t>(b1)];
      const double g = js::pow(10, (d0 + (d1 - d0) * t) / 20);
      sumRe_[uk] += s.re[uk] * g;
      sumIm_[uk] += s.im[uk] * g;
      if (k > 0 && k < half) {
        const std::size_t m = static_cast<std::size_t>(N - k);
        sumRe_[m] += s.re[m] * g;
        sumIm_[m] += s.im[m] * g;
      }
    }
  }
  plan_.run(sumRe_.data(), sumIm_.data(), true);
  for (int i = 0; i < N; i++) {
    const std::size_t p = static_cast<std::size_t>((at + i) % N), ui = static_cast<std::size_t>(i);
    outL_[p] += sumRe_[ui] * window_[ui] * 0.5;
    outR_[p] += sumIm_[ui] * window_[ui] * 0.5;
  }
}

void Carve::pull(float* left, float* right, int n, double amount, double depth, double focus) {
  const int N = kCarveN;
  const double bandsPerOctave = 1 + 5 * std::max(0.0, std::min(1.0, focus));
  for (int i = 0; i < n; i++) {
    const std::size_t ui = static_cast<std::size_t>(i);
    for (auto& s : lanes_) {
      const std::size_t p = static_cast<std::size_t>(written_ % N);
      if (s->staged) { s->l[p] = s->sl[ui]; s->r[p] = s->sr[ui]; } else { s->l[p] = 0; s->r[p] = 0; }
    }
    written_++;
    if (written_ >= N && written_ % kCarveHop == 0) frame(amount, depth, bandsPerOctave);
    if (written_ >= N) {
      const std::size_t a = static_cast<std::size_t>((written_ - N) % N);
      left[i] = static_cast<float>(outL_[a]); right[i] = static_cast<float>(outR_[a]);
      outL_[a] = 0; outR_[a] = 0;
    } else {
      left[i] = 0; right[i] = 0;
    }
  }
  for (auto& s : lanes_) s->staged = false;
}

}  // namespace wax
