// Tests: things inside single nodes that a rendered song would not catch on its own.
#include "tests/support.h"

#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "app/machines.h"
#include "app/native_additions.h"
#include "core/node_registry.h"
#include "nodes/pianosim_core.h"
#include "nodes/rooms.h"

using tests::check;

// The built-in rooms ring for the time they are named for, are stereo with two different ears, and are the same every time.
WAX_TEST("nodes", testRoomResponses) {
  const double expected[wax::kRoomCount] = {0.45, 1.1, 2.0, 4.6, 0.6};   // seconds, as in rooms.cpp
  for (int room = 1; room <= wax::kRoomCount; room++) {
    const auto response = wax::makeRoom(room, 44100);
    check(response && !response->data.empty() && response->data.size() == response->right.size(), wax::roomName(room) + ": a stereo response");
    if (!response) continue;
    const std::size_t n = response->data.size();
    std::vector<double> remaining(n);   // Schroeder's backward integral of the energy
    double total = 0;
    for (std::size_t i = n; i-- > 0;) {
      total += static_cast<double>(response->data[i]) * response->data[i] + static_cast<double>(response->right[i]) * response->right[i];
      remaining[i] = total;
    }
    const auto timeAt = [&](double db) {
      for (std::size_t i = 0; i < n; i++) if (10 * std::log10(remaining[i] / remaining[0]) < db) return static_cast<double>(i) / 44100;
      return 0.0;
    };
    const double rt60 = (timeAt(-25) - timeAt(-5)) * 3;   // from the slope between -5 and -25 dB
    check(std::fabs(rt60 - expected[room - 1]) < 0.12 * expected[room - 1] + 0.03, wax::roomName(room) + ": rings for about its reverberation time");
    check(response->data != response->right, wax::roomName(room) + ": the two ears hear different paths");
    check(wax::makeRoom(room, 44100)->data == response->data, wax::roomName(room) + ": the same every time");
  }
  check(!wax::makeRoom(0, 44100) && !wax::makeRoom(wax::kRoomCount + 1, 44100) && wax::roomName(0).empty(), "numbers outside the rooms give nothing");
}

namespace {

struct Energy { double left = 0, right = 0; };

// What a convolver at full mix makes of a burst of noise: left and right say which inputs it goes to (both: the same noise, a centred sound).
Energy convolved(const std::map<std::string, float>& settings, const std::vector<std::shared_ptr<wax::SampleMessage>>& samples, bool left, bool right, std::vector<float>* outLeft = nullptr) {
  const wax::NodeType* type = wax::builtinNodes().find("convolver");
  wax::NodeContext context;
  context.sampleRate = 48000;
  context.connected = {true};
  const std::unique_ptr<wax::Node> node = type->create(context);
  std::vector<float> params;
  std::vector<int> slots;
  for (const auto& spec : type->params) {
    const auto set = settings.find(spec.name);
    params.push_back(set != settings.end() ? set->second : spec.name == "mix" ? 1.0f : static_cast<float>(spec.def));
    slots.push_back(static_cast<int>(slots.size()));
  }
  for (const auto& sample : samples) node->sample(sample);
  constexpr int kBlock = 128, kSettle = 1200, kBlocks = kSettle + 400;   // time enough to build the response, then the burst and its reverb
  std::vector<float> in[2] = {std::vector<float>(kBlock), std::vector<float>(kBlock)}, out[2] = {std::vector<float>(kBlock), std::vector<float>(kBlock)};
  std::uint32_t dice = 1;
  Energy energy;
  for (int b = 0; b < kBlocks; b++) {
    for (int i = 0; i < kBlock; i++) {
      dice = dice * 1664525u + 1013904223u;
      const float noise = b >= kSettle && b < kSettle + 40 ? static_cast<float>(static_cast<double>(dice) / 4294967296.0 - 0.5) : 0.0f;
      in[0][static_cast<std::size_t>(i)] = left ? noise : 0; in[1][static_cast<std::size_t>(i)] = right ? noise : 0;
    }
    const float* inputs[2] = {in[0].data(), in[1].data()};
    float* outputs[2] = {out[0].data(), out[1].data()};
    node->process(inputs, outputs, kBlock, params.data(), slots.data());
    if (b < kSettle) continue;
    for (int i = 0; i < kBlock; i++) {
      const double l = out[0][static_cast<std::size_t>(i)], r = out[1][static_cast<std::size_t>(i)];
      energy.left += l * l; energy.right += r * r;
      if (outLeft) outLeft->push_back(static_cast<float>(l));
    }
  }
  return energy;
}

double decibels(double a, double b) { return 10 * std::log10(a / b); }

}  // namespace

// True stereo: each input is heard by both ears, as loud in all as without it; a sample can bring its own second source.
WAX_TEST("nodes", testTrueStereo) {
  for (const float room : {3.0f, 5.0f}) {
    const std::string name = wax::roomName(static_cast<int>(room)) + ": ";
    const Energy plain = convolved({{"room", room}}, {}, true, false), wide = convolved({{"room", room}, {"truestereo", 1.0f}}, {}, true, false);
    check(plain.left > 0 && plain.right < 1e-9 * plain.left, name + "off, a sound on the left stays on the left");
    check(wide.right > 0.2 * wide.left && wide.left > 0.2 * wide.right, name + "on, both ears hear it");
    check(std::fabs(decibels(wide.left + wide.right, plain.left)) < 2, name + "and it is about as loud");
    const Energy centred = convolved({{"room", room}}, {}, true, true), centredWide = convolved({{"room", room}, {"truestereo", 1.0f}}, {}, true, true);
    check(std::fabs(decibels(centredWide.left + centredWide.right, centred.left + centred.right)) < 2.5, name + "a centred sound keeps its level");
  }
  // samples as responses: a click per ear, at its own time and height
  const auto clicks = [](int slot, float leftHeight, float rightHeight) {
    auto sample = std::make_shared<wax::SampleMessage>();
    sample->slot = slot; sample->rate = 48000;
    sample->data.assign(6000, 0.0f); sample->right.assign(6000, 0.0f);
    sample->data[1000] = leftHeight; sample->right[3000] = rightHeight;
    return sample;
  };
  const auto nearLeft = clicks(0, 1, 0.5f), other = clicks(1, 0.25f, 1);
  const Energy mirrored = convolved({{"truestereo", 1.0f}}, {nearLeft, other}, false, true);
  check(std::fabs(decibels(mirrored.right, mirrored.left) - 6) < 1.5, "one sample: the right source is the left one's mirror image");
  const Energy paired = convolved({{"truestereo", 2.0f}}, {nearLeft, other}, false, true);
  check(std::fabs(decibels(paired.right, paired.left) - 12) < 0.2, "a pair: the right source is the next sample");
  std::vector<float> alone, on;
  convolved({{"truestereo", 2.0f}}, {nearLeft}, true, true, &alone);
  convolved({{"truestereo", 1.0f}}, {nearLeft}, true, true, &on);
  check(alone == on, "a pair without its second sample is as one sample");
  auto mono = clicks(0, 1, 0);
  mono->right.clear();
  std::vector<float> monoOff, monoOn;
  convolved({}, {mono}, true, false, &monoOff);
  convolved({{"truestereo", 1.0f}}, {mono}, true, false, &monoOn);
  check(monoOff == monoOn, "a mono sample stays as it is");
}

// A new piano comes with its room after the voices; what native adds does not touch machines that have no addition.
WAX_TEST("nodes", testNativeMachineAdditions) {
  const wax::Json piano = wax::app::machineJson("piano", {});
  bool hasRoom = false, voicesToRoom = false, roomToOut = false, voicesToOut = false;
  for (const wax::Json& node : piano["graph"]["nodes"]) hasRoom |= node["id"] == "room" && node["type"] == "convolver" && node["params"]["room"] == 3;
  for (const wax::Json& wire : piano["graph"]["connections"]) {
    voicesToRoom |= wire[0] == "poly.out" && wire[1] == "room.in";
    roomToOut |= wire[0] == "room.out" && wire[1] == "out.in";
    voicesToOut |= wire[0] == "poly.out" && wire[1] == "out.in";
  }
  check(hasRoom && voicesToRoom && roomToOut && !voicesToOut, "a new piano has a hall after its voices");
  check(piano["graph"]["nodes"].back()["id"] == "out", "the out node stays last");
  const wax::Json kick = wax::app::machineJson("kick", {});
  bool kickHasRoom = false;
  for (const wax::Json& node : kick["graph"]["nodes"]) kickHasRoom |= node["id"] == "room";
  check(!kickHasRoom, "other machines are as the web app has them");
  check(!wax::app::nativeParamHint("convolver", "room").empty() && wax::app::nativeParamHint("convolver", "mix").empty(), "native hints exist only for what the web app lacks");
}

// PianoSim: notes sound, in tune with their stretched partials; a harder blow is louder and brighter; a released key is stilled
// (but not the top keys, which have no dampers); the shared soundboard keeps the level; and the machines are offered.
WAX_TEST("nodes", testPianoSim) {
  namespace ps = wax::pianosim;
  const double fs = 48000;
  const auto play = [&](int note, double vel, double seconds, double offAt = -1, double longAmount = 0.35) {
    ps::PianoVoice voice(fs);
    ps::VoiceSettings s;
    voice.strike(note, vel, 0, s);
    std::vector<double> y(static_cast<std::size_t>(seconds * fs));
    for (std::size_t i = 0; i < y.size(); i++) {
      if (offAt >= 0 && i == static_cast<std::size_t>(offAt * fs)) voice.release(s);
      y[i] = voice.step(longAmount);
    }
    return y;
  };
  const auto rms = [&](const std::vector<double>& y, double t0, double t1) {
    double e = 0; int n = 0;
    for (std::size_t i = static_cast<std::size_t>(t0 * fs); i < static_cast<std::size_t>(t1 * fs) && i < y.size(); i++, n++) e += y[i] * y[i];
    return std::sqrt(e / std::max(1, n));
  };
  // the strongest frequency within 3% of f (a Hann-windowed DFT scan)
  const auto partialNear = [&](const std::vector<double>& y, double f) {
    const std::size_t i0 = static_cast<std::size_t>(0.2 * fs), n = static_cast<std::size_t>(1.5 * fs);
    double best = 0, at = f;
    for (double g = f * 0.97; g < f * 1.03; g += f * 0.0005) {
      double re = 0, im = 0;
      for (std::size_t i = 0; i < n; i += 2) {
        const double w = 0.5 - 0.5 * std::cos(2 * wax::kPi * i / n), ph = 2 * wax::kPi * g * i / fs;
        re += w * y[i0 + i] * std::cos(ph); im -= w * y[i0 + i] * std::sin(ph);
      }
      if (re * re + im * im > best) { best = re * re + im * im; at = g; }
    }
    return at;
  };
  for (const int note : {33, 60, 96}) check(rms(play(note, 0.6, 0.5), 0.05, 0.5) > 0, "key " + std::to_string(note) + " sounds");
  const std::vector<double> c4 = play(60, 0.7, 2.0, -1, 0);
  const double f0 = 261.6256, B = ps::keyModel(60, 0.5, 0.5, 12).inharmonicity;
  check(std::fabs(1200 * std::log2(partialNear(c4, f0) / f0)) < 2, "middle C is in tune");
  const double k4 = 4 * f0 * std::sqrt(1 + B * 16);
  check(std::fabs(1200 * std::log2(partialNear(c4, 4 * f0) / k4)) < 3, "its fourth partial runs sharp as the string's stiffness says");
  const std::vector<double> soft = play(60, 0.2, 0.5), hard = play(60, 1.0, 0.5);
  check(rms(hard, 0, 0.5) > 8 * rms(soft, 0, 0.5), "a hard blow is much louder than a soft one");
  const auto brightness = [&](const std::vector<double>& y) {   // the share of the first 100 ms above 2 kHz (a one-pole split)
    double low = 0, eLow = 0, eHigh = 0; const double a = std::exp(-2 * wax::kPi * 2000 / fs);
    for (std::size_t i = 0; i < static_cast<std::size_t>(0.1 * fs); i++) { low = (1 - a) * y[i] + a * low; eLow += low * low; eHigh += (y[i] - low) * (y[i] - low); }
    return eHigh / (eLow + eHigh);
  };
  check(brightness(hard) > 1.5 * brightness(soft), "and brighter: the felt's nonlinearity, with no filter mapped to velocity");
  const std::vector<double> released = play(60, 0.7, 1.2, 0.4), top = play(100, 0.7, 1.2, 0.4);
  check(rms(released, 0.9, 1.1) < 0.01 * rms(released, 0.2, 0.4), "a released key is stilled by its damper");
  check(rms(top, 0.9, 1.1) > 0.05 * rms(top, 0.2, 0.4), "the top keys have no dampers and ring on");
  const std::vector<double> bassPlain = play(33, 1.0, 1.0, -1, 0), bassLong = play(33, 1.0, 1.0, -1, 1);
  check(rms(bassLong, 0, 1) > rms(bassPlain, 0, 1) * 1.05, "the longitudinal part adds to a hard bass note");

  ps::Soundboard board(fs);
  board.design(80, 0.5, 7);
  double inE = 0, outE = 0;
  std::uint32_t seed = 1;
  for (int i = 0; i < 96000; i++) {
    seed = seed * 1664525u + 1013904223u;
    const double x = static_cast<double>(seed >> 8) / 16777216.0 - 0.5, y = board.step(x);
    if (i > 24000) { inE += x * x; outE += y * y; }
  }
  check(outE > 0.5 * inE && outE < 2 * inE, "the shared soundboard colours the sound but keeps its level (within 3 dB on noise)");

  {   // the piano is centred (no DC offset riding on loud notes) and its gain's top end is sane
    const wax::NodeType* piano = wax::builtinNodes().find("pianosim");
    wax::NodeContext context;
    context.sampleRate = 48000;
    context.connected = {false};
    auto node = piano->create(context);
    std::vector<float> params;
    for (const wax::ParamSpec& p : piano->params) params.push_back(static_cast<float>(p.name == "gain" ? p.max : p.def));
    std::vector<int> slots(params.size());
    for (std::size_t i = 0; i < slots.size(); i++) slots[i] = static_cast<int>(i);
    std::vector<float> pitch(128, 0.0f), left(128), right(128);
    const float* inputs[] = {pitch.data()};
    float* outputs[] = {left.data(), right.data()};
    wax::NoteEvent on;
    on.type = wax::NoteType::On;
    on.note = 48;
    on.vel = 1;
    node->note(on);
    double sum = 0, peak = 0;
    int count = 0;
    for (int block = 0; block < 375; block++) {   // a second
      node->process(inputs, outputs, 128, params.data(), slots.data());
      for (int i = 0; i < 128; i++) { if (block > 37) { sum += left[static_cast<std::size_t>(i)]; count++; } peak = std::max(peak, std::abs(static_cast<double>(left[static_cast<std::size_t>(i)]))); }
    }
    check(std::abs(sum / count) < 0.002 * std::max(peak, 1e-9) * 50, "the piano is centred: no DC under the note (mean " + std::to_string(sum / count) + ", peak " + std::to_string(peak) + ")");
    check(peak > 0.02 && peak < 0.5, "one loud note at full gain stays well under full scale (peak " + std::to_string(peak) + ")");
  }

  for (const char* kind : {"pianosim", "pianosimboard"}) {
    const wax::Json machine = wax::app::machineJson(kind, {});
    bool known = machine.contains("graph");
    if (known) for (const wax::Json& node : machine["graph"]["nodes"]) known &= wax::builtinNodes().find(node["type"].get<std::string>()) != nullptr;
    check(known, std::string(kind) + ": a machine of nodes this engine has");
  }
}
