// Tests: chordpalette (the song's list of chords: taken from a row, kept with the song, written back into one).
#include "tests/support.h"

#include <memory>
#include <string>
#include <vector>

#include "edit/chord_ops.h"
#include "edit/sync.h"
#include "engine/engine.h"
#include "live/player.h"
#include "project/save.h"

using tests::check;
using namespace wax;

namespace {

// Two lanes: "keys" (two note columns and a parameter) and "bass" (one note column), one pattern each at tick 0.
Project twoLanes() {
  return parseProject(R"({"format":"webtracker","version":1,
    "song":{"name":"chords","bpm":120,"ticksPerBeat":4,"length":32},
    "instruments":{
      "keys":{"noteColumns":2,"graph":{"voices":2,"nodes":[{"id":"s","type":"subsynth"},{"id":"v","type":"voices"},{"id":"o","type":"out"}],"connections":[["s.out","v.in"],["v.out","o.in"]]},"exposed":[{"node":"s","param":"cutoff","label":"Cut"}]},
      "bass":{"noteColumns":1,"graph":{"voices":1,"nodes":[{"id":"s","type":"subsynth"},{"id":"v","type":"voices"},{"id":"o","type":"out"}],"connections":[["s.out","v.in"],["v.out","o.in"]]}}},
    "samples":{},
    "lanes":[{"id":"keys","instrument":"keys","patterns":{"a":{"name":"a","index":0,"rows":["G-4 60 C-4 50 80","... .. ... .. ..","... .. === .. ..","... .. ... .. 40"]}},"placements":[{"puid":"a","start":0,"length":4}]},
             {"id":"bass","instrument":"bass","patterns":{"b":{"name":"b","index":0,"rows":["C-2 70","C-2 70"]}},"placements":[{"puid":"b","start":0,"length":2}]}]})");
}

const Lane& laneOf(const Project& project, const std::string& id) {
  for (const Lane& lane : project.lanes) if (lane.id == id) return lane;
  throw std::runtime_error("no lane " + id);
}

std::string rowOf(const Project& project, const std::string& lane, int row) { return laneOf(project, lane).patterns[0].rows[static_cast<std::size_t>(row)]; }

}  // namespace

WAX_TEST("chordpalette", testNoteTexts) {
  bool same = true;
  for (int note = 12; note <= 127; note++) same = same && noteOfCellText(noteCellText(note)) == note;
  check(same, "every note reads back as itself");
  check(noteOfCellText("===") < 0 && noteOfCellText("^^^") < 0 && noteOfCellText("...") < 0 && noteOfCellText("80") < 0, "offs, cuts and empty cells are not notes");
}

WAX_TEST("chordpalette", testNotesOfARow) {
  const Project project = twoLanes();
  Engine engine(project, 44100);
  const auto notes = [&](const char* lane, int tick) { return notesInRow(laneOf(project, lane), engine.laneColumns(lane), project.song.length, tick); };
  check(sortedChord(notes("keys", 0)) == ChordNotes({60, 67}), "a row's notes come lowest first");
  check(notes("bass", 0) == ChordNotes({36}), "the bass lane's note is read");
  check(notes("keys", 2).empty() && notes("keys", 20).empty(), "a note off is no note, and nor is a tick without a pattern");
  check(playsOnePitch(laneOf(project, "bass"), engine.laneColumns("bass")) && !playsOnePitch(laneOf(project, "keys"), engine.laneColumns("keys")), "a lane on one key is told from one that moves");
}

WAX_TEST("chordpalette", testListIsKeptWithTheSong) {
  Document doc(twoLanes());
  doc.apply(std::make_unique<SetSongChords>(std::vector<ChordNotes>{{36, 60, 67}, {34, 53, 56}}, "Copy"));
  const Project again = parseProject(serializeProject(doc.project()));
  check(songChords(again) == std::vector<ChordNotes>({{36, 60, 67}, {34, 53, 56}}), "the chords come back from the file");
  doc.undo();
  check(songChords(doc.project()).empty() && serializeProject(doc.project()).find("\"chords\": [") == std::string::npos, "undo takes the list away, from the file too");
}

WAX_TEST("chordpalette", testPasteAddsNoteColumns) {
  Document doc(twoLanes());
  std::string problem;
  const std::vector<std::string> before = laneOf(doc.project(), "keys").patterns[0].rows;
  doc.apply(chordIntoRow(doc.project(), "keys", 0, {36, 60, 63, 67}, problem));
  check(rowOf(doc.project(), "keys", 0) == "C-2 60 C-4 50 D#4 .. G-4 .. 80", "the chord fills the columns from the lowest note, velocities and parameters stay: " + rowOf(doc.project(), "keys", 0));
  check(rowOf(doc.project(), "keys", 3) == "... .. ... .. ... .. ... .. 40", "the other rows make room for the new columns");
  check(doc.project().findInstrument("keys")->noteColumns == 4 && doc.project().findInstrument("keys")->graph.voices == 4, "the machine has a column and a voice for every note");
  doc.undo();
  check(laneOf(doc.project(), "keys").patterns[0].rows == before && doc.project().findInstrument("keys")->noteColumns == 2 && doc.project().findInstrument("keys")->graph.voices == 2, "one undo takes it all back");
  doc.redo();
  Engine engine(twoLanes(), 44100);
  check(syncGraphs(doc, engine).empty() && syncLanes(doc, engine).empty(), "the engine takes the wider machine");
}

WAX_TEST("chordpalette", testPasteLetsGoOfHeldNotes) {
  Document doc(twoLanes());
  std::string problem;
  doc.apply(chordIntoRow(doc.project(), "keys", 1, {48}, problem));
  check(rowOf(doc.project(), "keys", 1) == "C-3 .. === .. ..", "a note held in a column the chord leaves out is let go: " + rowOf(doc.project(), "keys", 1));
  doc.apply(chordIntoRow(doc.project(), "keys", 3, {48}, problem));
  check(rowOf(doc.project(), "keys", 3) == "C-3 .. ... .. 40", "one already let go is left alone: " + rowOf(doc.project(), "keys", 3));
  check(!chordIntoRow(doc.project(), "keys", 20, {48}, problem) && !problem.empty(), "no pattern: nothing is written, and it says so");
}

WAX_TEST("chordpalette", testHeardOnAnotherLane) {
  const Project project = twoLanes();
  const auto energyOf = [&](const char* machine, bool release) {
    Player player(project, 44100, 1, "none", false);
    LiveCommand on{LiveCommand::NoteOn, 48, 0.8};
    std::snprintf(on.machine, sizeof on.machine, "%s", machine);
    player.ring().push(on);
    std::vector<float> out(2 * 22050);
    player.fill(out.data(), 22050);
    if (release) { player.ring().push({LiveCommand::NoteOff, 48, 0}); for (int i = 0; i < 6; i++) player.fill(out.data(), 22050); }
    double sum = 0;
    for (const float s : out) sum += static_cast<double>(s) * s;
    return sum;
  };
  check(energyOf("bass", false) > 0.01, "a note sent to a machine sounds there, whichever is the current one");
  check(energyOf("bass", true) < 1e-4, "and its note off finds it");
  check(energyOf("", false) < 1e-9, "without a machine the current one is meant");
}
