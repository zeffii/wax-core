#include "drums/drum_kind.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <iterator>
#include <utility>

#include "drums/drum_features.h"

namespace wax::drums {
namespace {

#include "drums/drum_kind_table.inc"

constexpr double kSureEnough = 0.5;   // below this it is not clear what the sound is

// One layer of the network: weights[to][from] and a bias for each `to`.
template <std::size_t W, std::size_t B>
std::vector<float> layer(const std::vector<float>& in, const float (&weights)[W], const float (&bias)[B], bool last) {
  std::vector<float> out(B);
  for (std::size_t to = 0; to < B; to++) {
    float sum = bias[to];
    for (std::size_t from = 0; from < in.size(); from++) sum += weights[to * in.size() + from] * in[from];
    out[to] = last ? sum : std::max(0.0f, sum);
  }
  return out;
}

static_assert(std::size(kMean) == kFeatures && std::size(kBias2) == kKinds, "the table does not fit the measurements: run tools/drums again");

}  // namespace

const char* kindFolder(Kind kind) {
  constexpr const char* names[kKinds] = {"kicks", "snares", "claps", "hats", "rides", "perc"};
  return names[static_cast<int>(kind)];
}

Named nameHit(const std::vector<float>& features) {
  std::vector<float> x(kFeatures);
  for (std::size_t i = 0; i < x.size(); i++) x[i] = (features[i] - kMean[i]) / kSpread[i];
  const std::vector<float> scores = layer(layer(layer(x, kWeights0, kBias0, false), kWeights1, kBias1, false), kWeights2, kBias2, true);
  const std::size_t best = static_cast<std::size_t>(std::max_element(scores.begin(), scores.end()) - scores.begin());
  double sum = 0;
  for (const float s : scores) sum += std::exp(static_cast<double>(s - scores[best]));
  Named named{static_cast<Kind>(best), 1 / sum};
  if (named.sureness < kSureEnough) named.kind = Kind::Perc;
  return named;
}

bool kindFromName(const std::string& fileName, Kind& kind) {
  // the words of the name: runs of letters, so "BD01" and "Open_Hat-2" are found and "that" is not a hat
  static const std::array<std::pair<const char*, Kind>, 22> words = {{
    {"kick", Kind::Kick}, {"kicks", Kind::Kick}, {"kik", Kind::Kick}, {"bd", Kind::Kick}, {"bassdrum", Kind::Kick},
    {"snare", Kind::Snare}, {"snares", Kind::Snare}, {"snr", Kind::Snare}, {"sd", Kind::Snare},
    {"clap", Kind::Clap}, {"claps", Kind::Clap}, {"handclap", Kind::Clap}, {"cp", Kind::Clap},
    {"hat", Kind::Hat}, {"hats", Kind::Hat}, {"hihat", Kind::Hat}, {"hh", Kind::Hat}, {"chh", Kind::Hat}, {"ohh", Kind::Hat}, {"oh", Kind::Hat},
    {"ride", Kind::Ride}, {"rides", Kind::Ride}}};
  std::string word;
  const auto known = [&] {
    for (const auto& [name, is] : words) if (word == name) { kind = is; return true; }
    return false;
  };
  for (const char c : fileName) {
    if (std::isalpha(static_cast<unsigned char>(c))) { word += static_cast<char>(std::tolower(static_cast<unsigned char>(c))); continue; }
    if (known()) return true;
    word.clear();
  }
  return known();
}

}  // namespace wax::drums
