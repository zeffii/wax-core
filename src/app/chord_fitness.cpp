#include "app/chord_fitness.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <numeric>
#include <set>

#include "seq/chordname.h"

namespace wax::chords {
namespace {

const char* const kRootNames[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};

std::set<int> pitchClasses(const Chord& chord) {
  std::set<int> out;
  for (const int o : chord.offsets) out.insert((chord.root + o) % 12);
  return out;
}

bool has(const Chord& chord, int interval) {
  return std::any_of(chord.offsets.begin(), chord.offsets.end(), [&](int o) { return o % 12 == interval; });
}

// How far the voices move from one chord to the next, on average, in semitones (the notes taken low to high, pair by pair).
double motion(const std::vector<int>& from, const std::vector<int>& to) {
  if (from.empty() || to.empty()) return 0;
  const std::size_t n = std::min(from.size(), to.size());
  double sum = 0;
  for (std::size_t i = 0; i < n; i++) sum += std::abs(from[i] - to[i]);
  return sum / static_cast<double>(n);
}

// 1 when the two chords differ in a single note that moves by a semitone or a tone (C to Em, Am to F, G7 to G7sus4);
// 0.5 when one chord is the other with one note added or let go (C to Cmaj7); otherwise 0.
double oneNoteApart(const std::set<int>& from, const std::set<int>& to) {
  std::vector<int> gone, added;
  for (const int pc : from) if (!to.count(pc)) gone.push_back(pc);
  for (const int pc : to) if (!from.count(pc)) added.push_back(pc);
  if (gone.size() == 1 && added.size() == 1) {
    const int step = std::abs(gone[0] - added[0]) % 12;
    return std::min(step, 12 - step) <= 2 ? 1 : 0;
  }
  return gone.size() + added.size() == 1 ? 0.5 : 0;
}

}  // namespace

std::set<int> keyOf(const Context& context) {
  if (context.keyPitches.size() != 12 || std::accumulate(context.keyPitches.begin(), context.keyPitches.end(), 0) == 0) return {};
  static const int kMajor[7] = {0, 2, 4, 5, 7, 9, 11};
  int best = 0;
  double bestFit = -1;
  for (int tonic = 0; tonic < 12; tonic++) {   // the major scale (or its relative minor) that holds most of the notes the chords use
    double fit = 0;
    for (const int step : kMajor) fit += context.keyPitches[static_cast<std::size_t>((tonic + step) % 12)];
    if (context.home >= 0 && (context.home == tonic || context.home == (tonic + 9) % 12)) fit += 0.5;   // ties go to the first chord's key
    if (fit > bestFit) { bestFit = fit; best = tonic; }
  }
  std::set<int> key;
  for (const int step : kMajor) key.insert((best + step) % 12);
  return key;
}

const std::vector<Kind>& kinds() {
  static const std::vector<Kind> table = {
      {"", {0, 4, 7}},          {"m", {0, 3, 7}},           {"7", {0, 4, 7, 10}},        {"maj7", {0, 4, 7, 11}},
      {"m7", {0, 3, 7, 10}},    {"m9", {0, 3, 7, 10, 14}},  {"maj9", {0, 4, 7, 11, 14}}, {"9", {0, 4, 7, 10, 14}},
      {"sus2", {0, 2, 7}},      {"sus4", {0, 5, 7}},        {"7sus4", {0, 5, 7, 10}},    {"m11", {0, 3, 7, 10, 14, 17}},
      {"6", {0, 4, 7, 9}},      {"m6", {0, 3, 7, 9}},       {"dim", {0, 3, 6}},          {"m7b5", {0, 3, 6, 10}},
      {"add9", {0, 4, 7, 14}},  {"m(add9)", {0, 3, 7, 14}},  {"maj7#11", {0, 4, 7, 11, 18}}, {"7b9", {0, 4, 7, 10, 13}},
  };
  return table;
}

Chord makeChord(int root, const Kind& kind) { return {root, kind.offsets, std::string(kRootNames[root]) + kind.suffix}; }

std::optional<Chord> chordFromText(const std::string& text) {
  std::string trimmed = text;
  while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.back()))) trimmed.pop_back();
  while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.front()))) trimmed.erase(trimmed.begin());
  if (trimmed.empty()) return std::nullopt;
  const std::optional<ParsedChord> parsed = parseChord(trimmed);
  if (!parsed) return std::nullopt;
  Chord chord;
  chord.name = trimmed;
  if (!parsed->literal.empty()) {   // plain notes: the lowest is the root
    const int low = *std::min_element(parsed->literal.begin(), parsed->literal.end());
    chord.root = ((low % 12) + 12) % 12;
    for (const int n : parsed->literal) chord.offsets.push_back(n - low);
    std::sort(chord.offsets.begin(), chord.offsets.end());
  } else {
    chord.root = parsed->root;
    chord.offsets = parsed->offsets;
  }
  if (chord.offsets.empty()) return std::nullopt;
  return chord;
}

std::optional<std::string> nameOfNotes(const std::vector<int>& notes) {
  if (notes.empty()) return std::nullopt;
  std::set<int> have;
  for (const int n : notes) have.insert(((n % 12) + 12) % 12);
  const int bass = ((*std::min_element(notes.begin(), notes.end()) % 12) + 12) % 12;
  std::optional<std::string> found;
  for (int root = 0; root < 12; root++) {
    for (const Kind& kind : kinds()) {
      std::set<int> made;
      for (const int o : kind.offsets) made.insert((root + o) % 12);
      if (made != have) continue;
      const std::string name = std::string(kRootNames[root]) + kind.suffix;
      if (root == bass) return name;
      if (!found) found = name;
    }
  }
  return found;
}

std::string hintOfNotes(const std::vector<int>& notes) {
  std::vector<int> sorted = notes;
  std::sort(sorted.begin(), sorted.end());
  std::string out;
  std::set<int> seen;
  for (const int n : sorted) {
    const int pc = ((n % 12) + 12) % 12;
    if (!seen.insert(pc).second) continue;
    out += (out.empty() ? "" : " ") + std::string(kRootNames[pc]);
  }
  return out;
}

std::vector<int> hintPitches(const std::string& text) {
  static const int kLetters[7] = {9, 11, 0, 2, 4, 5, 7};   // A B C D E F G
  std::vector<int> out;
  for (std::size_t i = 0; i < text.size(); i++) {
    const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(text[i])));
    if (c < 'A' || c > 'G' || (i > 0 && std::isalnum(static_cast<unsigned char>(text[i - 1])))) continue;   // a note letter starts a word
    int pc = kLetters[c - 'A'];
    if (i + 1 < text.size() && text[i + 1] == '#') pc++;
    else if (i + 1 < text.size() && text[i + 1] == 'b') pc--;
    pc = (pc + 12) % 12;
    if (std::find(out.begin(), out.end(), pc) == out.end()) out.push_back(pc);
  }
  return out;
}

std::vector<int> voice(const Chord& chord, const std::vector<int>& previous, int columns) {
  std::vector<int> offsets = chord.offsets;
  if (columns > 0) {   // too many notes for the lane: the fifth goes first, then the highest
    while (static_cast<int>(offsets.size()) > columns) {
      const auto fifth = std::find(offsets.begin() + 1, offsets.end(), 7);
      if (fifth != offsets.end() && offsets.size() > 3) offsets.erase(fifth);
      else offsets.pop_back();
    }
  }
  std::vector<int> best;
  double bestCost = 1e9;
  for (std::size_t inversion = 0; inversion < offsets.size(); inversion++) {
    for (const int shift : {-12, 0, 12}) {
      std::vector<int> notes;
      for (std::size_t i = 0; i < offsets.size(); i++) notes.push_back(48 + chord.root + offsets[i] + shift + (i < inversion ? 12 : 0));
      std::sort(notes.begin(), notes.end());
      if (notes.front() < 40 || notes.back() > 86) continue;
      // with a chord before, the voices move as little as they can; the first chord sits low in root position
      const double cost = previous.empty() ? std::abs(notes.front() - 50) + (inversion ? 6.0 : 0.0) : motion(previous, notes);
      if (cost < bestCost) { bestCost = cost; best = notes; }
    }
  }
  return best;
}

const char* featureName(int feature) {
  static const char* const kNames[kFeatureCount] = {"fifth down", "fifth up", "step", "third", "tritone", "same root",
                                                    "shared notes", "smooth voices", "in key", "holds your notes", "leads on",
                                                    "minor", "major", "dominant", "sus", "diminished", "extended", "repeat",
                                                    "one note moves", "dissonant colour"};
  return feature >= 0 && feature < kFeatureCount ? kNames[feature] : "";
}

Features featuresOf(const Chord& candidate, const Context& context) {
  Features f{};
  const std::set<int> pcs = pitchClasses(candidate);
  if (context.previous) {
    const Chord& prev = *context.previous;
    const int interval = ((candidate.root - prev.root) % 12 + 12) % 12;
    f[kFifthDown] = interval == 5;
    f[kFifthUp] = interval == 7;
    f[kStep] = interval == 1 || interval == 2 || interval == 10 || interval == 11;
    f[kThird] = interval == 3 || interval == 4 || interval == 8 || interval == 9;
    f[kTritone] = interval == 6;
    const std::set<int> before = pitchClasses(prev);
    int shared = 0;
    for (const int pc : pcs) shared += before.count(pc) ? 1 : 0;
    f[kCommon] = static_cast<double>(shared) / static_cast<double>(pcs.size());
    f[kSameRoot] = interval == 0 && before != pcs;
    f[kRepeat] = before == pcs;
    f[kOneNote] = oneNoteApart(before, pcs);
    const std::vector<int> from = voice(prev, {}, 4);
    f[kSmooth] = std::max(0.0, 1 - motion(from, voice(candidate, from, 4)) / 5);
  }
  // dissonance beyond the usual colour: one rub (a major seventh against the root, a ninth against a minor third) is the sound of
  // these chords and does not count; a second rub, or a flat ninth against the root, does
  int clashes = 0;
  for (const int a : pcs) clashes += pcs.count((a + 1) % 12) ? 1 : 0;
  if (pcs.count((candidate.root + 1) % 12)) clashes++;
  f[kClash] = clashes >= 2 ? 1 : 0;
  if (const std::set<int> key = keyOf(context); !key.empty()) {
    int inside = 0;
    for (const int pc : pcs) inside += key.count(pc) ? 1 : 0;
    f[kKeyFit] = static_cast<double>(inside) / static_cast<double>(pcs.size());
  }
  if (!context.hint.empty()) {
    int held = 0;
    for (const int pc : context.hint) held += pcs.count(pc) ? 1 : 0;
    f[kHintFit] = static_cast<double>(held) / static_cast<double>(context.hint.size());
  }
  if (context.next) {   // a strong root move into the next chord, and notes it can keep
    const int interval = ((context.next->root - candidate.root) % 12 + 12) % 12;
    const double move = interval == 5 ? 1 : (interval == 1 || interval == 2 || interval == 10 || interval == 11) ? 0.6 : interval == 7 ? 0.5 : 0.2;
    const std::set<int> after = pitchClasses(*context.next);
    int shared = 0;
    for (const int pc : pcs) shared += after.count(pc) ? 1 : 0;
    f[kIntoNext] = 0.5 * move + 0.5 * static_cast<double>(shared) / static_cast<double>(pcs.size());
  }
  const bool minorThird = has(candidate, 3), majorThird = has(candidate, 4);
  f[kMinor] = minorThird && !majorThird && !has(candidate, 6);
  f[kMajor] = majorThird && !has(candidate, 10);
  f[kDominant] = majorThird && has(candidate, 10);
  f[kSus] = !minorThird && !majorThird && (has(candidate, 2) || has(candidate, 5));
  f[kDiminished] = minorThird && has(candidate, 6) && !has(candidate, 7);
  f[kExtended] = std::any_of(candidate.offsets.begin(), candidate.offsets.end(), [](int o) { return o > 12; }) || has(candidate, 9);
  return f;
}

Taste defaultTaste() {
  Taste taste;
  taste.weights = {0.6, 0.3, 0.4, 0.35, -0.2, 0.1,    // root moves
                   0.5, 0.6,                          // shared notes, smooth voices
                   0.8, 1.2, 0.4,                     // in key, holds the asked notes, leads on
                   0.2, 0.15, 0.1, 0.15, -0.1, 0.25,  // kinds
                   -1.0,                              // repeat
                   0.7,                               // one note moves
                   -0.3};                             // dissonant colour (rare until it is kept)
  return taste;
}

Taste tasteFromJson(const Json& json) {
  Taste taste = defaultTaste();
  if (!json.is_object()) return taste;
  // a taste saved before a feature was added has fewer weights: those it has are kept, the new ones start from the defaults
  if (json.contains("weights") && json["weights"].is_array())
    for (std::size_t i = 0; i < std::min(json["weights"].size(), static_cast<std::size_t>(kFeatureCount)); i++)
      if (json["weights"][i].is_number()) taste.weights[i] = json["weights"][i].get<double>();
  taste.kept = json.value("kept", 0);
  taste.turnedDown = json.value("turnedDown", 0);
  return taste;
}

Json tasteToJson(const Taste& taste) {
  Json weights = Json::array();
  for (const double w : taste.weights) weights.push_back(std::round(w * 10000) / 10000);
  return Json{{"weights", weights}, {"kept", taste.kept}, {"turnedDown", taste.turnedDown}};
}

double score(const Taste& taste, const Features& features) {
  double s = 0;
  for (int i = 0; i < kFeatureCount; i++) s += taste.weights[static_cast<std::size_t>(i)] * features[static_cast<std::size_t>(i)];
  return s;
}

namespace {

// Ordinary harmony, set by hand: rough shares, not measured from a collection of songs.
// How often a chord's root moves up by 0 to 11 semitones: a fourth up most, then a fifth, a tone; a tritone or a semitone hardly ever.
constexpr double kRootMoves[12] = {0.10, 0.015, 0.12, 0.04, 0.04, 0.28, 0.01, 0.17, 0.05, 0.08, 0.09, 0.015};
// How common each of the kinds is, in the order of kinds(): plain triads and sevenths, then the rest.
constexpr double kKindShares[] = {0.30, 0.24, 0.10, 0.07, 0.10, 0.02, 0.015, 0.015, 0.015, 0.025, 0.01, 0.005, 0.015, 0.008, 0.01, 0.01, 0.02, 0.008, 0.002, 0.002};
constexpr double kOutsideKey = 0.2;        // each note outside the key makes a chord this much rarer
constexpr double kOtherSize = 0.5;         // so does each note more or fewer than the chord before
constexpr double kSameChord = 0.1;         // and being the same chord again
constexpr double kNotesToHearAKey = 9;     // about three chords; with fewer heard, the key counts for less
constexpr double kNeverExpected = 1e-4;    // the chance given to a chord of no known kind

// A chord as its notes are most commonly read: the notes of C6 are far more often an Am7. Which note is lowest does not matter.
struct Reading {
  int root;
  const Kind* kind;
};
std::optional<Reading> commonReading(const Chord& chord) {
  const std::set<int> have = pitchClasses(chord);
  std::optional<Reading> best;
  double bestShare = 0;
  for (int root = 0; root < 12; root++)
    for (std::size_t k = 0; k < kinds().size(); k++)
      if (kKindShares[k] > bestShare && pitchClasses(makeChord(root, kinds()[k])) == have) { best = Reading{root, &kinds()[k]}; bestShare = kKindShares[k]; }
  return best;
}

}  // namespace

std::string moveBetween(const Chord& from, const Chord& to) {
  const std::optional<Reading> before = commonReading(from), after = commonReading(to);
  if (!before || !after) return {};
  const auto word = [](const Kind* kind) { return std::string(*kind->suffix ? kind->suffix : "major"); };
  return word(before->kind) + " > +" + std::to_string((after->root - before->root + 12) % 12) + " " + word(after->kind);
}

Expectation::Expectation(const Context& context) {
  const std::set<int> key = keyOf(context);
  const double heard = std::accumulate(context.keyPitches.begin(), context.keyPitches.end(), 0.0);
  const double keyCounts = std::min(1.0, heard / kNotesToHearAKey);
  const std::set<int> before = context.previous ? pitchClasses(*context.previous) : std::set<int>{};
  const std::optional<Reading> reading = context.previous ? commonReading(*context.previous) : std::nullopt;
  const int from = reading ? reading->root : context.previous ? context.previous->root : 0;
  double sum = 0;
  for (int root = 0; root < 12; root++) {
    for (std::size_t k = 0; k < kinds().size(); k++) {
      const Chord chord = makeChord(root, kinds()[k]);
      const std::set<int> pitches = pitchClasses(chord);
      double weight = kKindShares[k];
      if (context.previous) {
        weight *= kRootMoves[(root - from + 12) % 12];
        weight *= std::pow(kOtherSize, std::abs(static_cast<double>(pitches.size()) - static_cast<double>(before.size())));
        if (pitches == before) weight *= kSameChord;
      }
      if (!key.empty()) {
        const auto outside = std::count_if(pitches.begin(), pitches.end(), [&](int pitch) { return key.count(pitch) == 0; });
        weight *= std::pow(kOutsideKey, static_cast<double>(outside) * keyCounts);
      }
      chances_[pitches] += weight;
      sum += weight;
    }
  }
  for (auto& [pitches, chance] : chances_) chance /= sum;
}

double Expectation::chance(const Chord& chord) const {
  const auto found = chances_.find(pitchClasses(chord));
  return found == chances_.end() ? kNeverExpected : found->second;
}

double Expectation::surprise(const Chord& chord) const { return -std::log2(std::max(1e-9, chance(chord))); }

double habitBonus(const Habits& habits, const std::string& move, double chance) {
  const auto found = habits.moves.find(move);
  if (move.empty() || found == habits.moves.end()) return 0;
  const double times = found->second;
  constexpr double kExpectedWeight = 4;   // the plain expectation counts as much as four moves of the user's
  const double lift = std::log2(1 + times / (kExpectedWeight * std::max(1e-9, chance)));   // how much likelier the user makes it
  const double trust = times / (times + 2);   // once may be a slip, five times is not
  return 0.25 * std::min(lift, 6.0) * trust;
}

std::vector<Suggestion> suggest(const Taste& taste, const Context& context, int count, const std::vector<std::string>& skip, const Habits& habits) {
  const bool useHabits = !habits.empty() && context.previous.has_value();
  const std::optional<Expectation> expected = useHabits ? std::optional<Expectation>(context) : std::nullopt;
  std::vector<Suggestion> all;
  for (int root = 0; root < 12; root++) {
    for (const Kind& kind : kinds()) {
      Suggestion s;
      s.chord = makeChord(root, kind);
      if (std::find(skip.begin(), skip.end(), s.chord.name) != skip.end()) continue;
      s.features = featuresOf(s.chord, context);
      s.score = score(taste, s.features);
      if (useHabits) {
        s.habit = habitBonus(habits, moveBetween(*context.previous, s.chord), expected->chance(s.chord));
        s.score += s.habit;
      }
      all.push_back(std::move(s));
    }
  }
  std::stable_sort(all.begin(), all.end(), [](const Suggestion& a, const Suggestion& b) { return a.score > b.score; });
  std::vector<Suggestion> out;
  std::vector<std::set<int>> seen;
  int perRoot[12] = {};
  for (Suggestion& s : all) {
    if (static_cast<int>(out.size()) >= count) break;
    const std::set<int> pcs = pitchClasses(s.chord);
    if (perRoot[s.chord.root] >= 2 || std::find(seen.begin(), seen.end(), pcs) != seen.end()) continue;   // range, and no two of the same notes
    perRoot[s.chord.root]++;
    seen.push_back(pcs);
    std::vector<std::pair<double, int>> parts;   // why: what raised it most
    for (int i = 0; i < kFeatureCount; i++) parts.push_back({taste.weights[static_cast<std::size_t>(i)] * s.features[static_cast<std::size_t>(i)], i});
    std::sort(parts.begin(), parts.end(), std::greater<>());
    if (s.habit > 0) s.why = "a move of yours";
    for (std::size_t k = 0; k < 3 && parts[k].first > 0.05; k++) s.why += (s.why.empty() ? "" : ", ") + std::string(featureName(parts[k].second));
    out.push_back(std::move(s));
  }
  const auto clashing = [](const Suggestion& s) { return s.features[kClash] > 0; };
  if (count >= 4 && !out.empty() && std::none_of(out.begin(), out.end(), clashing)) {
    const auto wild = std::find_if(all.begin(), all.end(), [&](const Suggestion& s) {
      return clashing(s) && std::none_of(out.begin(), out.end(), [&](const Suggestion& o) { return o.chord.name == s.chord.name; });
    });
    if (wild != all.end()) {
      out.back() = *wild;
      out.back().wildcard = true;
      out.back().why = "a dissonant colour, now and then";
    }
  }
  return out;
}

namespace {

void learn(Taste& taste, const Suggestion& picked, const std::vector<Suggestion>& shown, double rate) {
  if (shown.empty()) return;
  Features mean{};
  for (const Suggestion& s : shown)
    for (int i = 0; i < kFeatureCount; i++) mean[static_cast<std::size_t>(i)] += s.features[static_cast<std::size_t>(i)] / static_cast<double>(shown.size());
  for (int i = 0; i < kFeatureCount; i++) {
    double& w = taste.weights[static_cast<std::size_t>(i)];
    w = std::clamp(w + rate * (picked.features[static_cast<std::size_t>(i)] - mean[static_cast<std::size_t>(i)]), -3.0, 3.0);
  }
}

}  // namespace

void learnKept(Taste& taste, const Suggestion& kept, const std::vector<Suggestion>& shown) {
  learn(taste, kept, shown, 0.12);
  taste.kept++;
}

void learnTurnedDown(Taste& taste, const Suggestion& turnedDown, const std::vector<Suggestion>& shown) {
  learn(taste, turnedDown, shown, -0.08);
  taste.turnedDown++;
}

}  // namespace wax::chords
