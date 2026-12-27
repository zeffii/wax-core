#include "app/chord_log.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace wax::chords {
namespace {

constexpr std::size_t kFewestNotes = 3;      // different notes that make a chord worth logging
constexpr std::size_t kMostDropped = 200;    // moves kept under "dropped", the newest
constexpr double kPickedCounts = 0.3;        // a suggestion picked says less than a chord written

std::set<int> pitchesOf(const ChordNotes& notes) {
  std::set<int> out;
  for (const int note : notes) out.insert(note % 12);
  return out;
}

// Chords that only grow note by note, each step less than a beat after the last, become the full one, where it began.
std::vector<SoundingChord> withoutStrums(const std::vector<SoundingChord>& chords, int beat) {
  std::vector<SoundingChord> out;
  int lastTick = 0;   // when the chord at the back got its latest note
  for (const SoundingChord& chord : chords) {
    if (!out.empty() && chord.tick - lastTick < beat && std::includes(chord.notes.begin(), chord.notes.end(), out.back().notes.begin(), out.back().notes.end()))
      out.back().notes = chord.notes;
    else out.push_back(chord);
    lastTick = chord.tick;
  }
  return out;
}

std::string notesText(const ChordNotes& notes) {
  std::string text;
  for (const int note : notes) text += (text.empty() ? "" : " ") + noteCellText(note);
  return text;
}

ChordNotes notesFromText(const std::string& text) {
  std::istringstream in(text);
  ChordNotes notes;
  for (std::string word; in >> word;) if (const int note = noteOfCellText(word); note >= 0) notes.push_back(note);
  return sortedChord(notes);
}

// The song a version belongs to: "cloves2", "cloves-3" and "cloves v4" are all "cloves". A name that is only a number stays.
std::string familyOf(const std::string& stem) {
  std::size_t end = stem.size();
  while (end > 0 && std::isdigit(static_cast<unsigned char>(stem[end - 1]))) end--;
  if (end == stem.size()) return stem;
  if (end > 1 && (stem[end - 1] == 'v' || stem[end - 1] == 'V') && (stem[end - 2] == ' ' || stem[end - 2] == '-' || stem[end - 2] == '_')) end--;
  while (end > 0 && (stem[end - 1] == ' ' || stem[end - 1] == '-' || stem[end - 1] == '_')) end--;
  return end == 0 ? stem : stem.substr(0, end);
}

double countsAs(Origin origin) { return origin == Origin::Hand ? 1 : origin == Origin::Picked ? kPickedCounts : 0; }

}  // namespace

const char* originName(Origin origin) {
  switch (origin) {
    case Origin::Hand: return "hand";
    case Origin::Picked: return "picked";
    case Origin::Filled: return "filled";
    case Origin::Found: return "found";
  }
  return "";
}

std::optional<Origin> originFromName(const std::string& name) {
  for (const Origin origin : {Origin::Hand, Origin::Picked, Origin::Filled, Origin::Found}) if (name == originName(origin)) return origin;
  return std::nullopt;
}

SongLog readSong(const Project& project, const ColumnsOf& columnsOf) {
  SongLog log;
  log.song = project.song.name;
  log.bpm = project.song.bpm;
  log.ticksPerBeat = std::max(1, project.song.ticksPerBeat);
  log.beatsPerBar = std::max(1, project.song.beatsPerBar);
  for (const Lane& lane : project.lanes) {
    const std::vector<SoundingChord> sounding = withoutStrums(soundingChords(lane, columnsOf(lane.id), 0, project.song.length), log.ticksPerBeat);
    Context context;   // what has been heard in the lane so far
    context.keyPitches.assign(12, 0);
    std::set<int> heardLast;
    for (const SoundingChord& chord : sounding) {
      if (pitchesOf(chord.notes).size() < kFewestNotes) continue;
      LoggedChord logged;
      logged.lane = lane.id;
      logged.tick = chord.tick;
      logged.notes = chord.notes;
      logged.name = nameOfNotes(chord.notes).value_or("");
      const std::optional<Chord> named = logged.name.empty() ? std::nullopt : chordFromText(logged.name);
      if (named && context.previous && pitchesOf(chord.notes) != heardLast) {   // (the same chord again, after a silence, is no move)
        logged.move = moveBetween(*context.previous, *named);
        if (!logged.move.empty()) logged.surprise = Expectation(context).surprise(*named);
      }
      for (const int pitch : pitchesOf(chord.notes)) context.keyPitches[static_cast<std::size_t>(pitch)]++;
      if (named && context.home < 0) context.home = named->root;
      context.previous = named;
      heardLast = pitchesOf(chord.notes);
      log.chords.push_back(std::move(logged));
    }
  }
  return log;
}

std::set<std::string> movesIn(const SongLog& log) {
  std::set<std::string> moves;
  for (const LoggedChord& chord : log.chords) if (!chord.move.empty()) moves.insert(chord.move);
  return moves;
}

SongLog afterSave(SongLog now, const SongLog& before, const std::set<std::string>& atOpening, const std::map<std::string, Origin>& offered) {
  std::map<std::string, Origin> known;
  for (const LoggedChord& chord : before.chords) if (!chord.move.empty()) known.emplace(chord.move, chord.origin);
  for (LoggedChord& chord : now.chords) {
    if (chord.move.empty()) continue;
    if (const auto it = known.find(chord.move); it != known.end()) chord.origin = it->second;
    else if (atOpening.count(chord.move)) chord.origin = Origin::Found;
    else if (const auto offer = offered.find(chord.move); offer != offered.end()) chord.origin = offer->second;
    else chord.origin = Origin::Hand;
  }

  const std::set<std::string> kept = movesIn(now);
  std::vector<std::string> dropped = before.dropped;
  for (const auto& [move, origin] : known) if (countsAs(origin) > 0) dropped.push_back(move);
  now.dropped.clear();
  for (const std::string& move : dropped)
    if (!kept.count(move) && std::find(now.dropped.begin(), now.dropped.end(), move) == now.dropped.end()) now.dropped.push_back(move);
  if (now.dropped.size() > kMostDropped) now.dropped.erase(now.dropped.begin(), now.dropped.end() - static_cast<std::ptrdiff_t>(kMostDropped));
  return now;
}

void claimFound(SongLog& log) {
  for (LoggedChord& chord : log.chords) if (chord.origin == Origin::Found) chord.origin = Origin::Hand;
}

std::string logText(const SongLog& log) {
  // written by hand rather than by the JSON library, for one line per chord
  const auto quoted = [](const std::string& text) { return Json(text).dump(-1, ' ', false, Json::error_handler_t::replace); };
  std::string out = "{\n \"format\": \"wax chord log\", \"version\": 1,\n \"song\": " + quoted(log.song) + ", \"bpm\": " + Json(log.bpm).dump() +
                    ", \"ticksPerBeat\": " + std::to_string(log.ticksPerBeat) + ", \"beatsPerBar\": " + std::to_string(log.beatsPerBar) + ",\n \"chords\": [";
  for (std::size_t i = 0; i < log.chords.size(); i++) {
    const LoggedChord& chord = log.chords[i];
    out += std::string(i ? "," : "") + "\n  {\"lane\": " + quoted(chord.lane) + ", \"tick\": " + std::to_string(chord.tick) + ", \"notes\": " + quoted(notesText(chord.notes));
    if (!chord.name.empty()) out += ", \"name\": " + quoted(chord.name);
    if (!chord.move.empty())
      out += ", \"move\": " + quoted(chord.move) + ", \"surprise\": " + Json(std::round(chord.surprise * 10) / 10).dump() + ", \"by\": " + quoted(originName(chord.origin));
    out += "}";
  }
  out += std::string(log.chords.empty() ? "" : "\n ") + "],\n \"dropped\": [";
  for (std::size_t i = 0; i < log.dropped.size(); i++) out += std::string(i ? "," : "") + "\n  " + quoted(log.dropped[i]);
  return out + (log.dropped.empty() ? "" : "\n ") + "]\n}\n";
}

SongLog logFromText(const std::string& text) {
  const Json data = Json::parse(text, nullptr, false);
  if (!data.is_object() || !data.contains("format") || data["format"] != "wax chord log") throw std::runtime_error("This is not a chord log.");
  SongLog log;
  try {
    log.song = data.value("song", "");
    log.bpm = data.value("bpm", log.bpm);
    log.ticksPerBeat = data.value("ticksPerBeat", log.ticksPerBeat);
    log.beatsPerBar = data.value("beatsPerBar", log.beatsPerBar);
    for (const Json& entry : data.value("chords", Json::array())) {
      LoggedChord chord;
      chord.lane = entry.value("lane", "");
      chord.tick = entry.value("tick", 0);
      chord.notes = notesFromText(entry.value("notes", ""));
      chord.name = entry.value("name", "");
      chord.move = entry.value("move", "");
      chord.surprise = entry.value("surprise", 0.0);
      chord.origin = originFromName(entry.value("by", "hand")).value_or(Origin::Found);   // (a word it does not know teaches nothing)
      log.chords.push_back(std::move(chord));
    }
    for (const Json& move : data.value("dropped", Json::array())) if (move.is_string()) log.dropped.push_back(move.get<std::string>());
  } catch (const Json::exception& e) {
    throw std::runtime_error(std::string("The chord log cannot be read: ") + e.what());
  }
  return log;
}

std::filesystem::path logFileFor(const std::filesystem::path& folder, const std::filesystem::path& songFile) {
  std::filesystem::path name = songFile.stem();
  name += ".json";
  return folder / name;
}

SongLog loadLog(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return {};
  std::ostringstream text;
  text << in.rdbuf();
  return logFromText(text.str());
}

void saveLog(const SongLog& log, const std::filesystem::path& file) {
  const std::string text = logText(log);
  {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream old;
    if (in) old << in.rdbuf();
    if (in && old.str() == text) return;
  }
  std::filesystem::create_directories(file.parent_path());
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out << text;
  out.close();
  if (!out) throw std::runtime_error("The chord log could not be written.");
}

Habits habitsOf(const std::vector<std::pair<std::string, SongLog>>& logs) {
  std::map<std::string, std::map<std::string, double>> families;   // song -> move -> how much it counts there
  for (const auto& [stem, log] : logs) {
    std::map<std::string, double> times;
    for (const LoggedChord& chord : log.chords) if (!chord.move.empty() && countsAs(chord.origin) > 0) times[chord.move] += countsAs(chord.origin);
    if (times.empty()) continue;
    std::map<std::string, double>& family = families[familyOf(stem)];
    for (const auto& [move, count] : times) family[move] = std::max(family[move], std::log2(1 + count));   // a loop that repeats is not many decisions
  }
  Habits habits;
  habits.songs = static_cast<int>(families.size());
  for (const auto& [name, moves] : families) for (const auto& [move, count] : moves) habits.moves[move] += count;
  return habits;
}

Habits habitsIn(const std::filesystem::path& folder) {
  std::vector<std::pair<std::string, SongLog>> logs;
  std::error_code ignored;
  for (std::filesystem::directory_iterator it(folder, ignored), end; !ignored && it != end; it.increment(ignored)) {
    if (it->path().extension() != ".json") continue;
    const std::u8string stem = it->path().stem().u8string();
    try { logs.emplace_back(std::string(stem.begin(), stem.end()), loadLog(it->path())); }
    catch (const std::exception&) {}   // (some other file kept in the folder)
  }
  std::sort(logs.begin(), logs.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  return habitsOf(logs);
}

}  // namespace wax::chords
