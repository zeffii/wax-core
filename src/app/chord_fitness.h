// The chord progression builder's taste: which chord might come next, scored by a small set of musical features, with weights
// that learn from the chords the user keeps and the ones they turn down.
//
// A chord is a root and the semitones above it ("Dm9": D, and 3 7 10 14). For a slot between chords that are already there, every
// root and every chord kind is a candidate; each gets a feature vector (how its root moves from the chord before, how many notes
// it shares with it, how smoothly the voices move, whether it fits the key the other chords make and the notes the user asked
// for, what kind of chord it is...), and its score is the weighted sum. Keeping a suggestion pulls the weights towards its
// features, turning one down pushes them away (a perceptron step against the average of what was shown), so over time the list
// leans towards the user's taste. The weights live in the user's settings, one taste for every song.
#pragma once

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/node.h"   // Json

namespace wax::chords {

struct Chord {
  int root = 0;                  // pitch class, 0 (C) to 11 (B)
  std::vector<int> offsets;      // semitones above the root, low to high ("m9": 0 3 7 10 14)
  std::string name;              // as shown ("Dm9")
};

// The chord kinds suggestions are made from, by their name suffix ("", "m", "7", "maj7", "m9", ...).
struct Kind {
  const char* suffix;
  std::vector<int> offsets;
};
const std::vector<Kind>& kinds();

Chord makeChord(int root, const Kind& kind);
// A chord typed by the user ("Dm9", "F#7sus4", "Bb/D"); nothing when it cannot be read.
std::optional<Chord> chordFromText(const std::string& text);
// The name of the chord some notes make (note numbers, any octave), when they make one of the kinds above exactly; a chord whose
// root is the lowest note wins over another reading of the same notes ("A C E G" is Am7, not C6). Nothing otherwise.
std::optional<std::string> nameOfNotes(const std::vector<int>& notes);
// The notes as a hint ("D F A"), lowest first, each pitch class once.
std::string hintOfNotes(const std::vector<int>& notes);
// Pitch classes named in a hint ("D F A", "C# E"): the notes the user wants the chord to hold.
std::vector<int> hintPitches(const std::string& text);

// The chord as note numbers for `columns` note columns, voiced close to `previous` (the last chord's notes) so the voices move as
// little as they can; the first chord sits with its root round C3-C4.
std::vector<int> voice(const Chord& chord, const std::vector<int>& previous, int columns);

// What the scoring looks at. Each is 0 to 1.
enum Feature : int {
  kFifthDown, kFifthUp, kStep, kThird, kTritone, kSameRoot,   // how the root moves from the chord before
  kCommon, kSmooth,                                            // notes shared with it; how little the voices move
  kKeyFit, kHintFit, kIntoNext,                                // fits the key of the progression; holds the asked notes; leads into the next chord
  kMinor, kMajor, kDominant, kSus, kDiminished, kExtended,     // what kind of chord it is
  kRepeat,                                                     // the same chord again
  kOneNote,                                                    // one note away: a single note moves by a step (or one is added or let go)
  kClash,                                                      // dissonance: notes a semitone (or a minor ninth) apart inside the chord
  kFeatureCount
};
const char* featureName(int feature);
using Features = std::array<double, kFeatureCount>;

// Where a candidate would sit: the chords around it and what the user asked of it.
struct Context {
  std::optional<Chord> previous, next;
  std::vector<int> keyPitches;   // how often each pitch class turns up in the progression's chords (12 counts)
  int home = -1;                 // the root of the progression's first chord: its key wins a tie
  std::vector<int> hint;         // pitch classes the chord should hold
};
// The key the chords make: the seven pitch classes of the major scale (or its relative minor) that holds most of their notes.
std::set<int> keyOf(const Context& context);
Features featuresOf(const Chord& candidate, const Context& context);

struct Taste {
  Features weights{};
  int kept = 0, turnedDown = 0;
};
Taste defaultTaste();   // a reasonable start before anything is learned: fifths and smooth voices good, repeats bad
Taste tasteFromJson(const Json& json);
Json tasteToJson(const Taste& taste);
double score(const Taste& taste, const Features& features);

// A move from one chord to the next, whatever the key: "m7 > +5 9" (minor seventh, up five semitones, ninth). It goes by the notes, not
// by how they are spelled or stacked (C6 counts as Am7). Empty when either chord is not one of the kinds above.
std::string moveBetween(const Chord& from, const Chord& to);

// What a plain listener expects next: ordinary harmony (how roots usually move, the key heard so far, how common each kind is), as a chance
// for every chord. It is not the taste, and never learns, so a move's surprise means the same today and next year. (A trained model can take
// its place: it only has to answer this one question.)
class Expectation {
public:
  explicit Expectation(const Context& context);
  double chance(const Chord& chord) const;      // 0 to 1; a tiny one for a chord of no known kind
  double surprise(const Chord& chord) const;    // the same in bits: 1 is a coin flip, 8 about one chord in 256

private:
  std::map<std::set<int>, double> chances_;   // by the notes: Am7 and C6 are one chord to the ear
};

// The moves the user makes, gathered from the chord log (app/chord_log.h): how much each counts, by its text.
struct Habits {
  std::map<std::string, double> moves;
  int songs = 0;
  bool empty() const { return moves.empty(); }
};
// What a habit adds to a suggestion's score, 0 to about 1.5: more for a move made often, and far more for one nobody would expect than for
// one everybody makes. That is the point: it learns what is particular to the user.
double habitBonus(const Habits& habits, const std::string& move, double chance);

struct Suggestion {
  Chord chord;
  double score = 0;
  double habit = 0;  // the part of the score that comes from the user's own moves
  Features features{};
  std::string why;   // the two or three features that raised it most ("fifth down, smooth voices")
  bool wildcard = false;   // not in the top of the list: the best dissonant chord, offered now and then for colour
};
// The best `count` chords for the context, at most two on any one root so the list has range; chords in `skip` (names) left out.
// When none of them clashes, the last place goes to the best chord that does (a wildcard): dissonance stays rare in the list but
// always within reach, and keeping it teaches the taste to like it.
// With no habits the ranking is the taste's alone.
std::vector<Suggestion> suggest(const Taste& taste, const Context& context, int count, const std::vector<std::string>& skip = {}, const Habits& habits = {});

// Learning: the kept (or turned down) suggestion against all those that were shown with it.
void learnKept(Taste& taste, const Suggestion& kept, const std::vector<Suggestion>& shown);
void learnTurnedDown(Taste& taste, const Suggestion& turnedDown, const std::vector<Suggestion>& shown);

}  // namespace wax::chords
