// Impulse-response reverb: partitioned FFT convolution in three stages (blocks of 128, 1024 and 4096 samples; the last is spread out
// over the blocks in between). The response is rebuilt a step per block in the background, as in webtracker
// src/audio/nodes/convolver.js (the web app's generator becomes a list of tasks run one per block, so the new response is
// installed at the same block).
//
// True stereo (native only, off by default): normally the left input meets the response's left channel and the right input its right one,
// so a sound panned hard left reverberates only on the left. In a real room it reaches both ears. True stereo does that with four responses,
// one from each source (the left input, the right input) to each ear. The inputs' spectra are shared, so only the multiplying doubles.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "core/js_math.h"
#include "nodes/all_nodes.h"
#include "nodes/fft.h"
#include "nodes/rooms.h"
#include "nodes/shared_dsp.h"

namespace wax {
namespace {

enum Param { kSample = 0, kSize, kDecay, kPredelay, kLowcut, kHighcut, kWidth, kLevel, kMix, kRoom, kTrueStereo };
// Where true stereo takes its two sources from. Off is the plain left-to-left, right-to-right of the web app.
enum TrueStereo { kOff = 0, kOn, kPair };
// "On" with a sample has one response for two sources: the right one is the left one mirrored, and stretched by this much, as a room is never
// quite symmetrical (an exact mirror image would make every centred sound's reverb mono).
constexpr double kMirrorStretch = 1.031;
constexpr int kB1 = 128, kB2 = 1024, kB3 = 4096;
const int kMaxP[3] = {7, 7, std::numeric_limits<int>::max()};
const int kStart[3] = {0, 896, 8064};
constexpr int kMaxSeconds = 8;

using FloatVec = std::vector<float>;
using FloatPtr = std::shared_ptr<FloatVec>;

struct Spectra {
  int count = 0;
  bool trueStereo = false;                  // all four responses are there; otherwise only [0][0] and [1][1]
  FloatPtr hRe[2][2], hIm[2][2];            // the response from an input to an ear
  FloatPtr fRe[2], fIm[2];                  // the inputs' history
};

// One stage: overlap-save partitioned convolution with block B; slow stages spread their output over the next block.
struct Stage {
  Stage(int b, bool s) : B(b), N(2 * b), bins(b + 1), slow(s), plan(&fftPlan(2 * b)), re(2 * b), im(2 * b) {
    for (int c = 0; c < 2; c++) {
      win[c].assign(static_cast<std::size_t>(N), 0.0);
      playing[c].assign(static_cast<std::size_t>(B), 0.0f);
      done[c].assign(static_cast<std::size_t>(B), 0.0f);
      yRe[c].assign(static_cast<std::size_t>(B) + 1, 0.0);
      yIm[c].assign(static_cast<std::size_t>(B) + 1, 0.0);
    }
  }

  void install(const Spectra& s) {
    P = s.count;
    trueStereo = s.trueStereo;
    for (int c = 0; c < 2; c++) {
      for (int ear = 0; ear < 2; ear++) { hRe[c][ear] = s.hRe[c][ear]; hIm[c][ear] = s.hIm[c][ear]; }
      fRe[c] = s.fRe[c]; fIm[c] = s.fIm[c];
    }
    head = 0; jobActive = false;
    for (int c = 0; c < 2; c++) {
      std::fill(win[c].begin(), win[c].end(), 0.0);
      std::fill(playing[c].begin(), playing[c].end(), 0.0f);
      std::fill(done[c].begin(), done[c].end(), 0.0f);
    }
    fill = 0;
  }

  // Everything one ear hears, for partitions k0 up to k1.
  void mac(int ear, int k0, int k1) {
    if (trueStereo) { macFrom(0, ear, k0, k1); macFrom(1, ear, k0, k1); }
    else macFrom(ear, ear, k0, k1);
  }

  void macFrom(int input, int ear, int k0, int k1) {
    double* yr = yRe[ear].data();
    double* yi = yIm[ear].data();
    const float* fr = fRe[input]->data();
    const float* fi = fIm[input]->data();
    const float* hr = hRe[input][ear]->data();
    const float* hi = hIm[input][ear]->data();
    for (int k = k0; k < k1; k++) {
      const std::size_t f = static_cast<std::size_t>(((head - k + P) % P) * bins), h = static_cast<std::size_t>(k * bins);
      for (int b = 0; b < bins; b++) {
        const double xr = fr[f + static_cast<std::size_t>(b)], xi = fi[f + static_cast<std::size_t>(b)];
        const double hre = hr[h + static_cast<std::size_t>(b)], him = hi[h + static_cast<std::size_t>(b)];
        yr[b] += xr * hre - xi * him;
        yi[b] += xr * him + xi * hre;
      }
    }
  }

  void finish(int c, float* into) {
    for (int b = 0; b <= B; b++) { re[static_cast<std::size_t>(b)] = yRe[c][static_cast<std::size_t>(b)]; im[static_cast<std::size_t>(b)] = yIm[c][static_cast<std::size_t>(b)]; }
    for (int b = B + 1; b < N; b++) { re[static_cast<std::size_t>(b)] = yRe[c][static_cast<std::size_t>(N - b)]; im[static_cast<std::size_t>(b)] = -yIm[c][static_cast<std::size_t>(N - b)]; }
    plan->run(re.data(), im.data(), true);
    for (int i = 0; i < B; i++) into[i] = static_cast<float>(re[static_cast<std::size_t>(B + i)]);
  }

  void boundary() {
    if (P == 0) {
      fill = 0;
      for (int c = 0; c < 2; c++) std::copy(win[c].begin() + B, win[c].begin() + 2 * B, win[c].begin());
      return;
    }
    head = (head + 1) % P;
    for (int c = 0; c < 2; c++) {
      std::copy(win[c].begin(), win[c].end(), re.begin());
      std::fill(im.begin(), im.end(), 0.0);
      plan->run(re.data(), im.data());
      const std::size_t at = static_cast<std::size_t>(head * bins);
      float* fr = fRe[c]->data();
      float* fi = fIm[c]->data();
      for (int b = 0; b < bins; b++) { fr[at + static_cast<std::size_t>(b)] = static_cast<float>(re[static_cast<std::size_t>(b)]); fi[at + static_cast<std::size_t>(b)] = static_cast<float>(im[static_cast<std::size_t>(b)]); }
      std::copy(win[c].begin() + B, win[c].begin() + 2 * B, win[c].begin());
    }
    if (slow) {
      for (int c = 0; c < 2; c++) playing[c] = done[c];
      for (int c = 0; c < 2; c++) { std::fill(yRe[c].begin(), yRe[c].end(), 0.0); std::fill(yIm[c].begin(), yIm[c].end(), 0.0); }
      jobActive = true; jobK = 0; jobFinished = false;
    } else {
      for (int c = 0; c < 2; c++) {
        std::fill(yRe[c].begin(), yRe[c].end(), 0.0); std::fill(yIm[c].begin(), yIm[c].end(), 0.0);
        mac(c, 0, P);
        finish(c, playing[c].data());
      }
    }
    fill = 0;
  }

  void advance() {
    if (!jobActive || jobFinished) return;
    const int target = fill >= B * 0.7 ? P : static_cast<int>(std::floor(static_cast<double>(P) * fill / (B * 0.7)));
    if (target > jobK) { for (int c = 0; c < 2; c++) mac(c, jobK, target); jobK = target; }
    if (jobK >= P) { for (int c = 0; c < 2; c++) finish(c, done[c].data()); jobFinished = true; }
  }

  void run(const float* inL, const float* inR, float* accL, float* accR, int n) {
    int pos = 0;
    while (pos < n) {
      const int take = std::min(n - pos, B - fill), f = fill;
      std::vector<double>& wL = win[0];
      std::vector<double>& wR = win[1];
      for (int i = 0; i < take; i++) {
        wL[static_cast<std::size_t>(B + f + i)] = inL[pos + i];
        wR[static_cast<std::size_t>(B + f + i)] = inR[pos + i];
        accL[pos + i] = static_cast<float>(static_cast<double>(accL[pos + i]) + playing[0][static_cast<std::size_t>(f + i)]);
        accR[pos + i] = static_cast<float>(static_cast<double>(accR[pos + i]) + playing[1][static_cast<std::size_t>(f + i)]);
      }
      fill += take; pos += take;
      if (fill == B) boundary();
    }
    if (slow) advance();
  }

  int B, N, bins;
  bool slow;
  const FftPlan* plan;
  std::vector<double> re, im;
  std::vector<double> win[2];
  FloatVec playing[2], done[2];
  std::vector<double> yRe[2], yIm[2];
  int fill = 0, head = 0, P = 0;
  bool jobActive = false, jobFinished = false;
  int jobK = 0;
  bool trueStereo = false;
  FloatPtr hRe[2][2], hIm[2][2], fRe[2], fIm[2];
};

struct Bank {
  std::shared_ptr<const SampleMessage> msg;
  double ratio = 1, gain = 1;
};

// One channel of a response: which samples it is read from, how fast, and which input and ear it joins.
struct Channel {
  std::shared_ptr<const SampleMessage> ir;
  bool right = false;    // the sample's right channel
  double step = 1;       // sample frames per frame of the response
  int input = 0, ear = 0;
  int len = 1;
  const std::vector<float>& source() const { return right ? ir->right : ir->data; }
};

// The state of one rebuild of the response, worked through a task at a time.
struct BuildState {
  std::vector<Channel> channels;   // one (a mono response, for both sides), two (stereo) or four (true stereo)
  double irGain = 1, sampleRate = 44100;
  int len = 1;                     // the longest channel's
  double fade = 0, energy = 0, gain = 0;
  std::vector<FloatVec> hs;        // the shaped channels
  Spectra out[3];
  bool allocated[3] = {false, false, false};
  std::vector<std::function<void()>> tasks;
  std::size_t next = 0;
};

class Convolver final : public Node {
public:
  explicit Convolver(const NodeContext& context)
      : sampleRate_(context.sampleRate), wl_(context.maxBlock, 0.0f), wr_(context.maxBlock, 0.0f),
        maxPre_(static_cast<int>(std::ceil(context.sampleRate * 0.5)) + 1), maxLen_(static_cast<int>(std::floor(kMaxSeconds * context.sampleRate))) {
    stages_.reserve(3);
    stages_.emplace_back(kB1, false);
    stages_.emplace_back(kB2, false);
    stages_.emplace_back(kB3, true);
    pre_[0].assign(static_cast<std::size_t>(maxPre_), 0.0f);
    pre_[1].assign(static_cast<std::size_t>(maxPre_), 0.0f);
  }

  void sample(const std::shared_ptr<const SampleMessage>& message) override {
    const std::size_t slot = static_cast<std::size_t>(std::max(0, message->slot));
    if (bank_.size() <= slot) bank_.resize(slot + 1);
    auto S = std::make_unique<Bank>();
    S->msg = message;
    S->ratio = message->rate / sampleRate_;
    S->gain = message->volume * message->globalVolume;
    bank_[slot] = std::move(S);
    irVersion_++;
  }

  void process(const float* const* inputs, float* const* outputs, int n, const float* params, const int* slots) override {
    const float* inL = inputs[0];
    const float* inR = inputs[1];
    float* outL = outputs[0];
    float* outR = outputs[1];
    auto g = [&](int i) { return static_cast<double>(params[slots[i]]); };
    // a built-in room stands in for the sample: it takes a slot number after the 256 the project can have
    const int room = std::max(0, std::min(kRoomCount, static_cast<int>(std::floor(g(kRoom)))));
    const int slot = room > 0 ? 255 + room : std::max(0, std::min(255, static_cast<int>(std::floor(g(kSample)))));
    const std::int64_t sizeKey = std::llround(g(kSize) * 1000), decayKey = std::llround(g(kDecay) * 100);
    const int trueStereo = std::max(0, std::min(static_cast<int>(kPair), static_cast<int>(std::floor(g(kTrueStereo)))));
    const Sig sig{slot, sizeKey, decayKey, trueStereo, irVersion_};
    if (!haveWant_ || !(sig == want_)) {
      want_ = sig; haveWant_ = true; stable_ = 0;
      if (job_ && !(jobSig_ == sig)) { job_.reset(); haveBuilt_ = false; }
    } else if (stable_ < 1000) stable_++;
    const Responses from = room > 0 ? roomResponses(room, trueStereo) : sampleResponses(slot, trueStereo);
    if (!job_ && stable_ >= 12 && !(haveBuilt_ && built_ == want_) && from.first) {
      job_ = startBuild(from, g(kSize), g(kDecay));
      jobSig_ = want_;
      built_ = want_; haveBuilt_ = true;
    }
    if (job_) {
      if (job_->next < job_->tasks.size()) job_->tasks[job_->next++]();
      else { for (int s = 0; s < 3; s++) stages_[static_cast<std::size_t>(s)].install(job_->out[s]); job_.reset(); }
    }
    if (static_cast<int>(wl_.size()) < n) { wl_.assign(static_cast<std::size_t>(n), 0.0f); wr_.assign(static_cast<std::size_t>(n), 0.0f); }
    std::fill(wl_.begin(), wl_.begin() + n, 0.0f);
    std::fill(wr_.begin(), wr_.begin() + n, 0.0f);
    for (Stage& st : stages_) st.run(inL, inR, wl_.data(), wr_.data(), n);
    const double mix = g(kMix), level = js::pow(10, g(kLevel) / 20), width = g(kWidth);
    const int pd = std::min(maxPre_ - 1, jsRoundInt(g(kPredelay) * 0.001 * sampleRate_));
    const double sr = sampleRate_;
    const double aLow = 1 - js::exp(-2 * kPi * g(kLowcut) / sr), aHigh = 1 - js::exp(-2 * kPi * std::min(g(kHighcut), sr * 0.45) / sr);
    const bool useLow = g(kLowcut) > 25, useHigh = g(kHighcut) < 19000;
    for (int i = 0; i < n; i++) {
      pre_[0][static_cast<std::size_t>(pw_)] = wl_[static_cast<std::size_t>(i)];
      pre_[1][static_cast<std::size_t>(pw_)] = wr_[static_cast<std::size_t>(i)];
      int r = pw_ - pd;
      if (r < 0) r += maxPre_;
      double l = pre_[0][static_cast<std::size_t>(r)], rr = pre_[1][static_cast<std::size_t>(r)];
      if (++pw_ == maxPre_) pw_ = 0;
      if (width != 1) { const double m = (l + rr) * 0.5, s = (l - rr) * 0.5 * width; l = m + s; rr = m - s; }
      for (int c = 0; c < 2; c++) {
        double v = c ? rr : l;
        if (useLow) {
          lp_[c * 2] += aLow * (v - lp_[c * 2]); v -= lp_[c * 2];
          lp_[c * 2 + 1] += aLow * (v - lp_[c * 2 + 1]); v -= lp_[c * 2 + 1];
        }
        if (useHigh) {
          hc_[c * 2] += aHigh * (v - hc_[c * 2]); v = hc_[c * 2];
          hc_[c * 2 + 1] += aHigh * (v - hc_[c * 2 + 1]); v = hc_[c * 2 + 1];
        }
        const double dry = c ? inR[i] : inL[i];
        (c ? outR : outL)[i] = static_cast<float>(dry * (1 - mix) + v * level * mix);
      }
    }
    if (!std::isfinite(lp_[0] + lp_[1] + hc_[0] + hc_[1] + static_cast<double>(outL[0]) + static_cast<double>(outR[0]))) {
      for (int k = 0; k < 4; k++) { lp_[k] = 0; hc_[k] = 0; }
    }
  }

private:
  // What a response is built from: one sample, or for true stereo the left source's and the right source's. No `first`: not there (yet).
  struct Responses {
    const Bank* first = nullptr;
    const Bank* second = nullptr;
    bool mirror = false;   // true stereo from `first` alone
  };

  Responses sampleResponses(int slot, int trueStereo) const {
    const auto at = [&](int s) { return s < static_cast<int>(bank_.size()) ? bank_[static_cast<std::size_t>(s)].get() : nullptr; };
    Responses from{at(slot)};
    if (trueStereo == kPair) from.second = at(slot + 1);
    // a mono sample says nothing about the sides, so it stays as it is
    if (trueStereo != kOff && !from.second && from.first) from.mirror = !from.first->msg->right.empty();
    return from;
  }

  // A built-in room: the sound in the middle, or for true stereo from the left and from the right.
  Responses roomResponses(int room, int trueStereo) {
    if (trueStereo == kOff) return {roomBank(room, RoomSource::Centre)};
    const Bank*& left = roomPair_[0];
    const Bank*& right = roomPair_[1];
    if (roomPairOf_ != room) { left = right = nullptr; roomPairOf_ = room; }
    if (!left) { left = roomBank(room, RoomSource::Left); return {}; }   // (one a block: making a room takes a while)
    if (!right) { right = roomBank(room, RoomSource::Right); return {}; }
    return {left, right};
  }

  // The response of a built-in room, made the first time it is asked for.
  const Bank* roomBank(int room, RoomSource source) {
    std::unique_ptr<Bank>& kept = rooms_[static_cast<std::size_t>(room - 1)][static_cast<std::size_t>(source)];
    if (!kept) {
      kept = std::make_unique<Bank>();
      kept->msg = makeRoom(room, sampleRate_, source);
      kept->ratio = 1;   // (made at the engine's rate)
      kept->gain = 1;
    }
    return kept.get();
  }

  struct Sig {
    int slot = 0;
    std::int64_t size = 0, decay = 0;
    int trueStereo = 0, version = 0;
    bool operator==(const Sig& o) const { return slot == o.slot && size == o.size && decay == o.decay && trueStereo == o.trueStereo && version == o.version; }
  };

  std::vector<Channel> channelsOf(const Responses& from, double size) const {
    std::vector<Channel> channels;
    const auto add = [&](const Bank& bank, bool right, double stretch, int input, int ear) {
      Channel channel;
      channel.ir = bank.msg;
      channel.right = right && !bank.msg->right.empty();
      channel.step = bank.ratio / size / stretch;
      channel.input = input; channel.ear = ear;
      const double srcLen = static_cast<double>(channel.source().size());
      channel.len = std::max(1, std::min(maxLen_, static_cast<int>(std::floor((srcLen - 1) / channel.step))));
      channels.push_back(channel);
    };
    if (from.second || from.mirror) {
      const Bank& other = from.second ? *from.second : *from.first;
      const double stretch = from.mirror ? kMirrorStretch : 1;
      add(*from.first, false, 1, 0, 0);
      add(*from.first, true, 1, 0, 1);
      add(other, from.mirror, stretch, 1, 0);    // (mirrored: the ears swapped)
      add(other, !from.mirror, stretch, 1, 1);
    } else {
      add(*from.first, false, 1, 0, 0);
      if (!from.first->msg->right.empty()) add(*from.first, true, 1, 1, 1);
    }
    return channels;
  }

  // Plans the rebuild: one task for each place the web app's generator yields.
  std::unique_ptr<BuildState> startBuild(const Responses& from, double size, double decay) {
    auto st = std::make_unique<BuildState>();
    BuildState* s = st.get();
    s->irGain = from.first->gain; s->sampleRate = sampleRate_;
    s->channels = channelsOf(from, size);
    for (const Channel& channel : s->channels) s->len = std::max(s->len, channel.len);
    const int len = s->len, channels = static_cast<int>(s->channels.size());
    s->hs.assign(s->channels.size(), FloatVec(static_cast<std::size_t>(len), 0.0f));
    s->fade = decay < 10 ? 6.9078 / (decay * sampleRate_) : 0;
    // shaping the response: stretched, faded
    for (int c = 0; c < channels; c++) {
      const int channelLen = s->channels[static_cast<std::size_t>(c)].len;
      for (int i0 = 0; i0 < channelLen; i0 += 8192) {
        s->tasks.push_back([s, c, i0, channelLen] {
          const Channel& channel = s->channels[static_cast<std::size_t>(c)];
          const std::vector<float>& src = channel.source();
          FloatVec& dst = s->hs[static_cast<std::size_t>(c)];
          const int end = std::min(channelLen, i0 + 8192);
          for (int i = i0; i < end; i++) {
            const double p = i * channel.step;
            const int j = static_cast<int>(p);
            const double f = p - j;
            const double next = static_cast<std::size_t>(j) + 1 < src.size() ? static_cast<double>(src[static_cast<std::size_t>(j) + 1]) : 0.0;
            const double v = (src[static_cast<std::size_t>(j)] * (1 - f) + next * f) * (s->fade != 0 ? js::exp(-s->fade * i) : 1);
            dst[static_cast<std::size_t>(i)] = static_cast<float>(v);
            s->energy += v * v;
          }
        });
      }
    }
    // normalising
    bool first = true;
    for (int c = 0; c < channels; c++) {
      for (int i0 = 0; i0 < len; i0 += 16384) {
        const bool prelude = first;
        first = false;
        s->tasks.push_back([s, c, i0, len, prelude] {
          // (true stereo spreads each input over both ears, and each ear hears both inputs: over two again, so it is as loud as plain stereo)
          if (prelude) s->gain = s->energy > 1e-12 ? s->irGain / std::sqrt(s->energy / (s->channels.size() > 1 ? 2 : 1)) : 0;
          FloatVec& h = s->hs[static_cast<std::size_t>(c)];
          const int end = std::min(len, i0 + 16384);
          for (int i = i0; i < end; i++) h[static_cast<std::size_t>(i)] = static_cast<float>(h[static_cast<std::size_t>(i)] * s->gain);
        });
      }
    }
    // each stage's partitions
    for (int stage = 0; stage < 3; stage++) {
      const int B = stage == 0 ? kB1 : stage == 1 ? kB2 : kB3, bins = B + 1;
      const int count = len > kStart[stage] ? std::min(kMaxP[stage], static_cast<int>(std::ceil(static_cast<double>(len - kStart[stage]) / B))) : 0;
      auto allocate = [s, stage, count, bins] {
        if (s->allocated[stage]) return;
        s->allocated[stage] = true;
        Spectra& o = s->out[stage];
        o.count = count;
        o.trueStereo = s->channels.size() == 4;
        const std::size_t spectrumLength = static_cast<std::size_t>(count) * static_cast<std::size_t>(bins);
        for (const Channel& channel : s->channels) {
          o.hRe[channel.input][channel.ear] = std::make_shared<FloatVec>(spectrumLength, 0.0f);
          o.hIm[channel.input][channel.ear] = std::make_shared<FloatVec>(spectrumLength, 0.0f);
        }
      };
      for (int c = 0; c < channels; c++) {
        for (int k = 0; k < count; k++) {
          s->tasks.push_back([s, stage, c, k, B, bins, len, allocate] {
            allocate();
            const FloatVec& seg = s->hs[static_cast<std::size_t>(c)];
            const Channel& channel = s->channels[static_cast<std::size_t>(c)];
            std::vector<double> re(static_cast<std::size_t>(2 * B), 0.0), im(static_cast<std::size_t>(2 * B), 0.0);
            const int a = kStart[stage] + k * B;
            for (int i = 0; i < B && a + i < len; i++) re[static_cast<std::size_t>(i)] = seg[static_cast<std::size_t>(a + i)];
            fftPlan(2 * B).run(re.data(), im.data());
            Spectra& o = s->out[stage];
            for (int b = 0; b < bins; b++) {
              (*o.hRe[channel.input][channel.ear])[static_cast<std::size_t>(k * bins + b)] = static_cast<float>(re[static_cast<std::size_t>(b)]);
              (*o.hIm[channel.input][channel.ear])[static_cast<std::size_t>(k * bins + b)] = static_cast<float>(im[static_cast<std::size_t>(b)]);
            }
          });
        }
      }
      s->tasks.push_back([s, stage, count, bins, allocate] {
        allocate();
        Spectra& o = s->out[stage];
        if (s->channels.size() == 1) { o.hRe[1][1] = o.hRe[0][0]; o.hIm[1][1] = o.hIm[0][0]; }   // mono: the same for both sides
        const std::size_t spectrumLength = static_cast<std::size_t>(std::max(1, count)) * static_cast<std::size_t>(bins);
        for (int c = 0; c < 2; c++) { o.fRe[c] = std::make_shared<FloatVec>(spectrumLength, 0.0f); o.fIm[c] = std::make_shared<FloatVec>(spectrumLength, 0.0f); }
      });
    }
    return st;
  }

  double sampleRate_;
  std::vector<std::unique_ptr<Bank>> bank_;
  std::unique_ptr<Bank> rooms_[kRoomCount][3];   // by where the sound is (RoomSource)
  const Bank* roomPair_[2] = {nullptr, nullptr};
  int roomPairOf_ = 0;
  std::vector<Stage> stages_;
  int irVersion_ = 0;
  Sig want_, built_, jobSig_;
  bool haveWant_ = false, haveBuilt_ = false;
  int stable_ = 0;
  std::unique_ptr<BuildState> job_;
  FloatVec wl_, wr_;
  int maxPre_, maxLen_;
  FloatVec pre_[2];
  int pw_ = 0;
  double lp_[4] = {0, 0, 0, 0}, hc_[4] = {0, 0, 0, 0};
};

}  // namespace

void registerConvolver(NodeRegistry& registry) {
  NodeType type;
  type.type = "convolver";
  type.inputs = {"in"};
  type.outputs = {"out"};
  type.kinds = {{"in", PortKind::Stereo}, {"out", PortKind::Stereo}};
  type.isEffect = true;
  type.params = {
    {"sample", 0, 255, 0, true}, {"size", 0.25, 2, 1}, {"decay", 0.05, 10, 10}, {"predelay", 0, 500, 0}, {"lowcut", 20, 2000, 20}, {"highcut", 1000, 20000, 20000},
    {"width", 0, 1.5, 1}, {"level", -24, 12, 0}, {"mix", 0, 1, 0.3},
    {"room", 0, kRoomCount, 0, true},   // 0: the sample is the response; 1 studio, 2 chamber, 3 hall, 4 church, 5 stonehenge
    {"truestereo", 0, kPair, 0, true},   // off, on, pair (the sample is the left source's response and the next sample the right one's)
  };
  type.create = [](const NodeContext& context) { return std::make_unique<Convolver>(context); };
  registry.add(std::move(type));
}

}  // namespace wax
