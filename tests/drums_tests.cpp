// Tests: drums (hits cut out of a loop, named, each sound once, and written into a folder per kind). The drums are made here.
#include "tests/support.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "drums/drum_extract.h"
#include "drums/drum_features.h"
#include "io/wav.h"

using tests::check;
using namespace wax;
using namespace wax::drums;
namespace fs = std::filesystem;

namespace {

constexpr int kRate = 44100;
constexpr double kPi = 3.14159265358979;

std::vector<float> kick() {
  std::vector<float> x(static_cast<std::size_t>(kRate * 0.3));
  double phase = 0;
  for (std::size_t i = 0; i < x.size(); i++) {
    const double t = static_cast<double>(i) / kRate;
    phase += 2 * kPi * (48 + 190 * std::exp(-t / 0.02)) / kRate;
    x[i] = static_cast<float>(0.9 * std::sin(phase) * std::exp(-t / 0.09));
  }
  return x;
}

std::vector<float> hat(unsigned seed, double decay = 0.02) {   // noise with the lows taken out twice
  std::mt19937 noise(seed);
  std::vector<float> x(static_cast<std::size_t>(kRate * 0.12));
  double before = 0, before2 = 0;
  for (std::size_t i = 0; i < x.size(); i++) {
    const double n = noise() / 4294967296.0 * 2 - 1, d = n - before, dd = d - before2;
    before = n; before2 = d;
    x[i] = static_cast<float>(0.12 * dd * std::exp(-static_cast<double>(i) / kRate / decay));
  }
  return x;
}

void put(std::vector<float>& loop, const std::vector<float>& sound, double seconds, double gain) {
  const std::size_t at = static_cast<std::size_t>(seconds * kRate);
  for (std::size_t i = 0; i < sound.size() && at + i < loop.size(); i++) loop[at + i] += static_cast<float>(sound[i] * gain);
}

// kick . hat . kick . hat ., the kick on the very first sample
StereoAudio loop() {
  std::vector<float> x(static_cast<std::size_t>(kRate * 2.0), 0.0f);
  const std::vector<float> k = kick(), h = hat(7);
  for (int beat = 0; beat < 4; beat++) { put(x, k, beat * 0.5, beat % 2 ? 0.8 : 1); put(x, h, beat * 0.5 + 0.25, beat % 2 ? 1 : 0.7); }
  return {kRate, x, x};
}

}  // namespace

WAX_TEST("drums", testDrums) {
  const StereoAudio beat = loop();
  const std::vector<Hit> hits = cutHits(beat);
  check(hits.size() == 8, "drums: eight hits, the first on the first sample (" + std::to_string(hits.size()) + ")");
  bool placed = hits.size() == 8;
  for (std::size_t i = 0; placed && i < hits.size(); i++) placed = std::abs(hits[i].from - static_cast<int>(i) * kRate / 4) < kRate / 200;
  check(placed, "drums: each starts within 5 ms of where it was put");

  int found = 0;
  const std::vector<Sound> sounds = soundsOf(beat, "beat", &found);
  check(found == 8 && sounds.size() == 2, "drums: two sounds, whatever their loudness (" + std::to_string(sounds.size()) + ")");
  if (sounds.size() == 2) check(sounds[0].named.kind == Kind::Kick && sounds[1].named.kind == Kind::Hat, "drums: a kick and a hat");

  // the same measurements at another level and rate
  const std::vector<float> k = kick();
  std::vector<float> quiet = k;
  for (float& v : quiet) v *= 0.1f;
  const std::vector<float> a = measureHit(k, kRate), b = measureHit(quiet, kRate);
  double apart = 0;
  for (std::size_t i = 0; i < a.size(); i++) apart = std::max(apart, std::abs(static_cast<double>(a[i]) - b[i]));
  check(static_cast<int>(a.size()) == kFeatures && apart < 0.02, "drums: a hit measures the same at any level");
  check(cutHits({kRate, std::vector<float>(5000, 0.0f), std::vector<float>(5000, 0.0f)}).empty() && cutHits({kRate, {}, {}}).empty(), "drums: silence and nothing give no hits");

  Kind kind = Kind::Perc;
  check(kindFromName("Open_Hat-2", kind) && kind == Kind::Hat && kindFromName("BD0010", kind) && kind == Kind::Kick && !kindFromName("that ridens 4", kind), "drums: a kind from a file's own name");

  // a folder of loops, with one inside another folder, a one-shot, a file that is no WAV, and the store inside it all
  const fs::path root = fs::temp_directory_path() / "wax-drums-test", in = root / "loops", store = in / "store";
  fs::remove_all(root);
  fs::create_directories(in / u8"caf\u00e9");
  writeWav((in / "beat.wav").string(), beat);
  const auto save = [](const fs::path& file, const std::vector<unsigned char>& bytes) { std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())); };
  save(in / u8"caf\u00e9" / "again.WAV", wav24Bytes(beat));
  const std::vector<float> clap = hat(99, 0.05);
  save(in / "my clap.wav", wav24Bytes({kRate, clap, clap}));
  std::ofstream(in / "broken.wav") << "not a wav";
  ExtractProgress progress;
  const ExtractResult r = extractDrums(in, store, {}, &progress);
  check(r.written[0] == 1 && r.written[2] == 1 && r.written[3] == 1 && r.total() == 3, "drums: one kick, one clap and one hat written");
  check(r.filesRead == 3 && r.hits == 17 && r.repeats == 14 && r.problems.size() == 1 && progress.files == 4 && progress.filesDone == 4, "drums: the repeats are left out, the broken file is told");
  check(fs::exists(store / "claps" / "my clap.wav") && fs::exists(store / "perc") && fs::is_empty(store / "perc"), "drums: a one-shot keeps its name, every kind has a folder");
  float peak = 0;
  for (const auto& entry : fs::directory_iterator(store / "hats")) for (const float v : readWavFile(entry.path()).left) peak = std::max(peak, std::abs(v));
  check(std::abs(peak - 0.9f) < 0.001f, "drums: written at one level");
  const ExtractResult second = extractDrums(in, store);
  check(second.total() == 0 && second.alreadyThere == 3 && second.filesRead == 3, "drums: a second run adds nothing, and the store is not a loop folder");
  ExtractOptions flat;
  flat.subfolders = false;
  check(extractDrums(in, root / "other", flat).filesRead == 2, "drums: without the folders inside");
  fs::remove_all(root);
}
