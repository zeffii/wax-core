// Carve: a spectral mixer stage for mastering. Every lane is looked at in short windows (a 4096-sample FFT, a new one every 1024
// samples). In each band of the spectrum the loudest lane keeps its level and the quieter lanes that overlap it are dipped, so they stop
// masking and cancelling each other. A "lead" lane is never dipped: the others give way to it. The lanes are then added, still in the
// spectrum, and come out as one signal. It costs a delay of one window (N samples), and nothing at all when it is off.
// Port of webtracker src/audio/carve.js (the same arithmetic, in the same order, so the mix comes out the same).
//
// Use: push(id, left, right, n, lead) for each lane of a block, then pull(outL, outR, n, amount, depth, focus) once.
#pragma once

#include <memory>
#include <string>
#include <vector>

namespace wax {

class FftPlan;

constexpr int kCarveN = 4096, kCarveHop = 1024;

class Carve {
public:
  Carve(double sampleRate, int maxBlock);

  void reset();
  void push(const std::string& id, const float* left, const float* right, int n, bool lead);
  // Takes what was pushed since the last pull (a lane that did not push is silent) and writes the carved sum of the same length, one
  // window late.
  void pull(float* left, float* right, int n, double amount, double depth, double focus);

private:
  struct Lane {
    std::string id;
    std::vector<float> l, r, sl, sr;   // the input rings, and the block staged since the last pull
    bool staged = false, lead = false;
    std::vector<double> re, im, band, db, cur;
  };
  Lane& lane(const std::string& id);   // (kept in the order they first pushed: the order they are added in)
  void layout(double bandsPerOctave);
  void frame(double amount, double depth, double bandsPerOctave);

  double sampleRate_;
  int maxBlock_;
  const FftPlan& plan_;
  std::vector<double> window_;
  std::vector<std::unique_ptr<Lane>> lanes_;
  long long written_ = 0;
  std::vector<double> outL_, outR_, sumRe_, sumIm_;
  std::vector<float> bandOf_;   // the fractional band position of each bin (kept until the bands per octave change)
  double bandsPerOctave_ = 0;
  int bands_ = 0;
};

}  // namespace wax
