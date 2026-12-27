// The chord log's side of opening and saving a song (app/chord_log.h has the log itself): what was in the song when it was opened is
// remembered, and each save writes the song's chords to the log, from which the chord suggestions learn.
#include "app_state.h"

#include "app/chord_log.h"
#include "app/config.h"

namespace wax::tool {
namespace {

namespace ch = wax::chords;

ch::SongLog songNow(Session& session) {
  Engine& engine = session.player->engine();
  return ch::readSong(session.doc->project(), [&](const std::string& lane) -> const std::vector<Column>& { return engine.laneColumns(lane); });
}

std::filesystem::path logFileOf(const Session& session) {
  const std::string folder = app::chordLogFolder();
  if (folder.empty() || session.path.empty()) return {};
  return ch::logFileFor(pathFromUtf8(folder), pathFromUtf8(session.path));
}

int countFound(const ch::SongLog& log) {
  std::set<std::string> found;
  for (const ch::LoggedChord& chord : log.chords) if (!chord.move.empty() && chord.origin == ch::Origin::Found) found.insert(chord.move);
  return static_cast<int>(found.size());
}

}  // namespace

void rememberChordsAtOpening(Session& session) {
  if (!app::settings().chordLog) return;
  try {
    const ch::SongLog now = songNow(session);
    session.movesAtOpening = ch::movesIn(now);
    const std::filesystem::path file = logFileOf(session);
    session.chordBuilder.foundMoves = countFound(ch::afterSave(now, file.empty() ? ch::SongLog{} : ch::loadLog(file), session.movesAtOpening, {}));
  } catch (const std::exception& e) { session.editStatus = std::string("chord log: ") + e.what(); }   // (never in the way of opening a song)
}

void logSavedChords(Session& session) {
  if (!app::settings().chordLog) return;
  try {
    const std::filesystem::path file = logFileOf(session);
    if (file.empty()) return;
    const ch::SongLog log = ch::afterSave(songNow(session), ch::loadLog(file), session.movesAtOpening, session.chordBuilder.offered);
    std::error_code ignored;
    if (log.chords.empty() && !std::filesystem::exists(file, ignored)) return;   // a song without chords leaves no file
    ch::saveLog(log, file);
    session.chordBuilder.foundMoves = countFound(log);
    session.chordBuilder.habitsStale = true;
  } catch (const std::exception& e) { session.editStatus += std::string(" (chord log: ") + e.what() + ")"; }   // (nor of saving one)
}

void learnOpenedChords(Session& session) {
  session.movesAtOpening.clear();
  session.chordBuilder.foundMoves = 0;
  try {
    const std::filesystem::path file = logFileOf(session);
    if (file.empty()) { session.editStatus = "The song's chords will count as yours once it is saved."; return; }
    ch::SongLog log = ch::afterSave(songNow(session), ch::loadLog(file), {}, session.chordBuilder.offered);
    ch::claimFound(log);
    ch::saveLog(log, file);
    session.chordBuilder.habitsStale = true;
    session.editStatus = "Learned the chord moves of this song.";
  } catch (const std::exception& e) { session.editStatus = std::string("chord log: ") + e.what(); }
}

}  // namespace wax::tool
