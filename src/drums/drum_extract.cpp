#include "drums/drum_extract.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <system_error>

#include "drums/drum_features.h"

namespace wax::drums {
namespace {

namespace fs = std::filesystem;

constexpr double kPrintRate = 11025, kPrintSeconds = 0.070;
constexpr int kPrintShift = 24;           // how far two takes may lie apart, in samples of the print (2 ms either way)
constexpr std::size_t kStrikeBands = 10, kRingAt = 37;   // where they stand in the measurements (drum_features.cpp)
constexpr double kPeak = 0.9;             // what the written files peak at

// The first 70 ms at a low rate, up to a cutoff.
std::vector<float> fingerprint(const std::vector<float>& mono, double rate, double cutoff) {
  const double pole = std::exp(-2 * 3.14159265358979 * cutoff / rate);
  std::vector<double> x(mono.begin(), mono.begin() + static_cast<std::ptrdiff_t>(std::min(mono.size(), static_cast<std::size_t>(kPrintSeconds * rate) + 64)));
  for (int pass = 0; pass < 2; pass++) { double low = 0; for (double& v : x) v = low = pole * low + (1 - pole) * v; }
  std::vector<float> out(static_cast<std::size_t>(kPrintRate * kPrintSeconds), 0.0f);
  for (std::size_t i = 0; i < out.size(); i++) {
    const double at = i * rate / kPrintRate;
    const std::size_t k = static_cast<std::size_t>(at);
    if (k + 1 < x.size()) out[i] = static_cast<float>(x[k] + (at - k) * (x[k + 1] - x[k]));
  }
  return out;
}

// How alike two prints are, 0..1, at the best of the shifts.
double likeness(const std::vector<float>& a, const std::vector<float>& b) {
  double best = 0;
  const int n = static_cast<int>(a.size());
  for (int shift = -kPrintShift; shift <= kPrintShift; shift++) {
    double ab = 0, aa = 1e-12, bb = 1e-12;
    for (int i = std::max(0, -shift); i < std::min(n, n - shift); i++) {
      const double p = a[static_cast<std::size_t>(i)], q = b[static_cast<std::size_t>(i + shift)];
      ab += p * q; aa += p * p; bb += q * q;
    }
    best = std::max(best, ab / std::sqrt(aa * bb));
  }
  return best;
}

// Which of two takes of one sound to keep: the one that rings longest before the next hit, unless it is much less clearly that sound.
double worth(const Sound& s) {
  const double seconds = static_cast<double>(s.hit.audio.frames()) / s.hit.audio.sampleRate;
  return (s.hit.cutShort ? 0.6 : 1.0) * std::min(seconds, 1.0) * (0.3 + s.named.sureness);
}

// Adds a sound to the ones kept, or lets it take the place of the take there is. True when it was a repeat.
bool addSound(std::vector<Sound>& kept, Sound sound) {
  for (Sound& there : kept)
    if (sameSoundInLoop(there, sound)) {
      if (worth(sound) > worth(there)) std::swap(there, sound);
      return true;
    }
  kept.push_back(std::move(sound));
  return false;
}

std::string utf8(const fs::path& path) { const std::u8string text = path.u8string(); return std::string(text.begin(), text.end()); }

bool isWav(const fs::path& file) {
  std::string ext = utf8(file.extension());
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext == ".wav" && utf8(file.filename()).rfind("._", 0) != 0;   // ("._x.wav" is what a Mac leaves beside x.wav)
}

bool isInside(const fs::path& file, const fs::path& folder) {
  std::error_code ec;
  const fs::path f = fs::weakly_canonical(file, ec), d = fs::weakly_canonical(folder, ec);
  return std::mismatch(d.begin(), d.end(), f.begin(), f.end()).first == d.end();
}

std::vector<fs::path> loopFiles(const fs::path& folder, const fs::path& store, const ExtractOptions& options, std::vector<std::string>& problems) {
  std::vector<fs::path> files;
  std::error_code ec;
  const auto take = [&](const fs::directory_entry& entry) {
    std::error_code inner;
    if (!entry.is_regular_file(inner) || !isWav(entry.path()) || isInside(entry.path(), store)) return;
    if (entry.file_size(inner) > options.largestFile) { problems.push_back(utf8(entry.path().filename()) + ": too long to be a loop"); return; }
    files.push_back(entry.path());
  };
  const auto skip = fs::directory_options::skip_permission_denied;
  if (options.subfolders) for (fs::recursive_directory_iterator it(folder, skip, ec), end; !ec && it != end; it.increment(ec)) take(*it);
  else for (fs::directory_iterator it(folder, skip, ec), end; !ec && it != end; it.increment(ec)) take(*it);
  if (ec) problems.push_back("Cannot read the whole folder: " + ec.message());
  std::sort(files.begin(), files.end());
  return files;
}

void normalise(StereoAudio& audio) {
  float peak = 0;
  for (const auto* side : {&audio.left, &audio.right}) for (const float v : *side) peak = std::max(peak, std::abs(v));
  if (peak <= 0) return;
  const float gain = static_cast<float>(kPeak / peak);
  for (auto* side : {&audio.left, &audio.right}) for (float& v : *side) v *= gain;
}

bool holds(const fs::path& file, const std::vector<unsigned char>& bytes) {
  std::error_code ec;
  if (fs::file_size(file, ec) != bytes.size() || ec) return false;
  std::ifstream in(file, std::ios::binary);
  const std::vector<unsigned char> there((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return there == bytes;
}

// Writes `bytes` as name.wav, or name-2.wav and so on when another sound has that name. False when this very sound is there already.
bool store(const fs::path& folder, const fs::path& name, const std::vector<unsigned char>& bytes) {
  for (int n = 1;; n++) {
    fs::path file = folder / name;
    file += n == 1 ? std::string(".wav") : "-" + std::to_string(n) + ".wav";
    std::error_code ec;
    if (fs::exists(file, ec)) { if (holds(file, bytes)) return false; continue; }
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!out) throw std::runtime_error("cannot write " + utf8(file));
    return true;
  }
}

// The quick look first, as every sound is compared with all of its kind: strikes that lie far apart are not one sound.
bool strikesApart(const Sound& a, const Sound& b, std::size_t bands) {
  double apart = 0;
  for (std::size_t i = 0; i < bands; i++) apart += std::abs(a.strike[i] - b.strike[i]);
  return apart > 0.12 * static_cast<double>(bands);   // (7 dB per band)
}

}  // namespace

bool sameSoundInLoop(const Sound& a, const Sound& b) {
  if (a.named.kind != b.named.kind) return false;
  if (a.named.kind == Kind::Kick) return !strikesApart(a, b, 4) && likeness(a.lowPrint, b.lowPrint) > 0.97;   // (4 bands: up to 500 Hz)
  return !strikesApart(a, b, kStrikeBands) && likeness(a.print, b.print) > 0.88;
}

bool sameSound(const Sound& a, const Sound& b) {
  if (a.named.kind != b.named.kind || strikesApart(a, b, kStrikeBands)) return false;
  if (!a.hit.cutShort && !b.hit.cutShort && std::abs(a.ring - b.ring) > 0.35) return false;
  return likeness(a.print, b.print) > 0.96;
}

std::vector<Sound> soundsOf(const StereoAudio& loop, const std::string& fileName, int* hitCount) {
  std::vector<Hit> hits = cutHits(loop);
  if (hitCount) *hitCount = static_cast<int>(hits.size());
  const bool single = hits.size() == 1;
  std::vector<Sound> kept;
  for (Hit& hit : hits) {
    Sound sound;
    const std::vector<float> mono = toMono(hit.audio);
    const std::vector<float> measured = measureHit(mono, loop.sampleRate);
    sound.named = nameHit(measured);
    Kind told;
    if (single && kindFromName(fileName, told)) sound.named = {told, 1};   // a file of one sound says itself what it is
    sound.strike.assign(measured.begin(), measured.begin() + kStrikeBands);
    sound.ring = measured[kRingAt] * 11;
    sound.print = fingerprint(mono, loop.sampleRate, 5000);
    sound.lowPrint = fingerprint(mono, loop.sampleRate, 180);
    sound.hit = std::move(hit);
    addSound(kept, std::move(sound));
  }
  return kept;
}

ExtractResult extractDrums(const fs::path& loops, const fs::path& storeFolder, const ExtractOptions& options, ExtractProgress* progress) {
  ExtractResult result;
  const std::vector<fs::path> files = loopFiles(loops, storeFolder, options, result.problems);
  if (progress) progress->files = static_cast<int>(files.size());

  std::array<std::vector<Sound>, kKinds> taken;                    // every sound so far, to know a repeat by (its audio is written and let go)
  for (int k = 0; k < kKinds; k++) fs::create_directories(storeFolder / kindFolder(static_cast<Kind>(k)));
  for (const fs::path& file : files) {
    if (progress && progress->stop) { result.stopped = true; break; }
    try {
      const StereoAudio loop = readWavFile(file);
      int hits = 0;
      std::vector<Sound> sounds = soundsOf(loop, utf8(file.stem()), &hits);
      result.hits += hits;
      result.filesRead++;
      result.repeats += hits - static_cast<int>(sounds.size());
      std::array<int, kKinds> number{};
      for (Sound& sound : sounds) {
        const std::size_t kind = static_cast<std::size_t>(sound.named.kind);
        number[kind]++;
        const bool repeat = std::any_of(taken[kind].begin(), taken[kind].end(), [&](const Sound& there) { return sameSound(there, sound); });
        if (repeat) { result.repeats++; continue; }
        normalise(sound.hit.audio);
        char tail[16] = "";
        if (hits > 1) std::snprintf(tail, sizeof tail, "_%02d", number[kind]);
        fs::path name = file.stem();
        name += tail;
        if (store(storeFolder / kindFolder(sound.named.kind), name, wav24Bytes(sound.hit.audio))) result.written[kind]++;
        else result.alreadyThere++;
        sound.hit.audio = {};
        taken[kind].push_back(std::move(sound));
      }
    } catch (const std::exception& e) {
      result.problems.push_back(utf8(file.filename()) + ": " + e.what());
    }
    if (progress) progress->filesDone++;
  }
  return result;
}

}  // namespace wax::drums
