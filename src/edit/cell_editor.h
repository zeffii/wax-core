// The cursor of the pattern editor and the rules for typing into cells. No window code in here: the window turns key presses
// into these calls, and every change goes through the Document, so it can be undone.
//
// A cell's kind decides what can be typed: a note cell takes notes (and the note-off and note-cut marks), a hex cell takes hex
// digits that fill it from the left (the cell reads as filled with zeros until the last digit is typed). Typing is an edit of the
// pattern the cursor's tick belongs to, so every place that pattern is used changes with it.
#pragma once

#include <functional>
#include <optional>
#include <algorithm>
#include <string>
#include <vector>

#include "edit/document.h"
#include "seq/columns.h"
#include "seq/interp_curve.h"

namespace wax {

class CellEditor {
public:
  explicit CellEditor(Document& document) : document_(document) {}

  // The lane the cursor is in, and its columns (Engine::laneColumns). Moves the cursor to the top of the lane when the lane changes.
  void setLane(const std::string& laneId, const std::vector<Column>& columns);

  const std::string& lane() const { return lane_; }
  int tick() const { return tick_; }
  int cell() const { return cell_; }
  int digitsTyped() const { return typed_; }

  // The cursor is always on one character of its cell (0 is the first), as in the web app: Left and Right step a character at a time, across
  // cells and columns; another column puts it on that cell's first character; Up and Down stay on the same character.
  int character() const { return char_; }
  // One character left (-1) or right (1), on into the neighbouring cell at its end (spacers are skipped). False at the first and last cell of the
  // lane, where the caller moves on to the next lane (and calls lastCharacter() when it went left).
  bool moveChar(int d);
  void lastCharacter();   // the cursor's cell's last character
  // A character typed at the cursor's character: a note's '-' or '#' (second character) or octave digit (third), or a hex digit in a hex cell. An
  // empty hex cell becomes zeros with the digit in place. Then on to the next character, or down a row at the last one, on the same
  // character. False when the cell cannot take it. (The first character of a note cell takes whole notes: typeNote.)
  bool typeCharacter(char c);
  // Ctrl+Up/Down (notes) and Ctrl+, / Ctrl+. (values) in the web: the selected cells (or the cursor's) moved by one; `big`: a note by an octave, a
  // value by one digit. Blank cells stay blank, values stop at their ends, a command's id is left alone. One undo step. False when nothing changed.
  bool transpose(bool notes, int direction, bool big);

  // Solo-edit: the cursor, selections and pastes stay on the rows lo to hi-1 (one pattern), and no pattern can be made or placed. clearSolo() ends it.
  void setSolo(int lo, int hi) { soloLo_ = std::max(0, lo); soloHi_ = std::max(soloLo_ + 1, hi); moveTo(tick_, cell_); }
  void clearSolo() { soloLo_ = soloHi_ = -1; }
  bool solo() const { return soloHi_ > 0; }

  // Where the cursor may go. Moving ends a half-typed cell.
  void moveTo(int tick, int cell);
  // The arrangement's caret may go on past the song's end (the song grows when something is put there); the other screens' may not.
  // Turning it off brings the cursor back inside the song.
  void setPastEnd(bool on) { if (pastEnd_ == on) return; pastEnd_ = on; if (!on) moveTo(tick_, cell_); }
  bool pastEnd() const { return pastEnd_; }
  std::string blankRowText() const;   // a row of the lane's columns with every cell empty
  std::string patternId() const { const Place p = placeAt(tick_); return p.pattern ? p.pattern->id : std::string(); }   // the pattern at the cursor's row ("": none)
  bool patternHere() const { return placeAt(tick_).pattern != nullptr; }   // a pattern plays at the cursor's row
  void move(int rows, int cells);
  // Up and Down wrap round the first and last row of the song (off: the cursor stops there).
  void setWrapRows(bool on) { wrapRows_ = on; }

  // A selection: a block of cells from where it was started to the cursor. Moving without extending drops it.
  struct Selection { bool active = false; int tick0 = 0, tick1 = 0, cell0 = 0, cell1 = 0; };
  Selection selection() const;
  void extend(int rows, int cells);   // moves the cursor and keeps (or starts) the selection
  void clearSelection() { selecting_ = false; }
  // A drag with the mouse: the selection runs from where the cursor was (when none was on) to this cell.
  void selectTo(int tick, int cell);
  void selectAll();                   // the whole lane
  // Copy: the cells of the selection (or the cursor's cell) as text, rows on lines and cells split by tabs; also kept for paste.
  std::string copy();
  bool cut();                         // copy, then blank the cells
  bool blankSelection();              // blank the selected cells (or the cursor's), the clipboard left alone
  bool paste();                       // the kept cells, with their top left at the cursor (rows where no pattern plays are skipped)
  bool paste(const std::string& text);   // text as copy() makes it
  // Ctrl+D: the selection's cells written again just below it, and the selection moved onto the copy, so pressing again repeats it on
  // down. The clipboard is left alone. False with no selection, or with no room below (the song's end).
  bool repeatSelectionDown();

  // Ctrl+I, as the web: per column of a block, the first and the last cell that hold a value are the two ends, and the cells between get
  // values along a curve from one to the other, by row (uneven rows get the value that belongs at their row). Only cells that hold a
  // value are written, unless the curve says to fill the empty ones too. Notes go by semitone and note-offs are left alone; command
  // columns are skipped.
  struct InterpolateTarget { int cell = 0; bool note = false; int ta = 0, tb = 0, va = 0, vb = 0; std::vector<int> ticks; };
  std::vector<InterpolateTarget> interpolateTargets(const Selection& block, bool empties) const;
  int interpolate(const Selection& block, const seq::InterpCurve& curve);   // the cells written, as one undo step ("Interpolate"); 0: nothing
  // The running sample index (Shift+< and Shift+> in a lane with a sample index column, the IT and XM channels' "ins"): while it is
  // above 0, every note typed into a note column also writes it into that column on the same row (one undo step). 0: off.
  // The running sample index (the ins column's value, from 00 for the first sample, as the channels count them); -1 off.
  void setSampleIndex(int index) { sampleIndex_ = std::clamp(index, -1, 255); }
  int sampleIndex() const { return sampleIndex_; }
  bool hasSampleIndexColumn() const { return sampleIndexColumn() >= 0; }
  bool hasClipboard() const { return !clipboard_.empty(); }

  // Rows the cursor moves down after a cell is filled (0 stays where it is).
  void setStep(int rows) { step_ = rows < 0 ? 0 : rows; }
  int step() const { return step_; }

  // What the cursor's cell takes. Spacers take nothing.
  bool onNoteCell() const;
  bool onHexCell() const;
  bool onPattern() const;   // a pattern is under the cursor's tick
  // Typing where no pattern plays makes one: 16 rows, starting at the multiple of 16 at or just below the cursor, when nothing
  // plays or starts there. (Anything else: the typing does nothing.)
  static constexpr int kNewPatternRows = 16;

  // Typing. Each returns false when nothing was changed (no pattern here, or the cell does not take it).
  bool typeNote(int midi);          // a note cell (or a relative one, from its root)
  bool typeNoteOff();               // "==="  (a relative cell: 00)
  bool typeNoteOffRow();            // Shift+!: "===" in every absolute note column of the cursor's row, then down a row (as the web)
  int noteOffColumns() const { return noteOffColumns_; }   // how many columns the last typeNoteOffRow reached
  bool typeNoteCut();               // "^^^"
  bool typeHexDigit(int digit);     // 0..15
  // The Cmd cell under the cursor gets command `id`, its value kept (0000 in an empty cell). False when the cursor is not on a Cmd cell or no
  // pattern plays here. (The machine help's click.)
  // `value` >= 0: that value (0..FFFF) instead (a preset's number).
  bool writeCommand(int id, int value = -1);
  // A parameter's live value written back as the cell that would give it (the inverse of how the sequencer reads a cell), then down a row.
  // `live` gives a column's current value (nullopt: none). The cursor's cell only, or (whole: Shift+Space) every parameter column of the row, as one undo step.
  bool writeLive(const std::function<std::optional<double>(const Column&)>& live, bool whole);
  // The hex cell text of a value for a parameter column.
  static std::string liveCellText(const Column& column, double value);
  bool clearCell(bool advance);
  // Moves the content of the selected cells (or the cursor's cell) along their rows, column by column, one pattern at a time: nothing is pulled
  // in from or pushed out into the pattern next door. One undo step. False when nothing changed.
  enum class Shift { PullUp, PushDown, RotateUp, RotateDown };
  //   PullUp     Ctrl+Delete: the selection is removed and the rows below move up to fill the gap (empty cells come in at the pattern's end)
  //   PushDown   Ctrl+Insert: the rows from the selection down move down, what falls off the pattern's end is lost, empty cells open at the top
  //   Rotate*    Ctrl+Alt+Up/Down: the selected rows rotate by one, what falls off one end comes in at the other
  bool shiftSelection(Shift how);
  bool insertRow();                 // a blank row at the cursor's row: the rows below move down, the last one falls off
  bool deleteRow();                 // the cursor's row goes: the rows below move up

  // The text a cell would hold with a row's cells set and padded with blanks; what typing writes into the pattern.
  static std::string rowWithCell(const std::string& row, const std::vector<Column>& columns, int cell, const std::string& text);

  // Puts the lane's pattern `patternId` at the cursor row (what plays under it is covered); false when there is no room or no such pattern.
  bool placePatternHere(const std::string& patternId);
  // A new blank pattern at the cursor row (rounded down to a multiple of the new-pattern length); false when one starts or plays there.
  // `rows`: its length (and the blocks it starts on); `code`: a code lane's clip, its code.
  bool createPatternHere(int rows = kNewPatternRows, std::optional<std::string> code = std::nullopt);

private:
  Document& document_;
  std::string lane_;
  std::vector<Column> columns_;
  int tick_ = 0, cell_ = 0, typed_ = 0, step_ = 1, char_ = 0, noteOffColumns_ = 0;
  bool selecting_ = false, wrapRows_ = false;
  bool pastEnd_ = false;
  int soloLo_ = -1, soloHi_ = -1;   // the rows of the solo-edited pattern (hi is one past its last); -1: not solo-editing
  int firstTick() const;   // the first and last row the cursor may be on
  int lastTick() const;
  int anchorTick_ = 0, anchorCell_ = 0;
  int sampleIndex_ = -1;   // off
  int sampleIndexColumn() const;   // the lane's "ins" parameter column, or -1
  std::vector<std::vector<std::string>> clipboard_;   // rows of cell texts

  struct Place {
    const Lane* lane = nullptr;
    const Pattern* pattern = nullptr;
    int row = 0;
  };
  Place place() const { return placeAt(tick_); }
  Place placeAt(int tick) const;
  std::vector<std::string> cellsOf(const std::string& row) const;   // a row's cell texts, padded with blanks to the columns
  bool setCell(const std::string& text, bool foldIntoPrevious);
  void advance();
};

}  // namespace wax
