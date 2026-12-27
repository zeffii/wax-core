// The chord log: what the user writes, kept so the chord suggestions can learn from it. One small text file per song, in a folder that
// can be a git checkout (a line per chord, so a commit shows what changed). It is written again from the song each time the song is saved,
// so it always holds what was kept; a move that was written, saved and later taken out is listed under "dropped".
//
// A move is a chord and the one before it, whatever the key: "m7 > +5 9" is a minor seventh, then up five semitones to a ninth. Every
// move carries how surprising it was, in bits, to a plain idea of what usually comes next (Expectation, which never learns), and who made
// it: only what the user wrote or picked counts, never what the program filled in or what was in the song when it was opened.
//
// No window code in here. The suggestions use Habits, the table of moves gathered from every song's file.
#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "app/chord_fitness.h"
#include "edit/chord_ops.h"
#include "project/project.h"

namespace wax::chords {

enum class Origin {
  Hand,     // written by the user
  Picked,   // a suggestion the user chose to keep
  Filled,   // put in by the program (Fill the open ones), nobody chose it
  Found     // in the song already when it was opened, and in no log: an import, a demo, someone else's song
};
const char* originName(Origin origin);
std::optional<Origin> originFromName(const std::string& name);

struct LoggedChord {
  std::string lane;
  int tick = 0;
  ChordNotes notes;            // as written, lowest first: the voicing
  std::string name;            // empty when the notes are no chord the builder knows
  std::string move;            // from the chord before it in the lane; empty for a first chord, or when either has no name
  double surprise = 0;         // of the move, in bits
  Origin origin = Origin::Hand;   // of the move
};

struct SongLog {
  std::string song;
  double bpm = 120;
  int ticksPerBeat = 4, beatsPerBar = 4;
  std::vector<LoggedChord> chords;
  std::vector<std::string> dropped;   // moves the user made, saved, and later took out
};

using ColumnsOf = std::function<const std::vector<Column>&(const std::string& laneId)>;

// The chords of three or more different notes in every lane, with their moves and surprise. The origin is left as Hand. A chord built up note
// by note within a beat (a strum) is one chord.
SongLog readSong(const Project& project, const ColumnsOf& columnsOf);
std::set<std::string> movesIn(const SongLog& log);

// The log as it is after a save: `now` (from readSong) with each move's origin. A move the last log knew keeps the origin it had there;
// otherwise it is Found when it was in the song at opening, else what the builder says of it (`offered`), else Hand.
SongLog afterSave(SongLog now, const SongLog& before, const std::set<std::string>& atOpening, const std::map<std::string, Origin>& offered);
// "Learn this song": what was found in it is the user's own after all.
void claimFound(SongLog& log);

std::string logText(const SongLog& log);
SongLog logFromText(const std::string& text);   // throws std::runtime_error when it is not a chord log

std::filesystem::path logFileFor(const std::filesystem::path& folder, const std::filesystem::path& songFile);
SongLog loadLog(const std::filesystem::path& file);   // an empty log when there is no file; throws when it cannot be read
void saveLog(const SongLog& log, const std::filesystem::path& file);   // makes the folder; leaves a file that would not change alone; throws

// The moves of every log in the folder. Versions of one song (cloves, cloves2, cloves-3) count as one song. Files that are no log are skipped.
Habits habitsIn(const std::filesystem::path& folder);
Habits habitsOf(const std::vector<std::pair<std::string, SongLog>>& logs);   // (the file's name without its extension, and the log)

}  // namespace wax::chords
