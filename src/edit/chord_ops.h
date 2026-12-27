// The song's chords (the Chord Palette): a list of note sets kept with the song, taken from a row of the pattern editor and written back
// into one. A chord is note numbers, lowest first, each once. In the file: song.chords, a list of texts as a row shows them
// ("A#1 F-3 G#3 C-4"). No window code in here; app/chord_palette.h is the window.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "edit/document.h"
#include "seq/columns.h"

namespace wax {

using ChordNotes = std::vector<int>;

inline constexpr std::size_t kMostChordNotes = 8;   // as many as a machine has note columns

// "C-4" for 60, and back (-1 when the text is not a note).
std::string noteCellText(int midi);
int noteOfCellText(const std::string& text);

// The notes sorted, each once.
ChordNotes sortedChord(ChordNotes notes);

std::vector<ChordNotes> songChords(const Project& project);

// The notes that start on a lane's row at `tick`, in any order (empty: none, or no pattern there).
ChordNotes notesInRow(const Lane& lane, const std::vector<Column>& columns, int songLength, int tick);

// What a lane sounds from one moment to the next: a chord wherever a note starts (all the notes held then, lowest first), between the
// ticks `from` and `to`. What is held into `from` counts as starting there. The same pitch classes again are left out, unless a silence
// came between. Only the lane's own notes: not those a meta machine plays on others, nor distances from a root.
struct SoundingChord {
  int tick = 0;
  ChordNotes notes;
};
std::vector<SoundingChord> soundingChords(const Lane& lane, const std::vector<Column>& columns, int from, int to);

// Whether every note written in a lane is the same one: a drum on its one key, whose hits are no part of a chord.
bool playsOnePitch(const Lane& lane, const std::vector<Column>& columns);

// The list of chords as it is after an edit; `label` names the undo step.
class SetSongChords final : public Edit {
public:
  SetSongChords(std::vector<ChordNotes> chords, std::string label) : chords_(std::move(chords)), label_(std::move(label)) {}
  void apply(Project& project) override;
  void revert(Project& project) override;
  std::string label() const override { return label_; }

private:
  std::vector<ChordNotes> chords_;
  std::string label_;
  Json old_;
};

// An edit that needs a machine with more note columns than it has: the machine gets them first (and as many voices, so every note sounds),
// and the one undo step takes it all back.
class WidenMachineThen final : public Edit {
public:
  WidenMachineThen(const Instrument& machine, int columns, std::unique_ptr<Edit> inner);
  void apply(Project& project) override;
  void revert(Project& project) override;
  std::string label() const override { return inner_->label(); }
  bool allLanes() const override { return true; }   // (every lane the machine plays gets the columns)
  std::string lane() const override { return inner_->lane(); }
  std::string graphInstrument() const override { return voices_ ? voices_->graphInstrument() : std::string(); }

private:
  SetNoteColumns columns_;
  std::unique_ptr<SetInstrumentSetup> voices_;   // none when it has enough
  std::unique_ptr<Edit> inner_;
};

// The edit that writes a chord on the row of a lane at `tick`, one note per note column from the lowest. Velocities already there stay. A note
// column the chord does not use is emptied, or lets go of a note still held there from above. A machine with too few note columns gets more.
// Nothing (and `problem` says why) when no pattern plays there, or the lane plays no notes of its own.
std::unique_ptr<Edit> chordIntoRow(const Project& project, const std::string& laneId, int tick, const ChordNotes& chord, std::string& problem);

}  // namespace wax
