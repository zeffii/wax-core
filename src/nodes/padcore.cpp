#include "nodes/padcore.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <list>
#include <mutex>
#include <utility>

#include "core/js_math.h"
#include "nodes/fft.h"
#include "nodes/shared_dsp.h"

namespace wax {
namespace {

constexpr int kTableSizes[3] = {32768, 8192, 65536};   // quality 0 standard, 1 eco, 2 high
constexpr int kBandMax = 10;
constexpr double kRatioTop = 1.4143;   // the highest note of a band is this far above the pitch the table was made at
constexpr double kTableRms = 0.5;
constexpr std::uint32_t kSeeds[2] = {0x2545f491u, 0x9e3779b9u};   // left, right: the random phases
constexpr double kDbPerOctave = 0.015051499783199059;   // log10(2) / 20
constexpr std::size_t kCacheMax = 24;

std::uint32_t nextRandom(std::uint32_t r) { return r * 1664525u + 1013904223u; }   // (wraps at 32 bits, as the JS's imul and >>> 0)

struct HarmonicBand { double centre, width, amp; int lo, hi; };

// Where each harmonic lies in the spectrum and how wide it is smeared, in bins.
std::vector<HarmonicBand> harmonicBands(double sampleRate, int size, int band, const SpreadSettings& p) {
  const int half = size / 2;
  const double pitch = spreadBandPitch(band), nyquist = sampleRate * 0.45;
  const double stretch = p.stretch * p.stretch * 0.004, sqrtHalfPi = std::sqrt(kPi / 2);
  std::vector<HarmonicBand> out;
  for (int h = 1; h <= p.harmonics; h++) {
    const double freq = pitch * h * std::sqrt(1 + stretch * h * h);
    if (freq * kRatioTop >= nyquist) break;
    const double level = js::pow(h, p.tilt * kDbPerOctave) * (h % 2 ? std::min(1.0, 1 - p.evenodd) : std::min(1.0, 1 + p.evenodd)) / h;
    const double bandwidth = (js::pow(2, p.bandwidth / 1200) - 1) * pitch * js::pow(h, p.spread);   // Hz
    const double width = std::max(bandwidth * size / (2 * sampleRate), 1.0);   // bins
    const double centre = freq * size / sampleRate;
    const double amp = level / std::sqrt(width * sqrtHalfPi);
    const int lo = static_cast<int>(std::max(1.0, std::floor(centre - 4 * width))), hi = static_cast<int>(std::min(static_cast<double>(half - 1), std::ceil(centre + 4 * width)));
    if (hi >= lo) out.push_back({centre, width, amp, lo, hi});
  }
  return out;
}

}  // namespace

// The two tables of a band and settings, made in pieces: workTo(fraction) carries on until that much of it is done, so a table wanted while
// the song plays can be made over many blocks without holding the sound up.
class SpreadBuild {
public:
  explicit SpreadBuild(const SpreadWant& want)
      : size_(want.size), plan_(fftPlan(want.size)), bands_(harmonicBands(want.sampleRate, want.size, want.band, want.settings)), mag_(at(size_ / 2), 0.0), re_(at(size_), 0.0),
        im_(at(size_), 0.0), tables_(std::make_shared<SpreadTables>()) {
    tables_->size = size_;
    tables_->left.resize(at(size_));
    tables_->right.resize(at(size_));
    double steps = 0;
    for (const HarmonicBand& b : bands_) steps += b.hi - b.lo + 1;
    const double channel = size_ / 2 + size_ + (size_ / 2.0) * jsRoundInt(js::log2(size_)) + 2.0 * size_;
    total_ = steps + 2 * channel;
    if (bands_.empty()) next(Stage::Phases);
  }
  bool finished() const { return stage_ == Stage::Finished; }
  const std::shared_ptr<SpreadTables>& tables() const { return tables_; }

  void workTo(double fraction) {
    const double goal = fraction >= 1 ? std::numeric_limits<double>::infinity() : std::floor(total_ * fraction);
    while (!finished() && done_ < goal) done_ += step(static_cast<int>(std::min(8192.0, goal - done_)));
  }

private:
  enum class Stage { Magnitudes, Phases, Reorder, Transform, Level, Copy, Finished };
  static std::size_t at(int i) { return static_cast<std::size_t>(i); }

  void next(Stage stage) {
    stage_ = stage;
    at_ = 0;
    if (stage == Stage::Phases) rng_ = kSeeds[channel_];
    else if (stage == Stage::Transform) half_ = 1;
    else if (stage == Stage::Level) sum_ = 0;
  }

  // Each stage does up to `most` units (steps of its inner loop) and returns how many it did.
  int step(int most) {
    switch (stage_) {
      case Stage::Magnitudes: return magnitudes(most);
      case Stage::Phases: return phases(most);
      case Stage::Reorder: return reorder(most);
      case Stage::Transform: return transform(most);
      case Stage::Level: return level(most);
      case Stage::Copy: return copy(most);
      case Stage::Finished: break;
    }
    return 0;
  }
  int magnitudes(int most) {   // every harmonic as a bell of frequencies (the same for both channels)
    const HarmonicBand& b = bands_[harmonic_];
    const int from = b.lo + at_, to = std::min(b.hi, from + most - 1);
    for (int k = from; k <= to; k++) { const double x = (k - b.centre) / b.width; mag_[at(k)] += b.amp * js::exp(-x * x); }
    at_ += to - from + 1;
    if (to == b.hi) { at_ = 0; if (++harmonic_ == bands_.size()) next(Stage::Phases); }
    return to - from + 1;
  }
  int phases(int most) {   // a random phase for each frequency
    const int half = size_ / 2, to = std::min(half, at_ + most), did = to - at_;
    if (at_ == 0) re_[0] = im_[0] = re_[at(half)] = im_[at(half)] = 0;
    for (int k = std::max(1, at_); k < to; k++) {
      rng_ = nextRandom(rng_);
      const double phase = (rng_ / 4294967296.0) * 2 * kPi;
      re_[at(k)] = mag_[at(k)] * js::cos(phase); im_[at(k)] = mag_[at(k)] * js::sin(phase);
      re_[at(size_ - k)] = re_[at(k)]; im_[at(size_ - k)] = -im_[at(k)];
    }
    at_ = to;
    if (to == half) next(Stage::Reorder);
    return did;
  }
  int reorder(int most) {   // the inverse transform (as fft.cpp runs it): first each index with its bits the other way round
    const int to = std::min(size_, at_ + most), did = to - at_;
    const std::uint32_t* rev = plan_.reversed();
    for (int i = at_; i < to; i++) { const int j = static_cast<int>(rev[i]); if (j > i) { std::swap(re_[at(i)], re_[at(j)]); std::swap(im_[at(i)], im_[at(j)]); } }
    at_ = to;
    if (to == size_) next(Stage::Transform);
    return did;
  }
  int transform(int most) {   // then groups joined two by two, until there is one
    const int half = half_, hop = size_ / (2 * half), to = std::min(size_ / 2, at_ + most), did = to - at_;
    const double* cos = plan_.cosines();
    const double* sin = plan_.sines();
    double* re = re_.data();
    double* im = im_.data();
    for (int t = at_; t < to;) {
      const int group = t / half, end = std::min(to, (group + 1) * half), j = t - group * half;
      for (int a = group * 2 * half + j, k = j * hop; t < end; t++, a++, k += hop) {
        const int b = a + half;
        const double wr = cos[k], wi = -sin[k];
        const double xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
        re[b] = re[a] - xr;
        im[b] = im[a] - xi;
        re[a] += xr;
        im[a] += xi;
      }
    }
    at_ = to;
    if (to == size_ / 2) { at_ = 0; half_ *= 2; if (half_ == size_) next(Stage::Level); }
    return did;
  }
  int level(int most) {   // how loud it came out
    const double s = 1.0 / size_;
    const int to = std::min(size_, at_ + most), did = to - at_;
    for (int i = at_; i < to; i++) { re_[at(i)] *= s; sum_ += re_[at(i)] * re_[at(i)]; }
    at_ = to;
    if (to == size_) next(Stage::Copy);
    return did;
  }
  int copy(int most) {   // the table, at the level all tables have
    const double scale = sum_ > 1e-30 ? kTableRms / std::sqrt(sum_ / size_) : 0;
    const int to = std::min(size_, at_ + most), did = to - at_;
    std::vector<float>& table = channel_ == 0 ? tables_->left : tables_->right;
    for (int i = at_; i < to; i++) table[at(i)] = static_cast<float>(re_[at(i)] * scale);
    at_ = to;
    if (to == size_) {
      if (channel_ == 0) { channel_ = 1; next(Stage::Phases); }
      else next(Stage::Finished);
    }
    return did;
  }

  int size_;
  const FftPlan& plan_;
  std::vector<HarmonicBand> bands_;
  std::vector<double> mag_, re_, im_;
  std::shared_ptr<SpreadTables> tables_;
  double total_ = 0, done_ = 0;   // units of work: all of it, and what has been done
  Stage stage_ = Stage::Magnitudes;
  int channel_ = 0;               // 0 left, 1 right
  int at_ = 0;                    // how far into the stage
  std::size_t harmonic_ = 0;      // magnitudes: which of the bands
  int half_ = 1;                  // transform: half the size of the groups now being joined
  double sum_ = 0;
  std::uint32_t rng_ = 0;
};

namespace {

struct CacheEntry {
  SpreadWant want;
  std::shared_ptr<const SpreadTables> tables;
};

std::mutex gMutex;
std::list<CacheEntry> gCache;   // most recently used first

// (with gMutex held)
std::shared_ptr<const SpreadTables> findKept(const SpreadWant& want) {
  for (auto it = gCache.begin(); it != gCache.end(); ++it) {
    if (it->want == want) { gCache.splice(gCache.begin(), gCache, it); return it->tables; }
  }
  return nullptr;
}
void keepTables(const SpreadWant& want, std::shared_ptr<const SpreadTables> tables) {
  gCache.push_front({want, std::move(tables)});
  if (gCache.size() > kCacheMax) gCache.pop_back();
}

std::shared_ptr<const SpreadTables> kept(const SpreadWant& want) {
  std::lock_guard<std::mutex> lock(gMutex);
  return findKept(want);
}
std::shared_ptr<const SpreadTables> keep(const SpreadWant& want, const std::shared_ptr<const SpreadTables>& tables) {
  std::lock_guard<std::mutex> lock(gMutex);
  if (!findKept(want)) keepTables(want, tables);
  return tables;
}

// The tables for a band and settings (made at once the first time, then kept).
std::shared_ptr<const SpreadTables> tablesNow(const SpreadWant& want) {
  std::lock_guard<std::mutex> lock(gMutex);   // (building under the lock keeps two voices from building the same table twice)
  if (auto found = findKept(want)) return found;
  SpreadBuild build(want);
  build.workTo(1);
  keepTables(want, build.tables());
  return build.tables();
}

// Settings as the tables are kept by: rounded, with the table size.
SpreadWant wantedTables(double sampleRate, int quality, int band, const SpreadSettings& settings) {
  const auto q = [](double x) { return jsRound(x * 1000) / 1000; };
  return {sampleRate, kTableSizes[std::min(2, std::max(0, quality))], band, {q(settings.bandwidth), q(settings.spread), q(settings.tilt), q(settings.evenodd), q(settings.stretch), settings.harmonics}};
}

constexpr double kChangeMs[3] = {80, 40, 160}, kFadeMs = 25;   // by quality: how long the new tables may take

// What the voices of a node have in common: the tables being made, so ones several voices want are made once.
struct SharedBuilds { std::vector<std::pair<SpreadWant, std::shared_ptr<SpreadBuild>>> list; };

}  // namespace

int spreadBandOf(double note) { return static_cast<int>(std::min(static_cast<double>(kBandMax), std::max(0.0, std::floor(note / 12)))); }
double spreadBandPitch(int band) { return 440 * js::pow(2, (band * 12 + 6 - 69) / 12.0); }

std::shared_ptr<const SpreadTables> spreadTables(double sampleRate, int quality, int band, const SpreadSettings& settings) { return tablesNow(wantedTables(sampleRate, quality, band, settings)); }

void SpreadPlayer::restart() {
  rng_ = nextRandom(rng_); posL_ = rng_ / 4294967296.0;
  rng_ = nextRandom(rng_); posR_ = rng_ / 4294967296.0;
  rng_ = nextRandom(rng_); lfoL_ = (rng_ / 4294967296.0) * 2 * kPi;
  rng_ = nextRandom(rng_); lfoR_ = (rng_ / 4294967296.0) * 2 * kPi;
  fresh_ = true;
}

void SpreadPlayer::render(const SpreadTables& tables, int n, double speed, double motion, double width, float* outL, float* outR) {
  const int size = tables.size, mask = size - 1;
  const float* tl = tables.left.data();
  const float* tr = tables.right.data();
  if (fresh_) { posL_ *= size; posR_ *= size; fresh_ = false; }
  const double cents = motion * 12;
  const double stepL = speed * js::pow(2, (cents * js::sin(lfoL_)) / 1200), stepR = speed * js::pow(2, (cents * js::sin(lfoR_)) / 1200);
  lfoL_ += (2 * kPi * 0.11 * n) / sampleRate_; lfoR_ += (2 * kPi * 0.17 * n) / sampleRate_;
  if (lfoL_ > 2 * kPi) lfoL_ -= 2 * kPi;
  if (lfoR_ > 2 * kPi) lfoR_ -= 2 * kPi;
  const double mix = (1 - width) * kSqrt2 * 0.5;
  double pl = posL_, pr = posR_;
  for (int i = 0; i < n; i++) {
    const double fl0 = std::floor(pl), fr0 = std::floor(pr);
    const int il = static_cast<int>(fl0), ir = static_cast<int>(fr0);
    const double fl = pl - fl0, fr = pr - fr0;
    const double l0 = tl[(il - 1) & mask], l1 = tl[il & mask], l2 = tl[(il + 1) & mask], l3 = tl[(il + 2) & mask];
    const double r0 = tr[(ir - 1) & mask], r1 = tr[ir & mask], r2 = tr[(ir + 1) & mask], r3 = tr[(ir + 2) & mask];
    const double l = ((((3 * (l1 - l2) - l0 + l3) * 0.5) * fl + (2 * l2 + l0 - (5 * l1 + l3) * 0.5)) * fl + (l2 - l0) * 0.5) * fl + l1;
    const double r = ((((3 * (r1 - r2) - r0 + r3) * 0.5) * fr + (2 * r2 + r0 - (5 * r1 + r3) * 0.5)) * fr + (r2 - r0) * 0.5) * fr + r1;
    const double m = mix * (l + r);
    outL[i] = static_cast<float>(m + width * l); outR[i] = static_cast<float>(m + width * r);
    pl += stepL; if (pl >= size) pl -= size;
    pr += stepR; if (pr >= size) pr -= size;
  }
  posL_ = pl; posR_ = pr;
}

SpreadVoice::SpreadVoice(const NodeContext& context) : sampleRate_(context.sampleRate), playing_(sampleRate_, 0x1234abcdu), fading_(sampleRate_, 0x7f4a7c15u) {
  if (context.shared) { if (!*context.shared) *context.shared = std::make_shared<SharedBuilds>(); shared_ = *context.shared; }
  else shared_ = std::make_shared<SharedBuilds>();
  oldL_.resize(static_cast<std::size_t>(context.maxBlock));
  oldR_.resize(static_cast<std::size_t>(context.maxBlock));
}

void SpreadVoice::start(double note, int quality, const SpreadSettings& settings, bool silent) {
  const SpreadWant want = wantedTables(sampleRate_, quality, spreadBandOf(note), settings);
  const bool changed = playing_.tables && !want.sameSound(playing_.want);
  if (!changed) coming_.reset();
  if (silent || !playing_.tables) {
    fadeAt_ = 1;
    if (!changed) { playing_.tables = tablesNow(want); playing_.want = want; }
    playing_.player.restart();
  }
  if (changed && !(coming_ && coming_->want == want)) ask(want, kChangeMs[std::min(2, std::max(0, quality))]);
}

void SpreadVoice::ask(const SpreadWant& want, double ms) {
  Coming c;
  c.want = want;
  c.tables = kept(want);
  c.time = c.left = ms * 0.001 * sampleRate_;
  if (!c.tables) {
    auto& list = static_cast<SharedBuilds*>(shared_.get())->list;
    for (auto& [w, build] : list) if (w == want) c.build = build;
    if (!c.build) {
      if (list.size() >= 8) list.erase(list.begin());   // (settings nobody waits for any more; a voice that does has hold of it)
      c.build = std::make_shared<SpreadBuild>(want);
      list.emplace_back(want, c.build);
    }
  }
  coming_ = std::move(c);
}

void SpreadVoice::bringNew(int n) {
  Coming& c = *coming_;
  c.left -= n;
  if (c.build) {
    c.build->workTo(1 - std::max(0.0, c.left) / c.time);
    if (c.build->finished()) {
      c.tables = keep(c.want, c.build->tables());
      auto& list = static_cast<SharedBuilds*>(shared_.get())->list;
      std::erase_if(list, [&](const auto& entry) { return entry.first == c.want; });
      c.build.reset();
    }
  }
  if (c.left > 0 || fadeAt_ < 1) return;
  std::swap(playing_, fading_);
  playing_.tables = c.tables;
  playing_.want = c.want;
  playing_.player.restart();
  fadeAt_ = 0;
  coming_.reset();
}

void SpreadVoice::render(int n, double freq, double motion, double width, float* outL, float* outR) {
  if (coming_) bringNew(n);
  playing_.player.render(*playing_.tables, n, freq / spreadBandPitch(playing_.want.band), motion, width, outL, outR);
  if (fadeAt_ >= 1) return;
  const double step = 1 / (kFadeMs * 0.001 * sampleRate_);
  fading_.player.render(*fading_.tables, n, freq / spreadBandPitch(fading_.want.band), motion, width, oldL_.data(), oldR_.data());
  for (int i = 0; i < n; i++) {
    fadeAt_ = std::min(1.0, fadeAt_ + step);
    const double a = js::sin(fadeAt_ * kPi * 0.5), b = js::cos(fadeAt_ * kPi * 0.5);
    outL[i] = static_cast<float>(outL[i] * a + oldL_[static_cast<std::size_t>(i)] * b);
    outR[i] = static_cast<float>(outR[i] * a + oldR_[static_cast<std::size_t>(i)] * b);
  }
}

}  // namespace wax
