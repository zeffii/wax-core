// Tests: Piano 3 (nodes/piano3*.h), a native-only node, so there is no web render to compare with.
#include "tests/support.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <vector>

#include "app/machines.h"
#include "app/units.h"
#include "core/node_registry.h"
#include "nodes/piano3_board.h"
#include "nodes/piano3_knock.h"

using tests::check;

namespace {

constexpr double kRate = 48000;
constexpr int kBlock = 128;
using Settings = std::map<std::string, double>;

struct Piano {
  const wax::NodeType& type = *wax::builtinNodes().find("piano3");
  wax::Clock clock;
  std::vector<float> params;
  std::vector<int> slots;
  std::unique_ptr<wax::Node> node;
  std::vector<float> left, right;

  explicit Piano(const Settings& settings = {}) {
    for (const wax::ParamSpec& p : type.params) { slots.push_back(static_cast<int>(slots.size())); params.push_back(static_cast<float>(p.def)); }
    for (const auto& [name, value] : settings) set(name, value);
    wax::NodeContext context;
    context.sampleRate = kRate;
    context.clock = &clock;
    node = type.create(context);
  }
  void set(const std::string& name, double value) {
    const int at = type.paramIndex(name);
    check(at >= 0, "piano3 has a parameter " + name);
    params[static_cast<std::size_t>(std::max(0, at))] = static_cast<float>(value);
  }
  void send(wax::NoteType kind, int key, double velocity = 0.8) { wax::NoteEvent e; e.type = kind; e.note = key; e.vel = velocity; node->note(e); }
  void on(int key, double velocity = 0.8) { send(wax::NoteType::On, key, velocity); }
  void off(int key) { send(wax::NoteType::Off, key); }
  void run(double seconds) {
    float l[kBlock], r[kBlock];
    float* out[] = {l, r};
    for (int b = 0; b < static_cast<int>(seconds * kRate / kBlock); b++) {
      node->process(nullptr, out, kBlock, params.data(), slots.data());
      left.insert(left.end(), l, l + kBlock);
      right.insert(right.end(), r, r + kBlock);
    }
  }
  double level(double from, double to) const {   // dB
    double sum = 1e-20;
    for (std::size_t i = static_cast<std::size_t>(from * kRate); i < std::min(left.size(), static_cast<std::size_t>(to * kRate)); i++) sum += left[i] * left[i] + right[i] * right[i];
    return 10 * std::log10(sum / ((to - from) * kRate));
  }
};

const Settings kStringsOnly = {{"knock", -60}};

Settings with(Settings a, const Settings& b) { for (const auto& [k, v] : b) a[k] = v; return a; }

// The knock alone: two pianos that differ only in it, one taken from the other.
std::vector<float> knockOf(const Settings& settings, double hold, double seconds) {
  std::vector<float> out;
  Piano loud(settings), none(with(settings, kStringsOnly));
  for (Piano* p : {&loud, &none}) { p->on(60); p->run(hold); p->off(60); p->run(seconds - hold); }
  for (std::size_t i = 0; i < loud.left.size(); i++) out.push_back(loud.left[i] - none.left[i]);
  return out;
}

double levelOf(const std::vector<float>& x, double from, double to) {
  double sum = 1e-20;
  for (std::size_t i = static_cast<std::size_t>(from * kRate); i < static_cast<std::size_t>(to * kRate); i++) sum += x[i] * x[i];
  return 10 * std::log10(sum / ((to - from) * kRate));
}

}  // namespace

WAX_TEST("piano3", testConvolutionBank) {   // against the plain sum it stands for
  wax::piano3::Responses responses;
  std::uint32_t x = 7;
  const auto dice = [&] { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return static_cast<float>(x / 4294967296.0 - 0.5); };
  const std::size_t lengths[2][3] = {{100, 3000, 9000}, {5000, 0, 2049}};
  for (int ear = 0; ear < 2; ear++) for (const std::size_t n : lengths[ear]) { std::vector<float> h(n); for (float& v : h) v = dice(); responses.to[ear].push_back(h); }
  wax::piano3::ConvolutionBank bank(responses);
  std::vector<std::vector<float>> in(3);
  double worst = 0;
  for (int i = 0; i < 12000; i++) {
    float now[3];
    for (std::size_t c = 0; c < 3; c++) in[c].push_back(now[c] = dice());
    float out[2];
    bank.next(now, out[0], out[1]);
    if (i % 97 != 0) continue;
    for (int ear = 0; ear < 2; ear++) {
      double sum = 0;
      for (std::size_t c = 0; c < 3; c++) { const std::vector<float>& h = responses.to[ear][c]; for (std::size_t k = 0; k < h.size() && k <= static_cast<std::size_t>(i); k++) sum += h[k] * in[c][static_cast<std::size_t>(i) - k]; }
      worst = std::max(worst, std::abs(sum - out[ear]));
    }
  }
  check(worst < 2e-4, "the convolution bank is the plain convolution, without delay (off by " + std::to_string(worst) + ")");
}

WAX_TEST("piano3", testKnockIsApart) {
  const Settings dry = {{"knockroom", 0}, {"knock", 6}};
  const std::vector<float> held = knockOf(dry, 1.0, 1.2), released = knockOf(dry, 0.02, 1.2);
  double off = 0;
  for (std::size_t i = 0; i < held.size(); i++) off = std::max(off, static_cast<double>(std::abs(held[i] - released[i])));
  check(off < 1e-5, "the dampers have no part in the knock");
  check(levelOf(held, 0, 0.03) > levelOf(held, 0.2, 0.3) + 40, "the dry knock is over in a moment");
  const std::vector<float> low = knockOf(with(dry, {{"knock", 0}}), 1.0, 1.2);
  check(std::abs(levelOf(held, 0, 0.05) - levelOf(low, 0, 0.05) - 6) < 0.1, "its level is its own");
}

WAX_TEST("piano3", testKnockRoom) {
  const auto room = [](double seconds, double mix, double delay = 0, double tone = 0.5) { return knockOf({{"knockroom", mix}, {"knocktime", seconds}, {"knockdelay", delay}, {"knocktone", tone}, {"knock", 6}}, 2.0, 2.5); };
  const std::vector<float> small = room(0.3, 1), large = room(2, 1), quiet = room(2, 0.5);
  check(std::abs(levelOf(large, 0.5, 0.6) - levelOf(large, 1.5, 1.6) - 30) < 5, "knocktime is the time to fall 60 dB");
  check(levelOf(large, 0.5, 0.6) > levelOf(small, 0.5, 0.6) + 30, "a longer room rings longer");
  check(std::abs(levelOf(large, 0.4, 0.8) - levelOf(quiet, 0.4, 0.8) - 6) < 0.3, "knockroom is its level");
  check(std::abs(levelOf(room(1, 1, 150), 0.35, 0.45) - levelOf(room(1, 1), 0.2, 0.3)) < 2, "knockdelay moves it later");
  Piano strings(with(kStringsOnly, {{"knockroom", 0}})), same(with(kStringsOnly, {{"knockroom", 2}, {"knocktime", 6}}));
  for (Piano* p : {&strings, &same}) { p->on(50); p->run(0.5); }
  check(strings.left == same.left, "the strings do not go through it");
}

WAX_TEST("piano3", testKnockDamping) {
  const auto bands = [](double damp) {   // the level under about 200 Hz and over about 700, just after the blow and a little later
    const std::vector<float> knock = knockOf({{"knockdamp", damp}, {"knocklowcut", 20}, {"knockcomb", 0}}, 0.5, 0.6);
    std::vector<float> low, rest;
    float a = 0, b = 0, c = 0, d = 0, e = 0;
    for (const float x : knock) {
      a += 0.025f * (x - a);
      b += 0.025f * (a - b);
      low.push_back(b);
      c += 0.09f * (x - c);          // three high passes: the thud must not leak into the rest
      const float once = x - c;
      d += 0.09f * (once - d);
      const float twice = once - d;
      e += 0.09f * (twice - e);
      rest.push_back(twice - e);
    }
    return std::array<double, 3>{levelOf(rest, 0, 0.006), levelOf(rest, 0.04, 0.08), levelOf(low, 0.04, 0.08)};
  };
  const std::array<double, 3> open = bands(0), damped = bands(1);
  check(open[1] - damped[1] > 9, "knockdamp shortens the middle of the knock");
  check(open[0] - damped[0] < 5, "and leaves the blow itself");
  check(open[2] - damped[2] < open[1] - damped[1] - 4, "and the low thud more than the middle");
}

WAX_TEST("piano3", testKnockLowCut) {
  const auto low = [](double hz) {
    std::vector<float> knock = knockOf({{"knocklowcut", hz}, {"knockcomb", 0}}, 0.3, 0.4);
    float a = 0, b = 0;
    for (float& x : knock) { a += 0.012f * (x - a); b += 0.012f * (a - b); x = b; }   // under about 90 Hz
    return levelOf(knock, 0, 0.1);
  };
  check(low(20) - low(400) > 12, "knocklowcut takes the low end out of the knock");
}

WAX_TEST("piano3", testKnockComb) {
  // How much of the knock is on the note's harmonics rather than halfway between them, in dB.
  const auto pitched = [](double comb, double tune) {
    const std::vector<float> knock = knockOf({{"knockcomb", comb}, {"tune", tune}, {"knockdamp", 0}}, 0.3, 0.4);
    const double f0 = 440 * std::exp2((60 - 69 + tune) / 12);
    const auto power = [&](double hz) {
      double re = 0, im = 0;
      for (std::size_t i = 0; i < static_cast<std::size_t>(0.2 * kRate); i++) { const double at = 6.283185307179586 * hz * static_cast<double>(i) / kRate; re += knock[i] * std::cos(at); im += knock[i] * std::sin(at); }
      return re * re + im * im;
    };
    double on = 0, between = 0;
    for (int n = 1; n <= 10; n++) for (int around = -3; around <= 3; around++) { on += power((n + around * 0.03) * f0); between += power((n + 0.5 + around * 0.03) * f0); }
    return 10 * std::log10(on / between);
  };
  check(pitched(1, 0) > pitched(0, 0) + 8, "knockcomb rings the knock at the note's pitch");
  check(pitched(1, 5) > pitched(0, 5) + 8, "and follows tune");
}

WAX_TEST("piano3", testDampersAndPedal) {
  const auto after = [](double pedal, int key) { Piano p(with(kStringsOnly, {{"pedal", pedal}, {"air", 0}})); p.on(key); p.run(0.5); p.off(key); p.run(1.0); return p.level(1.2, 1.4) - p.level(0.3, 0.5); };
  const double up = after(0, 55), half = after(0.6, 55), down = after(1, 55);
  check(up < -50, "a key let go is stilled");
  check(down > -20, "with the pedal it rings on");
  check(half > up + 10 && half < down - 5, "half the pedal lies between");
  check(after(0, 92) > -45, "the top keys have no dampers");
}

WAX_TEST("piano3", testTouch) {
  const auto loud = [](int key, double velocity) { Piano p(kStringsOnly); p.on(key, velocity); p.run(0.4); return p.level(0.02, 0.4); };
  double worst = 0;
  for (int key = 22; key < 108; key++) worst = std::max(worst, std::abs(loud(key, 0.6) - loud(key - 1, 0.6)));
  check(worst < 5, "neighbouring keys are alike in level (at most " + std::to_string(worst) + " dB apart)");
  for (const int key : {30, 60, 90}) check(loud(key, 1) > loud(key, 0.6) + 2 && loud(key, 0.6) > loud(key, 0.2) + 4, "the harder the louder");
}

WAX_TEST("piano3", testStaysBounded) {
  std::uint32_t seed = 11;
  const auto dice = [&] { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0; };
  bool finite = true;
  double loudest = 0;
  for (int round = 0; round < 12; round++) {
    Piano p;
    for (int step = 0; step < 6; step++) {
      for (const wax::ParamSpec& s : p.type.params) p.set(s.name, s.isInt ? std::round(s.min + dice() * (s.max - s.min)) : s.min + dice() * (s.max - s.min));
      p.set("knock", std::min(6.0, dice() * 60 - 50));
      for (int k = 0; k < 4; k++) { p.on(15 + static_cast<int>(dice() * 100), dice()); p.off(21 + static_cast<int>(dice() * 88)); }
      p.run(0.1);
    }
    for (const float x : p.left) { finite &= std::isfinite(x); loudest = std::max(loudest, static_cast<double>(std::abs(x))); }
  }
  check(finite && loudest < 20, "no setting makes it blow up (loudest " + std::to_string(loudest) + ")");
}

WAX_TEST("piano3", testSilence) {
  Piano p;
  p.on(60); p.run(0.2); p.off(60); p.run(5);
  check(!p.node->busy() && p.level(4.9, 5.1) < -190, "it ends in silence, and says so");
  p.on(60); p.run(0.2);
  p.send(wax::NoteType::Cut, 0);
  const double before = static_cast<double>(p.left.size()) / kRate;
  p.run(0.1);
  check(p.level(before, before + 0.1) < -190, "a cut stops everything");
  Piano tap;
  tap.on(60); tap.off(60); tap.run(1);
  check(tap.level(0.7, 0.9) < tap.level(0, 0.1) - 30, "a key that goes down and up at once does not stick");
}

WAX_TEST("piano3", testMachine) {
  const wax::Json machine = wax::app::machineJson("piano3", {});
  const wax::NodeType& type = *wax::builtinNodes().find("piano3");
  bool known = machine.contains("graph");
  if (known) for (const char* list : {"exposed", "commands"}) for (const wax::Json& entry : machine[list]) known &= type.paramIndex(entry["param"].get<std::string>()) >= 0;
  check(known, "the machine's columns and commands are parameters of the node");
  check(wax::app::unitOf("piano3", "knocktime") == "s" && wax::app::unitOf("piano3", "knock") == "dB", "the knock's units");
}
