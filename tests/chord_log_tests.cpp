// Tests: chordlog (the chords a song leaves when saved, how surprising each move is, and the suggestions learning from them).
#include "tests/support.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>
#include <fstream>
#include <string>
#include <vector>

#include "app/chord_log.h"
#include "engine/engine.h"

using tests::check;
using namespace wax;
namespace ch = wax::chords;

namespace {

// One lane with four note columns, holding these rows.
Project songOf(const std::vector<std::string>& rows) {
  Json lines = Json::array();
  for (const std::string& row : rows) lines.push_back(row);
  Json song = Json::parse(R"({"format":"webtracker","version":1,"song":{"name":"log","bpm":120,"ticksPerBeat":4,"length":64},
    "instruments":{"pad":{"noteColumns":4,"graph":{"voices":4,"nodes":[{"id":"s","type":"subsynth"},{"id":"v","type":"voices"},{"id":"o","type":"out"}],"connections":[["s.out","v.in"],["v.out","o.in"]]}}},
    "samples":{},"lanes":[{"id":"pad","instrument":"pad","patterns":{"a":{"name":"a","index":0}},"placements":[{"puid":"a","start":0,"length":64}]}]})");
  song["lanes"][0]["patterns"]["a"]["rows"] = lines;
  return parseProject(song.dump());
}

std::string row(const std::vector<std::string>& notes) {
  std::string text;
  for (std::size_t i = 0; i < 4; i++) text += (i ? " " : "") + (i < notes.size() ? notes[i] + " 60" : std::string("... .."));
  return text;
}
const std::string kBlankRow = "... .. ... .. ... .. ... ..";

// Chords, eight rows apart.
Project progression(const std::vector<std::vector<std::string>>& chords) {
  std::vector<std::string> rows;
  for (const auto& chord : chords) {
    std::vector<std::string> notes = chord;
    while (notes.size() < 4) notes.push_back("===");
    std::string text;
    for (std::size_t i = 0; i < 4; i++) text += (i ? " " : "") + notes[i] + (notes[i] == "===" ? " .." : " 60");
    rows.push_back(text);
    for (int k = 0; k < 7; k++) rows.push_back(kBlankRow);
  }
  return songOf(rows);
}

ch::SongLog read(const Project& project) {
  Engine engine(project, 44100);
  return ch::readSong(project, [&](const std::string& lane) -> const std::vector<Column>& { return engine.laneColumns(lane); });
}

const std::vector<std::string> kC = {"C-4", "E-4", "G-4"}, kG = {"G-3", "B-3", "D-4"}, kFsharpM = {"F#3", "A-3", "C#4"}, kDm7 = {"D-4", "F-4", "A-4", "C-5"};

std::filesystem::path freshFolder(const char* name) {
  const std::filesystem::path folder = std::filesystem::temp_directory_path() / name;
  std::filesystem::remove_all(folder);
  return folder;
}

}  // namespace

WAX_TEST("chordlog", testReadsChordsAndMoves) {
  const ch::SongLog log = read(progression({kC, kDm7, kG, kFsharpM}));
  check(log.chords.size() == 4, "four chords are read");
  if (log.chords.size() != 4) return;
  check(log.chords[0].name == "C" && log.chords[0].move.empty(), "the first chord has a name and no move");
  check(log.chords[1].move == "major > +2 m7" && log.chords[2].move == "m7 > +5 major" && log.chords[3].move == "major > +11 m", "moves are written without the key");
  check(log.chords[1].tick == 8 && log.chords[1].notes == ChordNotes({62, 65, 69, 72}), "tick and voicing are kept");
  check(log.chords[3].surprise > log.chords[2].surprise + 2, "G to F#m is far more surprising than Dm7 to G");
}

WAX_TEST("chordlog", testStrumsAndSinglesAreNotMoves) {
  std::vector<std::string> rows = {"C-4 60 ... .. ... .. ... ..", "... .. E-4 60 ... .. ... ..", "... .. ... .. G-4 60 ... ..", "... .. ... .. ... .. B-4 60"};
  while (rows.size() < 16) rows.push_back(kBlankRow);
  const ch::SongLog strum = read(songOf(rows));
  check(strum.chords.size() == 1 && strum.chords[0].name == "Cmaj7" && strum.chords[0].tick == 0, "a strummed chord is one chord, where it began");
  check(read(songOf({row({"C-4"}), kBlankRow, row({"E-4"}), kBlankRow, row({"G-4"})})).chords.empty(), "a melody leaves no chords");
}

WAX_TEST("chordlog", testMovesGoByTheNotes) {
  const auto move = [](const char* from, const char* to) { return ch::moveBetween(*ch::chordFromText(from), *ch::chordFromText(to)); };
  check(move("E7", "C6") == "7 > +5 m7" && move("E7", "Am7") == move("E7", "C6"), "C6 and Am7 are the same notes: one move");
  check(move("C", "Am") == "major > +9 m" && move("Eb", "Cm") == "major > +9 m", "the key does not matter");
  const ch::SongLog again = read(progression({kC, {"===", "===", "==="}, {"E-4", "G-4", "C-5"}}));
  check(again.chords.size() == 2 && again.chords[1].move.empty(), "the same chord after a silence is no move");
}

WAX_TEST("chordlog", testExpectationIsAChance) {
  ch::Context context;
  context.previous = ch::chordFromText("Dm7");
  context.keyPitches = {2, 0, 1, 0, 1, 1, 0, 2, 0, 1, 0, 1};   // (C major has been heard)
  const ch::Expectation expected(context);
  double sum = 0;
  std::set<std::set<int>> counted;   // (Am7 and C6 are the same notes: one chance)
  for (int root = 0; root < 12; root++) for (const ch::Kind& kind : ch::kinds()) {
    std::set<int> pitches;
    for (const int offset : kind.offsets) pitches.insert((root + offset) % 12);
    if (counted.insert(pitches).second) sum += expected.chance(ch::makeChord(root, kind));
  }
  check(std::abs(sum - 1) < 1e-9, "the chances of every chord add up to one");
  const auto surprise = [&](const char* name) { return expected.surprise(*ch::chordFromText(name)); };
  check(surprise("G7") < 5 && surprise("G7") < surprise("Cmaj7") && surprise("Cmaj7") < surprise("F#m7"), "Dm7 to G7 is ordinary, Dm7 to F#m7 is not");
}

WAX_TEST("chordlog", testWhoMadeAMove) {
  const ch::SongLog now = read(progression({kC, kDm7, kG, kFsharpM}));
  const auto origin = [](const ch::SongLog& log, std::size_t i) { return log.chords.at(i).origin; };
  const ch::SongLog first = ch::afterSave(now, {}, {"major > +2 m7"}, {{"m7 > +5 major", ch::Origin::Picked}});
  check(origin(first, 1) == ch::Origin::Found && origin(first, 2) == ch::Origin::Picked && origin(first, 3) == ch::Origin::Hand, "found, picked and written by hand are told apart");
  const ch::SongLog again = ch::afterSave(now, first, ch::movesIn(now), {});
  check(origin(again, 1) == ch::Origin::Found && origin(again, 2) == ch::Origin::Picked && origin(again, 3) == ch::Origin::Hand, "opened and saved again, each keeps its origin");
  const ch::SongLog cut = ch::afterSave(read(progression({kC, kDm7, kG})), again, {}, {});
  check(cut.dropped == std::vector<std::string>({"major > +11 m"}), "a move taken out is listed as dropped");
  check(ch::afterSave(now, cut, {}, {}).dropped.empty(), "and no longer once it is back");
  ch::SongLog claimed = first;
  ch::claimFound(claimed);
  check(origin(claimed, 1) == ch::Origin::Hand && origin(claimed, 2) == ch::Origin::Picked, "learning the song claims what was found, not what was picked");
}

WAX_TEST("chordlog", testFileRoundTrip) {
  const std::filesystem::path folder = freshFolder("wax-chord-log-test");
  const std::filesystem::path file = ch::logFileFor(folder, "songs/cloves.wax");
  check(file.filename() == "cloves.json", "the log is named after the song's file");
  check(ch::loadLog(file).chords.empty(), "no file is an empty log");
  ch::SongLog log = ch::afterSave(read(progression({kC, kDm7, kG, kFsharpM})), {}, {}, {{"m7 > +5 major", ch::Origin::Filled}});
  log.song = "a \"quoted\" name";
  log.dropped = {"m > +1 major"};
  ch::saveLog(log, file);
  const ch::SongLog back = ch::loadLog(file);
  check(ch::logText(back) == ch::logText(log) && back.song == log.song && back.chords.size() == 4, "a log reads back as it was written");
  std::ofstream(folder / "notes.json") << "{\"mine\": 1}";
  std::ofstream(folder / "broken.json") << "{";
  check(ch::habitsIn(folder).songs == 1, "other files in the folder are left alone");
  bool refused = false;
  try { ch::loadLog(folder / "notes.json"); } catch (const std::exception&) { refused = true; }
  check(refused, "a file that is no chord log is refused, not overwritten as an empty one");
  std::filesystem::remove_all(folder);
}

WAX_TEST("chordlog", testHabitsCount) {
  const ch::SongLog mine = ch::afterSave(read(progression({kC, kDm7, kG, kFsharpM})), {}, {"major > +2 m7"}, {{"m7 > +5 major", ch::Origin::Picked}});
  const ch::Habits one = ch::habitsOf({{"cloves", mine}});
  check(!one.moves.count("major > +2 m7"), "what was found in a song teaches nothing");
  check(one.moves.at("major > +11 m") > 2 * one.moves.at("m7 > +5 major"), "a chord written counts for more than one picked");
  check(ch::habitsOf({{"cloves", mine}, {"cloves2", mine}, {"cloves-v3", mine}}).moves == one.moves, "versions of a song count once");
  check(ch::habitsOf({{"cloves", mine}, {"pepper", mine}}).moves.at("major > +11 m") > 1.9, "another song counts again");
}

WAX_TEST("chordlog", testSuggestionsLearnTheUnexpected) {
  ch::Context context;
  context.previous = ch::chordFromText("G");
  context.keyPitches.assign(12, 0);
  for (const int pitch : {0, 4, 7, 2, 5, 9, 11}) context.keyPitches[static_cast<std::size_t>(pitch)]++;
  const ch::Taste taste = ch::defaultTaste();
  const auto place = [&](const ch::Habits& habits) {
    const auto list = ch::suggest(taste, context, 40, {}, habits);
    for (std::size_t i = 0; i < list.size(); i++) if (list[i].chord.name == "F#m") return static_cast<int>(i);
    return 1000;
  };
  ch::Habits habits;
  habits.moves["major > +11 m"] = 4;
  const auto plain = ch::suggest(taste, context, 8), empty = ch::suggest(taste, context, 8, {}, ch::Habits{});
  bool same = plain.size() == empty.size();
  for (std::size_t i = 0; same && i < plain.size(); i++) same = plain[i].chord.name == empty[i].chord.name && plain[i].score == empty[i].score && empty[i].habit == 0;
  check(same, "with an empty log the suggestions are as they were");
  check(place(habits) < place({}), "an unlikely move the user makes climbs the list");
  check(ch::habitBonus(habits, "major > +11 m", 0.0005) > ch::habitBonus(habits, "major > +11 m", 0.1) + 0.3, "an unexpected habit is worth more than a common one");
  check(ch::habitBonus({{{"x", 1000.0}}, 1}, "x", 1e-9) <= 1.5, "and it never drowns the rest");
}
