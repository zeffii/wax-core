// Simplify: keeps only the strongest few Gabor atoms of each frame (matching pursuit over Hann-windowed sines, their pitch
// read between bins); `out` is the atoms, `rest` everything else, the two adding up to the sound one frame late. Stereo, each
// side on its own. Latency is one frame (`size`). Port of webtracker src/audio/nodes/simplify.js.
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/js_math.h"
#include "nodes/all_nodes.h"
#include "nodes/stft.h"

namespace wax {
namespace {

enum Param { kAtoms = 0, kFloor, kStick, kSize };
constexpr int kSpread = 3;   // bins either side of an atom's own that its shape reaches
constexpr double kPi = 3.141592653589793;

// The spectrum, at `x` bins from its pitch, of a sine of amplitude 2 through the frame's Hann window: the window's three
// cosines, each a Dirichlet kernel (as the web's hannShape).
void hannShape(double x, int n, double& outRe, double& outIm) {
  constexpr double shifts[3][2] = {{0, 0.5}, {-1, -0.25}, {1, -0.25}};
  double r = 0, i = 0;
  for (const auto& sg : shifts) {
    const double y = x + sg[0], ph = -kPi * y * (n - 1) / n, s = js::sin(kPi * y / n);
    const double m = std::fabs(s) < 1e-12 ? n : js::sin(kPi * y) / s;
    r += sg[1] * m * js::cos(ph);
    i += sg[1] * m * js::sin(ph);
  }
  outRe = r;
  outIm = i;
}

class Simplify final : public Node {
public:
  explicit Simplify(const NodeContext&)
      : re_(kStftMaxSize), im_(kStftMaxSize), reR_(kStftMaxSize), imR_(kStftMaxSize), power_(kStftMaxSize / 2 + 1) {}

  void process(const float* const* inputs, float* const* outputs, int count, const float* params, const int* slots) override {
    const int want = stftSizeOf(params[slots[kSize]]);
    if (want != n_) start(want);
    const int atoms = std::max(1, std::min(64, jsRoundInt(params[slots[kAtoms]])));
    const double floor = js::pow(10, static_cast<double>(params[slots[kFloor]]) / 10);   // (on power)
    const double stick = std::max(0.0, std::min(1.0, static_cast<double>(params[slots[kStick]])));
    for (int c = 0; c < 2; c++) {
      Channel& s = *ch_[c];
      const float* x = inputs[c];
      float* o = outputs[c];
      float* r = outputs[2 + c];
      for (int i = 0; i < count; i++) {
        if (s.a.push(x[i])) { s.a.fill(re_.data(), im_.data()); frame(s, atoms, floor, stick); }
        o[i] = static_cast<float>(s.out.take(s.a.t()));
        r[i] = static_cast<float>(s.rest.take(s.a.t()));
      }
    }
  }

private:
  struct Channel {
    explicit Channel(int n) : a(n), out(n), rest(n), was(static_cast<std::size_t>(n / 2 + 1), 0), now(static_cast<std::size_t>(n / 2 + 1), 0) {}
    Analyser a;
    Resynth out, rest;
    std::vector<unsigned char> was, now;   // the bins that were atoms last frame, and this one
  };

  void start(int size) {
    n_ = size;
    for (auto& c : ch_) c = std::make_unique<Channel>(n_);
  }

  // One frame of one channel: the spectrum is in re_/im_; the atoms go to re_/im_, the rest to reR_/imR_.
  void frame(Channel& s, int atoms, double floor, double stick) {
    const int half = n_ >> 1;
    const double favour = 1 + 3 * stick;
    for (int k = 0; k <= half; k++) {
      reR_[k] = re_[k]; imR_[k] = im_[k]; re_[k] = 0; im_[k] = 0;
      power_[k] = reR_[k] * reR_[k] + imR_[k] * imR_[k];
    }
    std::fill(s.now.begin(), s.now.end(), 0);
    double top = -1;
    for (int a = 0; a < atoms; a++) {
      double best = 0;
      int at = -1;   // the loudest bin left (one that was an atom last frame counts louder by `favour`)
      for (int k = 1; k < half; k++) {
        const double v = s.was[static_cast<std::size_t>(k)] ? power_[k] * favour : power_[k];
        if (v > best) { best = v; at = k; }
      }
      if (at < 0) break;
      if (top < 0) top = power_[at];
      if (power_[at] <= top * floor) break;
      // the sine's pitch between bins, from the heights either side (the Hann rule), at most half a bin off
      const double lo = std::sqrt(power_[at - 1]), mid = std::sqrt(power_[at]), hi = std::sqrt(power_[at + 1]);
      double off = hi >= lo ? (2 * hi - mid) / (mid + hi) : -(2 * lo - mid) / (mid + lo);
      off = std::max(-0.5, std::min(0.5, std::isfinite(off) ? off : 0.0));
      double pr = 0, pi = 0;
      hannShape(-off, n_, pr, pi);
      const double d = pr * pr + pi * pi;
      const double cr = (reR_[at] * pr + imR_[at] * pi) / d, ci = (imR_[at] * pr - reR_[at] * pi) / d;
      for (int k = std::max(1, at - kSpread); k <= std::min(half - 1, at + kSpread); k++) {
        double wr = 0, wi = 0;
        hannShape(k - at - off, n_, wr, wi);
        const double vr = cr * wr - ci * wi, vi = cr * wi + ci * wr;
        re_[k] += vr; im_[k] += vi;
        reR_[k] -= vr; imR_[k] -= vi;
        power_[k] = reR_[k] * reR_[k] + imR_[k] * imR_[k];
      }
      s.now[static_cast<std::size_t>(at)] = 1;
    }
    s.was = s.now;
    mirrorSpectrum(re_.data(), im_.data(), n_);
    mirrorSpectrum(reR_.data(), imR_.data(), n_);
    s.out.add(re_.data(), im_.data(), s.a.t());
    s.rest.add(reR_.data(), imR_.data(), s.a.t());
  }

  std::vector<double> re_, im_, reR_, imR_, power_;
  int n_ = 0;
  std::unique_ptr<Channel> ch_[2];
};

}  // namespace

void registerSimplify(NodeRegistry& registry) {
  NodeType type;
  type.type = "simplify";
  type.inputs = {"in"};
  type.outputs = {"out", "rest"};
  type.kinds = {{"in", PortKind::Stereo}, {"out", PortKind::Stereo}, {"rest", PortKind::Stereo}};
  type.isEffect = true;
  type.latency = [](const std::map<std::string, double>& settings, double) { return static_cast<double>(stftSizeOf(settings.at("size")) - 1); };
  type.params = {{"atoms", 1, 64, 8, true}, {"floor", -90, 0, -50}, {"stick", 0, 1, 0.3}, {"size", 0, 2, 1, true}};
  type.create = [](const NodeContext& context) { return std::make_unique<Simplify>(context); };
  registry.add(std::move(type));
}

}  // namespace wax
