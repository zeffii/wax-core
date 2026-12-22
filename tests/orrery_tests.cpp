// Tests: the orrery (nodes/orrery.cpp), a native-only node, so there is no web render to compare with. They check what it promises:
// the phase resets, no clicks, nothing lost in mono, nothing folded down from above the range, the same render every time.
#include "tests/support.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "app/machines.h"
#include "app/units.h"
#include "core/node_registry.h"
#include "nodes/orrery_matrix.h"
#include "nodes/shared_dsp.h"

using tests::check;

namespace {

constexpr double kRate = 48000;
constexpr int kBlock = 120;
using Sound = std::vector<double>;

double rms(const Sound& x, double from, double to) {
  double sum = 0;
  const std::size_t a = static_cast<std::size_t>(from * kRate), b = std::min(x.size(), static_cast<std::size_t>(to * kRate));
  for (std::size_t i = a; i < b; i++) sum += x[i] * x[i];
  return std::sqrt(sum / static_cast<double>(b - a));
}

// rms of the difference of two stretches, over the rms of the first
double difference(const Sound& a, double fromA, const Sound& b, double fromB, double seconds) {
  double off = 0, all = 0;
  for (std::size_t i = 0; i < static_cast<std::size_t>(seconds * kRate); i++) {
    const double x = a[static_cast<std::size_t>(std::lround(fromA * kRate)) + i], y = b[static_cast<std::size_t>(std::lround(fromB * kRate)) + i];
    off += (x - y) * (x - y);
    all += x * x;
  }
  return std::sqrt(off / all);
}

// The largest third difference in a stretch: a step or a corner in the wave stands out in it.
double roughest(const Sound& x, double from, double to) {
  double worst = 0;
  for (std::size_t i = static_cast<std::size_t>(from * kRate) + 3; i < static_cast<std::size_t>(to * kRate); i++)
    worst = std::max(worst, std::abs(x[i] - 3 * x[i - 1] + 3 * x[i - 2] - x[i - 3]));
  return worst;
}

// One voice of the node with a clock of its own.
struct Player {
  const wax::NodeType& type = *wax::builtinNodes().find("orrery");
  wax::Clock clock;
  std::vector<float> params;
  std::vector<int> slots;
  std::unique_ptr<wax::Node> node;
  Sound left, right;

  std::array<float, 4> ins{};   // held on the inputs in1 to in4

  explicit Player(const std::map<std::string, double>& settings = {}, const wax::Json& matrix = nullptr) {
    for (const wax::ParamSpec& p : type.params) { slots.push_back(static_cast<int>(slots.size())); params.push_back(static_cast<float>(p.def)); }
    for (const auto& [name, value] : settings) params[index(name)] = static_cast<float>(value);
    clock.tickSamples = 6000;
    wax::NodeContext context;
    context.sampleRate = kRate;
    context.connected = {false};
    context.clock = &clock;
    const wax::Json data = {{"matrix", matrix}};
    if (!matrix.is_null()) context.data = &data;
    node = type.create(context);
  }

  std::size_t index(const std::string& name) const {
    const int at = type.paramIndex(name);
    check(at >= 0, "the orrery has a parameter " + name);
    return static_cast<std::size_t>(std::max(0, at));
  }
  void write(const std::string& name, double value) {   // as a pattern does
    params[index(name)] = static_cast<float>(value);
    clock.stamps[index(name)]++;
    clock.writtenAt[index(name)] = clock.frame;
  }
  void on(int note, double velocity = 1) { wax::NoteEvent e; e.note = note; e.vel = velocity; node->note(e); }
  void off() { wax::NoteEvent e; e.type = wax::NoteType::Off; node->note(e); }
  void run(double seconds, bool skipped = false) {   // skipped: time passes but the voice is not run, as the engine does with a silent one
    const std::vector<float> none(kBlock, 0.0f);
    std::vector<float> l(kBlock), r(kBlock);
    std::array<std::vector<float>, 4> held;
    for (std::size_t i = 0; i < 4; i++) held[i].assign(kBlock, ins[i]);
    const float* in[] = {none.data(), held[0].data(), held[1].data(), held[2].data(), held[3].data()};
    float* out[] = {l.data(), r.data()};
    for (int block = 0; block < static_cast<int>(std::lround(seconds * kRate / kBlock)); block++) {
      std::fill(l.begin(), l.end(), 0.0f);
      std::fill(r.begin(), r.end(), 0.0f);
      if (!skipped) node->process(in, out, kBlock, params.data(), slots.data());
      left.insert(left.end(), l.begin(), l.end());
      right.insert(right.end(), r.begin(), r.end());
      clock.frame += kBlock;
      if (clock.playing) clock.songPos += kBlock / clock.tickSamples;
    }
  }
};

const std::map<std::string, double> kMoving = {{"rate1", 0.83}, {"amt1", 1}, {"rate2", -0.31}, {"amt2", 0.6}, {"atime", 300}};

std::map<std::string, double> with(std::map<std::string, double> settings, const std::map<std::string, double>& more) {
  for (const auto& [name, value] : more) settings[name] = value;
  return settings;
}

}  // namespace

WAX_TEST("orrery", testNoteReset) {
  const auto twoNotes = [](double reset) {
    Player p(with(kMoving, {{"reset1", reset}, {"reset2", reset}}));
    p.on(50); p.run(0.4); p.off(); p.run(0.6); p.on(50); p.run(0.4);
    return p.left;
  };
  const Sound note = twoNotes(1), free = twoNotes(0);
  check(difference(note, 0, note, 1.0, 0.4) < 1e-6, "reset note: a note from silence is the same every time");
  check(difference(free, 0, free, 1.0, 0.4) > 0.3, "reset free: the orbiters have moved on, so the next note differs");
}

WAX_TEST("orrery", testPhaseWrites) {
  const auto written = [](double value, const std::string& param, bool again) {
    Player p(with(kMoving, {{"amt2", 0}, {"strike", 0}, {"ring", 0.05}, {"atime", 100}}));
    p.on(50); p.run(1.0);
    p.write(param, value); p.run(1.7);
    if (again) p.write(param, value);
    p.run(1.0);
    return p;
  };
  Player untouched(with(kMoving, {{"amt2", 0}, {"strike", 0}, {"ring", 0.05}, {"atime", 100}}));
  untouched.on(50); untouched.run(3.7);
  const Player once = written(0.4, "phase1", false), twice = written(0.4, "phase1", true), all = written(0.4, "phaseall", false);
  check(difference(untouched.left, 1.1, once.left, 1.1, 0.5) > 0.2, "a write to phase moves the orbiter");
  check(difference(once.left, 2.8, twice.left, 2.8, 0.5) > 0.2, "writing the same value again moves it again");
  check(difference(once.left, 1.0, all.left, 1.0, 1.0) < 1e-6, "phaseall does the same from one column (start is 0 here)");
  check(roughest(once.left, 0.99, 1.1) < 1.3 * roughest(untouched.left, 0.5, 3.5), "a reset in a held note makes no click");
}

// The engine does not run a silent voice; the orbiters must not notice.
WAX_TEST("orrery", testOrbitersKeepTime) {
  const auto settings = with(kMoving, {{"amt2", 0}, {"rate1", 0.9}});
  const auto afterGap = [&](bool skipped, bool writeInGap) {
    Player p(settings);
    p.on(50); p.run(0.1); p.off(); p.run(0.9);
    if (writeInGap) p.write("phase1", 0.2);
    p.run(0.77, skipped);
    p.on(50); p.run(0.3);
    return p.left;
  };
  check(difference(afterGap(false, false), 1.77, afterGap(true, false), 1.77, 0.3) < 1e-4, "a free orbiter goes on round while its voice is not run");
  check(difference(afterGap(false, true), 1.77, afterGap(true, true), 1.77, 0.3) < 1e-4, "a phase written meanwhile counts from when it was written");
  check(difference(afterGap(true, false), 1.77, afterGap(true, true), 1.77, 0.3) > 0.1, "... and is heard");

  Player fromStart(with(settings, {{"reset1", 1}})), late(with(settings, {{"reset1", 1}})), same(with(settings, {{"reset1", 1}}));
  fromStart.on(50); fromStart.run(0.3);
  late.write("phase1", 0.5); late.run(0.5, true); late.on(50); late.run(0.3);
  same.write("phase1", 0.5); same.on(50); same.run(0.3);
  check(difference(fromStart.left, 0, late.left, 0.5, 0.3) < 1e-6, "reset note: an old write does not override the start");
  check(difference(fromStart.left, 0, same.left, 0, 0.3) > 0.1, "reset note: a write on the note's own row does");
}

WAX_TEST("orrery", testSongReset) {
  const auto barAt = [](double wait, double songPos) {
    Player p(with(kMoving, {{"reset1", 2}, {"reset2", 2}}));
    p.run(wait);
    p.clock.playing = true;
    p.clock.songPos = songPos;
    if (songPos < 32) p.run((32 - songPos) * p.clock.tickSamples / kRate);
    p.on(45); p.run(1.0);
    return Sound(p.left.end() - static_cast<std::ptrdiff_t>(kRate), p.left.end());
  };
  check(difference(barAt(0, 0), 0, barAt(0.35, 32), 0, 1.0) < 1e-4, "reset song: a bar sounds the same from wherever Play starts");
}

WAX_TEST("orrery", testRestart) {
  const auto overlapped = [](double restart) {
    Player p(with(kMoving, {{"reset1", 1}, {"reset2", 1}, {"restart", restart}, {"strike", 1}}));
    p.on(50); p.run(0.5); p.on(50); p.run(0.4);
    return p.left;
  };
  const Sound on = overlapped(1), off = overlapped(0);
  check(difference(on, 0.02, on, 0.52, 0.35) < 1e-3, "restart: a note over a sounding one begins the same");
  check(difference(off, 0.02, off, 0.52, 0.35) > 0.1, "without it the ring goes on from where it was");
  check(roughest(on, 0.499, 0.52) < 2 * roughest(on, 0.0, 0.49), "a restart crossfades, no click");
}

WAX_TEST("orrery", testSpace) {
  Player wide(kMoving), narrow(with(kMoving, {{"width", 0}}));
  for (Player* p : {&wide, &narrow}) { p->on(57); p->run(2); }
  double mono = 0, side = 0, mid = 0;
  for (std::size_t i = 0; i < wide.left.size(); i++) {
    mono = std::max(mono, std::abs(wide.left[i] + wide.right[i] - narrow.left[i] - narrow.right[i]));
    side += (wide.left[i] - wide.right[i]) * (wide.left[i] - wide.right[i]);
    mid += (wide.left[i] + wide.right[i]) * (wide.left[i] + wide.right[i]);
  }
  check(mono < 1e-5, "left plus right is the same at any width: mono loses nothing");
  check(side > 0.05 * mid, "and it is wide");
  check(narrow.left == narrow.right, "width 0 is mono");
}

WAX_TEST("orrery", testNothingFoldsBack) {   // a flat ring on a high note: whatever lies between the harmonics came from above the range
  Player p({{"tilt", 0}, {"amt1", 0}, {"amt2", 0}, {"strike", 0}, {"width", 0}, {"atime", 100}});
  p.on(100); p.run(1.5);
  const auto level = [&](double hz) {   // through a Blackman window, over the last second
    double re = 0, im = 0;
    const std::size_t n = static_cast<std::size_t>(kRate), from = p.left.size() - n;
    for (std::size_t i = 0; i < n; i++) {
      const double t = static_cast<double>(i) / static_cast<double>(n), w = 0.42 - 0.5 * std::cos(wax::kTwoPi * t) + 0.08 * std::cos(2 * wax::kTwoPi * t);
      re += w * p.left[from + i] * std::cos(wax::kTwoPi * hz * static_cast<double>(i) / kRate);
      im += w * p.left[from + i] * std::sin(wax::kTwoPi * hz * static_cast<double>(i) / kRate);
    }
    return std::sqrt(re * re + im * im);
  };
  const double f0 = 440 * std::exp2(31.0 / 12), tone = level(f0);
  double between = 0;
  for (double hz = 60; hz < 24000; hz += 61) if (std::abs(hz / f0 - std::round(hz / f0)) * f0 > 15) between = std::max(between, level(hz));
  check(between < tone * 1e-4, "nothing between the harmonics (80 dB down or better)");
}

namespace {

// How much a filter changes one partial of a held A2 (110 Hz), in dB, for the left or right ear.
double filterDb(const std::map<std::string, double>& filter, int partial, bool right = false, int note = 45) {
  const std::map<std::string, double> still = {{"tilt", 0}, {"amt1", 0}, {"amt2", 0}, {"strike", 0}, {"width", 0}, {"atime", 100}};
  Player plain(still), filtered(with(still, filter));
  const double hz = 440 * std::exp2((note - 69) / 12.0) * partial;
  const auto level = [&](const Sound& x) {
    double re = 0, im = 0;
    const std::size_t n = static_cast<std::size_t>(kRate / 2), from = x.size() - n;
    for (std::size_t i = 0; i < n; i++) {
      const double w = 0.5 - 0.5 * std::cos(wax::kTwoPi * static_cast<double>(i) / static_cast<double>(n)), at = wax::kTwoPi * hz * static_cast<double>(i) / kRate;
      re += w * x[from + i] * std::cos(at);
      im += w * x[from + i] * std::sin(at);
    }
    return std::sqrt(re * re + im * im);
  };
  for (Player* p : {&plain, &filtered}) { p->on(note); p->run(0.8); }
  return 20 * std::log10(level(right ? filtered.right : filtered.left) / level(plain.left));
}

bool near(double value, double wanted, double within) { return std::abs(value - wanted) <= within; }

}  // namespace

WAX_TEST("orrery", testFilterShapes) {
  check(near(filterDb({{"filter1", 1}, {"cut1", 440}, {"slope1", 24}}, 16), -48, 0.5), "low: 24 dB per octave is 48 dB down two octaves up");
  check(near(filterDb({{"filter1", 1}, {"cut1", 440}, {"slope1", 24}}, 4), -3, 0.2), "and 3 dB down at the cutoff");
  check(near(filterDb({{"filter1", 1}, {"cut1", 440}, {"slope1", 9}}, 16), -18, 1), "any slope between works too");
  check(near(filterDb({{"filter1", 2}, {"cut1", 880}, {"slope1", 12}}, 2), -24, 0.5), "high: the same the other way");
  check(near(filterDb({{"filter1", 1}, {"cut1", 440}, {"slope1", 24}, {"res1", 1}}, 4), 15, 0.3), "resonance: 18 dB on top of the 3 down");
  check(near(filterDb({{"filter1", 3}, {"cut1", 880}}, 8), 0, 0.2) && filterDb({{"filter1", 3}, {"cut1", 880}}, 1) < -60, "band: only what is about the cutoff");
  check(filterDb({{"filter1", 4}, {"cut1", 880}}, 8) < -60 && near(filterDb({{"filter1", 4}, {"cut1", 880}}, 1), 0, 0.1), "notch: all but the cutoff");
  check(near(filterDb({{"filter1", 5}, {"cut1", 220}, {"res1", 1}}, 6), 0, 0.2) && filterDb({{"filter1", 5}, {"cut1", 220}, {"res1", 1}}, 5) < -60, "comb: teeth at the multiples of the cutoff");
  const std::map<std::string, double> vowelI = {{"filter1", 6}, {"cut1", 1000}, {"vowel1", 2}, {"res1", 0.5}};
  check(filterDb(vowelI, 19) > filterDb(vowelI, 9) + 10, "vowel: an i is strong at 2.1 kHz and weak at 1 kHz");
  check(near(filterDb({{"filter1", 1}, {"cut1", 440}, {"slope1", 12}, {"filter2", 1}, {"cut2", 440}, {"slope2", 12}}, 16), -48, 1), "the second filter comes on top of the first");
  check(near(filterDb({{"filter1", 1}, {"cut1", 440}, {"track1", 1}}, 4, false, 57) , filterDb({{"filter1", 1}, {"cut1", 440}, {"track1", 1}}, 4), 0.1), "track: the same colour an octave up");
}

WAX_TEST("orrery", testFilterSplit) {
  const std::map<std::string, double> split = {{"filter1", 1}, {"cut1", 440}, {"slope1", 24}, {"split1", 2}};
  check(near(filterDb(split, 16, false), -72, 0.5) && near(filterDb(split, 16, true), -24, 0.5), "split: two octaves between the ears");
}

WAX_TEST("orrery", testFilterMoves) {
  const auto settings = with(kMoving, {{"filter1", 1}, {"cut1", 6000}});
  Player p(settings);
  p.on(45); p.run(1);
  const double before = roughest(p.left, 0.5, 1);
  p.write("cut1", 300); p.run(0.5);
  check(roughest(p.left, 0.999, 1.01) < 1.2 * before, "a cutoff that jumps in a held note makes no click");
  check(roughest(p.left, 1.1, 1.5) < 0.2 * before, "and is heard");
}

namespace {

const std::map<std::string, double> kStill = {{"tilt", 6}, {"amt1", 0}, {"amt2", 0}, {"strike", 0}, {"width", 0}, {"atime", 100}, {"vel", 0}};

wax::Json route(const std::string& from, const std::string& to, const std::string& by = "") {
  wax::Json row = {{"from", from}, {"to", to}};
  if (!by.empty()) row["by"] = by;
  return row;
}

Sound held(const std::map<std::string, double>& settings, const wax::Json& matrix = nullptr, double velocity = 1, int note = 45, float in1 = 0) {
  Player p(settings, matrix);
  p.ins[0] = in1;
  p.on(note, velocity);
  p.run(0.8);
  return p.left;
}

}  // namespace

WAX_TEST("orrery", testStaysBounded) {   // any setting at all, changed in mid note
  std::uint32_t seed = 7;
  const auto dice = [&] { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0; };
  bool finite = true;
  double loudest = 0;
  for (int patch = 0; patch < 60; patch++) {
    Player p({}, wax::Json::array({route("pickup1", "rate1"), route("pickup2", "speed"), route("orbit3", "cut1", "in1"), route("envelope", "stretch"), route("orbit4", "mod1"), route("random", "ring"), route("pickup1", "tune")}));
    const auto shuffle = [&] { for (std::size_t i = 0; i < p.params.size(); i++) { const wax::ParamSpec& s = p.type.params[i]; const double v = s.min + dice() * (s.max - s.min); p.params[i] = static_cast<float>(s.isInt ? std::round(v) : v); } };
    shuffle(); p.on(24 + static_cast<int>(dice() * 90)); p.run(0.2);
    shuffle(); p.run(0.1); p.on(24 + static_cast<int>(dice() * 90)); p.run(0.2);
    for (const Sound* side : {&p.left, &p.right}) for (const double x : *side) { finite &= std::isfinite(x); loudest = std::max(loudest, std::abs(x)); }
  }
  check(finite, "no setting makes it blow up");
  check(loudest < 4, "nor run away in level (loudest " + std::to_string(loudest) + ")");
}

WAX_TEST("orrery", testMatrixReach) {   // a route lands exactly where the slider would have to be
  const auto low = with(kStill, {{"filter1", 1}, {"cut1", 500}, {"mod1", 0.2}});
  const double octaves = std::log2(1000.0) * 0.2;
  const Sound slider = held(with(low, {{"cut1", 500 * std::exp2(octaves)}, {"mod1", 0}}));
  check(difference(slider, 0.01, held(low, wax::Json::array({route("always", "cut1")})), 0.01, 0.7) < 1e-3, "a cutoff is moved in octaves");
  const Sound tilted = held(with(kStill, {{"tilt", 6 + 0.25 * 24}}));
  check(difference(tilted, 0.01, held(with(kStill, {{"mod1", 0.25}}), wax::Json::array({route("always", "tilt")})), 0.01, 0.7) < 1e-3, "a tilt in plain steps");
  check(difference(slider, 0.01, held(with(low, {{"mod1", 0.4}}), wax::Json::array({route("velocity", "cut1")}), 0.5), 0.01, 0.7) < 1e-3, "velocity 1/2 at twice the amount does the same");
  check(difference(slider, 0.01, held(with(low, {{"mod1", 0.8}}), wax::Json::array({route("velocity", "cut1", "velocity")}), 0.5), 0.01, 0.7) < 1e-3, "a second source scales the first");
  check(difference(slider, 0.01, held(low, wax::Json::array({route("in1", "cut1")}), 1, 45, 1.0f), 0.01, 0.7) < 1e-3, "a wire into in1 is a source");
  check(difference(slider, 0.01, held(with(low, {{"mod1", 0}, {"mod2", 0.1}}), wax::Json::array({route("always", "cut1"), route("always", "mod1")})), 0.01, 0.7) < 1e-3, "a route can move another route's amount");
}

WAX_TEST("orrery", testMatrixSwitches) {
  const Sound plain = held(with(kStill, {{"mod1", 0.5}}));
  wax::Json off = route("always", "tilt");
  off["on"] = false;
  check(held(with(kStill, {{"mod1", 0.5}}), wax::Json::array({off})) == plain, "a route that is switched off does nothing");
  check(held(with(kStill, {{"mod1", 0.5}}), wax::Json::array({route("always", "nosuch"), route("nosuch", "tilt"), 7})) == plain, "nor does one with a name this Wax does not know");
  check(held(with(kStill, {{"mod1", 0.5}}), wax::Json::array({route("always", "phase1"), route("always", "filter1")})) == plain, "and the switches and phase writes are no targets");
  wax::orrery::Routes routes;
  routes[2] = {false, wax::orrery::kPickup1, wax::orrery::kVelocity, "speed"};
  routes[5].to = "mod3";
  check(wax::orrery::readRoutes({{"matrix", wax::orrery::writeRoutes(routes)}}) == routes, "routes are written and read back the same");
}

WAX_TEST("orrery", testMatrixSources) {
  const auto moving = with(kMoving, {{"reset1", 1}, {"reset2", 1}, {"filter1", 1}, {"cut1", 700}, {"mod1", 0.3}, {"mod2", 0.2}, {"vel", 0}});
  const wax::Json feedback = wax::Json::array({route("pickup1", "rate1"), route("pickup2", "cut1"), route("envelope", "cut1"), route("orbit2", "tilt")});
  const Sound once = held(moving, feedback);
  check(once == held(moving, feedback), "the ring steering itself is the same in every render");
  check(difference(once, 0.1, held(moving), 0.1, 0.6) > 0.1, "and is heard");
  Player p(with(moving, {{"mod1", 0.5}}), feedback);   // from silence, twice
  p.on(50); p.run(0.4); p.off(); p.run(0.8); p.on(50); p.run(0.4);
  check(difference(p.left, 0, p.left, 1.2, 0.4) < 1e-6, "reset note: a modulated note from silence is the same every time");
  Player dice(with(kStill, {{"mod1", 1}}), wax::Json::array({route("random", "tilt")}));
  dice.on(50); dice.run(0.4); dice.off(); dice.run(0.8); dice.on(50); dice.run(0.4);
  check(difference(dice.left, 0, dice.left, 1.2, 0.4) > 0.05, "random is another value for every note");
}

WAX_TEST("orrery", testNoteEnds) {
  Player p({{"atime", 400}});
  p.on(48); p.run(0.5);
  check(p.node->busy() && rms(p.left, 0.3, 0.5) > 0.01, "it sounds while the note is held");
  p.off(); p.run(0.6);
  check(!p.node->busy() && rms(p.left, 1.0, 1.1) == 0, "and ends in true silence after the release");
}

WAX_TEST("orrery", testMachine) {
  const wax::Json machine = wax::app::machineJson("orrery", {});
  const wax::NodeType& type = *wax::builtinNodes().find("orrery");
  bool known = machine.contains("graph");
  if (known) for (const char* list : {"exposed", "commands"}) for (const wax::Json& entry : machine[list]) known &= type.paramIndex(entry["param"].get<std::string>()) >= 0;
  check(known, "the machine's columns and commands are parameters of the node");
  check(wax::app::displayValue("orrery", {"reset2", 0, 2, 0, true}, 2) == "song", "the resets have names");
  check(wax::app::displayValue("orrery", {"filter1", 0, 6, 0, true}, 6) == "vowel", "and the filters");
  check(wax::app::unitOf("orrery", "rate3") == "Hz" && wax::app::unitOf("orrery", "ring") == "s", "and the parameters units");
}
