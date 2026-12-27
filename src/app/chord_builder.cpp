#include "app/chord_builder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <filesystem>
#include <map>
#include <optional>
#include <set>

#include "app/config.h"
#include "app/song_keys.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "edit/chord_ops.h"
#include "edit/sequence_ops.h"
#include "imgui.h"

namespace wax::app {
namespace {

namespace ch = chords;

constexpr double kAuditionSeconds = 0.9;

std::string noteCell(int note) {
  static const char* const kNames[12] = {"C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"};
  return std::string(kNames[note % 12]) + std::to_string(note / 12 - 1);
}

int ticksPerBar(const Song& song) { return std::max(1, song.beatsPerBar) * std::max(1, song.ticksPerBeat); }

void loadTaste(ChordBuilder& b) {
  if (b.tasteLoaded) return;
  b.taste = settings().chordTaste.empty() ? ch::defaultTaste() : ch::tasteFromJson(Json::parse(settings().chordTaste, nullptr, false));
  b.tasteLoaded = true;
}

std::filesystem::path folderPath(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

void saveTaste(const ChordBuilder& b) {
  settings().chordTaste = ch::tasteToJson(b.taste).dump();
  saveSettings();
}

std::optional<ch::Chord> chordOf(const ChordSlot& slot) { return ch::chordFromText(slot.chord); }

// A text button on a slightly lighter patch (8% toward the text colour), so it reads as a button; lighter on hover, accent when on.
bool framedButton(const char* label, bool on = false) {
  const float pad = 3 * ImGui::GetStyle().FontScaleDpi;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->ChannelsSplit(2);   // the patch goes behind the label
  dl->ChannelsSetCurrent(1);
  const bool pressed = textButton(label, on);
  dl->ChannelsSetCurrent(0);
  const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
  const ImU32 fill = on ? accentAlpha(46) : textAlpha(ImGui::IsItemHovered() ? 34 : 20);
  dl->AddRectFilled(ImVec2(lo.x - pad, lo.y - 1), ImVec2(hi.x + pad, hi.y + 1), fill, 3 * ImGui::GetStyle().FontScaleDpi);
  dl->ChannelsMerge();
  return pressed;
}

// The chords around a slot, the key all the set chords make, and the notes asked of it.
ch::Context contextOf(const ChordBuilder& b, int index) {
  ch::Context context;
  context.keyPitches.assign(12, 0);
  for (const ChordSlot& s : b.slots)
    if (const auto c = chordOf(s)) for (const int o : c->offsets) context.keyPitches[static_cast<std::size_t>((c->root + o) % 12)]++;
  for (const ChordSlot& s : b.slots) if (const auto c = chordOf(s); c && context.home < 0) context.home = c->root;
  for (int i = index - 1; i >= 0 && !context.previous; i--) context.previous = chordOf(b.slots[static_cast<std::size_t>(i)]);
  for (int i = index + 1; i < static_cast<int>(b.slots.size()) && !context.next; i++) context.next = chordOf(b.slots[static_cast<std::size_t>(i)]);
  context.hint = ch::hintPitches(b.slots[static_cast<std::size_t>(index)].hint);
  return context;
}

void sortSlots(ChordBuilder& b) {
  const int keep = b.selected >= 0 && b.selected < static_cast<int>(b.slots.size()) ? b.slots[static_cast<std::size_t>(b.selected)].tick : -1;
  std::stable_sort(b.slots.begin(), b.slots.end(), [](const ChordSlot& x, const ChordSlot& y) { return x.tick < y.tick; });
  for (std::size_t i = 0; i < b.slots.size(); i++) if (b.slots[i].tick == keep) b.selected = static_cast<int>(i);
}

void select(ChordBuilder& b, int index) {
  b.selected = index;
  b.stale = true;
  if (index < 0) return;
  const ChordSlot& s = b.slots[static_cast<std::size_t>(index)];
  std::snprintf(b.chordBox, sizeof b.chordBox, "%s", s.chord.c_str());
  std::snprintf(b.hintBox, sizeof b.hintBox, "%s", s.hint.c_str());
}

void audition(ChordBuilder& b, LiveRing& ring, const std::vector<int>& notes, double from, double length) {
  for (const int n : notes) {
    if (from <= 0) ring.push({LiveCommand::NoteOn, n, 0.7});
    else b.queue.push_back({ImGui::GetTime() + from, true, n});
    b.queue.push_back({ImGui::GetTime() + from + length, false, n});
  }
}

void stopAuditions(ChordBuilder& b, LiveRing& ring) {
  for (const ChordBuilder::Sound& s : b.queue) if (!s.on) ring.push({LiveCommand::NoteOff, s.note, 0});
  b.queue.clear();
  b.playing = false;
}

// What the strip holds, as text: compared with what was last written to see whether there is unwritten work.
std::string signatureOf(const ChordBuilder& b) {
  std::string out = std::to_string(b.start) + "/" + std::to_string(b.bars);
  for (const ChordSlot& s : b.slots) out += "|" + std::to_string(s.tick) + ":" + s.chord + ":" + s.hint;
  return out;
}

bool unwritten(const ChordBuilder& b) {
  return std::any_of(b.slots.begin(), b.slots.end(), [](const ChordSlot& s) { return !s.chord.empty(); }) && signatureOf(b) != b.written;
}


// Every set chord, voiced one after another so the voices move little.
std::vector<std::vector<int>> voicings(const ChordBuilder& b, int columns) {
  std::vector<std::vector<int>> out;
  std::vector<int> previous;
  for (const ChordSlot& s : b.slots) {
    const auto c = chordOf(s);
    if (!c) { out.emplace_back(); continue; }
    previous = ch::voice(*c, previous, columns);
    out.push_back(previous);
  }
  return out;
}

std::vector<std::string> cellsOf(const std::string& row) {
  std::vector<std::string> out;
  std::size_t at = 0;
  while (at <= row.size()) {
    const std::size_t space = row.find(' ', at);
    out.push_back(row.substr(at, space == std::string::npos ? std::string::npos : space - at));
    if (space == std::string::npos) break;
    at = space + 1;
  }
  return out;
}

// Fills the strip from the notes already in the lane: every tick where a note starts (or the strip's first tick, when notes are
// held into it) becomes a slot holding what sounds then. Notes that make a chord the builder knows set the slot to it; any other
// notes leave it open with them as its hint, so the suggestions keep them. A slot sounding the same notes as the one before is
// left out. The lane is not changed.
void readFromLane(ChordBuilder& b, Document& doc, const Engine& engine) {
  b.readPending = false;
  const Lane* lane = nullptr;
  for (const Lane& l : doc.project().lanes) if (l.id == b.lane) lane = &l;
  if (!lane) return;
  const std::vector<Column>& columns = engine.laneColumns(b.lane);
  std::vector<ChordSlot> slots;
  for (const SoundingChord& sounding : soundingChords(*lane, columns, b.start, b.start + b.bars * ticksPerBar(doc.project().song))) {
    ChordSlot slot;
    slot.tick = sounding.tick - b.start;
    if (const auto name = ch::nameOfNotes(sounding.notes)) { slot.chord = *name; slot.locked = true; }
    else slot.hint = ch::hintOfNotes(sounding.notes);
    slots.push_back(std::move(slot));
  }
  if (slots.empty()) return;
  b.slots = std::move(slots);
  b.selected = -1;
  select(b, 0);
  b.written = signatureOf(b);   // (what the lane holds: nothing new to write)
  int set = 0;
  for (const ChordSlot& s : b.slots) set += s.chord.empty() ? 0 : 1;
  b.status = "Read " + std::to_string(b.slots.size()) + " chords from " + b.lane + (set < static_cast<int>(b.slots.size()) ? " (" + std::to_string(static_cast<int>(b.slots.size()) - set) + " left open, with their notes as hints)." : ".");
}

// Every slot from `from` on that is not locked gets the best suggestion left for it, left to right, each in the light of the one before.
void regenerateFrom(ChordBuilder& b, int from) {
  for (std::size_t i = static_cast<std::size_t>(std::max(0, from)); i < b.slots.size(); i++) {
    if (b.slots[i].locked) continue;
    const auto top = ch::suggest(b.taste, contextOf(b, static_cast<int>(i)), 1, b.slots[i].turnedDown, b.habits);
    if (!top.empty()) { b.slots[i].chord = top.front().chord.name; b.slots[i].origin = ch::Origin::Filled; }
  }
}

// The chords written into the patterns already playing in the strip (their note and velocity cells; the other columns stay), the
// rest of those cells cleared. Where no pattern plays, one new pattern fills the gap.
// The lane as it would be with the progression written into it (into new patterns or the existing ones), or nothing (b.status
// says why). Writing applies it to the song; previewing sends it to the engine alone.
std::optional<Lane> progressionLane(ChordBuilder& b, const Project& project, const Engine& engine, bool intoNewPattern) {
  const Lane* found = nullptr;
  for (const Lane& l : project.lanes) if (l.id == b.lane) found = &l;
  if (!found) { b.status = "The lane is gone."; return std::nullopt; }
  const std::vector<Column>& columns = engine.laneColumns(b.lane);
  std::vector<int> noteCells, velCells;
  for (std::size_t i = 0; i < columns.size(); i++) {
    if (columns[i].kind == ColumnKind::Note && columns[i].target.empty()) noteCells.push_back(static_cast<int>(i));
    if (columns[i].kind == ColumnKind::Vel) velCells.push_back(static_cast<int>(i));
  }
  if (noteCells.empty()) { b.status = "This lane's machine plays no notes."; return std::nullopt; }
  std::vector<int> set;
  for (std::size_t i = 0; i < b.slots.size(); i++) if (!b.slots[i].chord.empty() && chordOf(b.slots[i])) set.push_back(static_cast<int>(i));
  if (set.empty()) { b.status = "No chords to write yet."; return std::nullopt; }

  std::vector<std::string> blank;
  {
    const std::string row = blankRowOf(engine, b.lane);
    std::size_t at = 0;
    while (at <= row.size()) {
      const std::size_t space = row.find(' ', at);
      blank.push_back(row.substr(at, space == std::string::npos ? std::string::npos : space - at));
      if (space == std::string::npos) break;
      at = space + 1;
    }
  }
  const auto join = [](const std::vector<std::string>& cells) {
    std::string out;
    for (std::size_t i = 0; i < cells.size(); i++) out += (i ? " " : "") + cells[i];
    return out;
  };

  const std::vector<std::vector<int>> voiced = voicings(b, static_cast<int>(noteCells.size()));
  const int from = b.start, to = b.start + b.bars * ticksPerBar(project.song);
  Lane copy = *found;
  seq::Context context;
  context.length = kMaxSongTicks;
  context.blankRow = join(blank);

  if (intoNewPattern) {   // one new pattern for the whole strip, in place of the ones that started in it
    seq::clearRange(copy, from, to);
    if (seq::insertPattern(copy, context, from, to - from, true))
      if (Pattern* made = seq::patternOf(copy, copy.placements.back().pattern)) made->name = "chords";
  }
  // The chords go into the patterns already playing there. Ticks no pattern plays get one new pattern ("chords") between them.
  int gapFrom = -1, gapTo = -1;
  for (int t = from; t < to; t++) if (!seq::placementAt(copy, t)) { if (gapFrom < 0) gapFrom = t; gapTo = t + 1; }
  if (gapFrom >= 0 && seq::insertPattern(copy, context, gapFrom, gapTo - gapFrom, true))
    if (Pattern* made = seq::patternOf(copy, copy.placements.back().pattern)) made->name = "chords";

  // What each tick's note and velocity cells become: a chord where one starts, the rest cleared, all let go on the last tick.
  std::map<int, std::vector<int>> chordAt;   // tick -> notes
  for (const int k : set) chordAt[from + b.slots[static_cast<std::size_t>(k)].tick] = voiced[static_cast<std::size_t>(k)];
  const auto cellsFor = [&](int t) {
    std::vector<std::string> out;   // note, velocity, note, velocity ...
    const auto it = chordAt.find(t);
    for (std::size_t c = 0; c < noteCells.size(); c++) {
      if (it != chordAt.end()) {
        const bool plays = c < it->second.size();
        out.push_back(plays ? noteCell(it->second[c]) : "===");   // a column this chord does not use lets go of the last one's note
        out.push_back(plays && c < velCells.size() ? "60" : (c < velCells.size() ? blank[static_cast<std::size_t>(velCells[c])] : ""));
      } else {
        out.push_back(t == to - 1 ? "===" : blank[static_cast<std::size_t>(noteCells[c])]);
        out.push_back(c < velCells.size() ? blank[static_cast<std::size_t>(velCells[c])] : "");
      }
    }
    return out;
  };

  // A pattern placed more than once in the strip that would need different rows in each place: the later places get their own copy.
  {
    std::map<std::pair<std::string, int>, std::pair<int, std::vector<std::string>>> wanted;   // (pattern, row) -> (placement start, cells)
    std::set<int> toClone;
    for (int t = from; t < to; t++) {
      const Placement* p = seq::placementAt(copy, t);
      if (!p) continue;
      const auto key = std::make_pair(p->pattern, t - p->start);
      const std::vector<std::string> cells = cellsFor(t);
      const auto [it, added] = wanted.try_emplace(key, p->start, cells);
      if (!added && it->second.first != p->start && it->second.second != cells) toClone.insert(p->start);
    }
    for (const int placementStart : toClone) seq::clonePlacement(copy, placementStart);
  }

  for (int t = from; t < to; t++) {
    const Placement* p = seq::placementAt(copy, t);
    if (!p) continue;
    Pattern* pattern = seq::patternOf(copy, p->pattern);
    const std::size_t row = static_cast<std::size_t>(t - p->start);
    if (!pattern || row >= pattern->rows.size()) continue;
    std::vector<std::string> cells = cellsOf(pattern->rows[row]);
    if (cells.size() < blank.size()) cells.resize(blank.size());
    for (std::size_t c = 0; c < blank.size(); c++) if (cells[c].empty()) cells[c] = blank[c];
    const std::vector<std::string> wantedCells = cellsFor(t);
    for (std::size_t c = 0; c < noteCells.size(); c++) {
      cells[static_cast<std::size_t>(noteCells[c])] = wantedCells[c * 2];
      if (c < velCells.size()) cells[static_cast<std::size_t>(velCells[c])] = wantedCells[c * 2 + 1];
    }
    pattern->rows[row] = join(cells);
  }
  return copy;
}

// Which moves of the written lane came from a suggestion or a fill, read back the way the chord log reads them: the log must not take
// them for the user's own writing. A move into such a chord counts, and so does the one out of it.
void rememberOffered(ChordBuilder& b, const Lane& lane, const Song& song, const Engine& engine) {
  const auto originAt = [&](int tick) {
    for (const ChordSlot& slot : b.slots) if (b.start + slot.tick == tick && !slot.chord.empty()) return slot.origin;
    return ch::Origin::Hand;
  };
  std::optional<ch::Chord> previous;
  ch::Origin previousOrigin = ch::Origin::Hand;
  for (const SoundingChord& sounding : soundingChords(lane, engine.laneColumns(b.lane), 0, std::max(song.length, b.start + b.bars * ticksPerBar(song)))) {
    const std::optional<std::string> name = ch::nameOfNotes(sounding.notes);
    const std::optional<ch::Chord> chord = name ? ch::chordFromText(*name) : std::nullopt;
    const ch::Origin origin = originAt(sounding.tick);
    if (chord && previous) {
      const ch::Origin made = origin != ch::Origin::Hand ? origin : previousOrigin;
      if (made != ch::Origin::Hand) b.offered[ch::moveBetween(*previous, *chord)] = made;
    }
    previous = chord;
    previousOrigin = origin;
  }
}

bool writeToLane(ChordBuilder& b, Document& doc, const Engine& engine, bool intoNewPattern) {
  const std::optional<Lane> lane = progressionLane(b, doc.project(), engine, intoNewPattern);
  if (!lane) return false;
  const int chords = static_cast<int>(std::count_if(b.slots.begin(), b.slots.end(), [](const ChordSlot& s) { return !s.chord.empty() && chordOf(s); }));
  rememberOffered(b, *lane, doc.project().song, engine);
  applyReaching(doc, std::make_unique<SetLaneSequence>(*lane, "write the chord progression"), b.start + b.bars * ticksPerBar(doc.project().song) - 1);
  b.status = "Written: " + std::to_string(chords) + " chords into " + b.lane + ".";
  b.written = signatureOf(b);
  b.previewSent = signatureOf(b);   // (the song now holds what is previewed: nothing to send again)
  return true;
}

// The help text beside "your moves": what they are, and the ones that count most.
std::string habitsHelp(const ch::Habits& habits) {
  std::string text = "Chord moves you wrote yourself, from the log each saved song leaves (Config, Chord log).\n"
                     "They raise suggestions, the unlikely ones most.";
  std::vector<std::pair<double, std::string>> most;
  for (const auto& [move, count] : habits.moves) most.push_back({-count, move});
  std::sort(most.begin(), most.end());
  for (std::size_t i = 0; i < std::min<std::size_t>(most.size(), 10); i++) text += (i ? "\n" : "\n\n") + most[i].second;
  return text;
}

// The strip of bars: click an empty place for a new chord, drag a chord along, right-click to remove it.
void drawStrip(ChordBuilder& b, const Song& song, LiveRing& ring) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const int barTicks = ticksPerBar(song), beat = std::max(1, song.ticksPerBeat), total = b.bars * barTicks;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float width = std::max(200.0f, ImGui::GetContentRegionAvail().x), height = 56 * scale;
  ImGui::InvisibleButton("##strip", ImVec2(width, height), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
  const bool hovered = ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const auto xOf = [&](int tick) { return at.x + width * static_cast<float>(tick) / static_cast<float>(total); };
  const float base = at.y + height - 4 * scale;
  for (int t = 0; t <= total; t += beat) {
    const bool bar = t % barTicks == 0;
    dl->AddLine(ImVec2(xOf(t), bar ? at.y + 14 * scale : base - 6 * scale), ImVec2(xOf(t), base), bar ? dimAlpha(160) : dimAlpha(60));
    if (bar && t < total) dl->AddText(ImVec2(xOf(t) + 3 * scale, at.y), kDimText, std::to_string((b.start + t) / barTicks + 1).c_str());
  }
  dl->AddLine(ImVec2(at.x, base), ImVec2(at.x + width, base), dimAlpha(120));

  const ImVec2 mouse = ImGui::GetIO().MousePos;
  int under = -1;
  for (std::size_t i = 0; i < b.slots.size(); i++) if (std::abs(mouse.x - xOf(b.slots[i].tick)) < 7 * scale) under = static_cast<int>(i);
  const auto tickAt = [&](float x) {
    const int raw = static_cast<int>(std::lround((x - at.x) / width * static_cast<float>(total)));
    const int step = ImGui::GetIO().KeyAlt ? 1 : beat;   // snapped to the beat; Alt frees it
    return std::clamp(raw / step * step + (raw % step * 2 >= step ? step : 0), 0, total - 1);
  };
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    if (under >= 0) { select(b, under); b.dragging = under; }
    else {
      const int tick = tickAt(mouse.x);
      if (std::none_of(b.slots.begin(), b.slots.end(), [&](const ChordSlot& s) { return s.tick == tick; })) {
        b.slots.push_back({tick, "", "", {}});
        b.selected = static_cast<int>(b.slots.size()) - 1;
        sortSlots(b);
        select(b, b.selected);
      }
    }
  }
  if (b.dragging >= 0 && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    const int tick = tickAt(mouse.x);
    if (std::none_of(b.slots.begin(), b.slots.end(), [&](const ChordSlot& s) { return s.tick == tick; })) {
      b.slots[static_cast<std::size_t>(b.dragging)].tick = tick;
      sortSlots(b);
      b.dragging = b.selected;
      b.stale = true;
    }
  } else b.dragging = -1;
  if (hovered && under >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
    stopAuditions(b, ring);
    b.slots.erase(b.slots.begin() + under);
    select(b, b.slots.empty() ? -1 : std::min(under, static_cast<int>(b.slots.size()) - 1));
  }

  // while playing: a thin playhead crosses the strip, and the chord sounding now lights up
  int sounding = -1;
  if (b.playing) {
    const double playTick = (ImGui::GetTime() - b.playStart) / std::max(1e-6, b.secondsPerTick);
    if (playTick >= total) b.playing = false;
    else if (playTick >= 0) {
      for (std::size_t i = 0; i < b.slots.size(); i++) if (b.slots[i].tick <= playTick && !b.slots[i].chord.empty()) sounding = static_cast<int>(i);
      const float x = at.x + width * static_cast<float>(playTick / total);
      dl->AddLine(ImVec2(x, at.y + 12 * scale), ImVec2(x, base + 3 * scale), kRec, 1.0f);
    }
  }
  for (std::size_t i = 0; i < b.slots.size(); i++) {
    const ChordSlot& s = b.slots[i];
    const float x = xOf(s.tick);
    const bool on = static_cast<int>(i) == b.selected, set = !s.chord.empty();
    const ImU32 ink = on ? kAccent : set ? kText : kDimText;
    if (static_cast<int>(i) == sounding) {   // the chord playing: its label lit
      const char* label = s.chord.c_str();
      const ImVec2 size = ImGui::CalcTextSize(label);
      dl->AddRectFilled(ImVec2(x + 1 * scale, at.y + 15 * scale), ImVec2(x + 5 * scale + size.x, at.y + 17 * scale + size.y), accentAlpha(90), 2);
    }
    dl->AddLine(ImVec2(x, at.y + 30 * scale), ImVec2(x, base), ink, on ? 2.0f : 1.0f);
    if (set && s.locked) dl->AddRectFilled(ImVec2(x - 3.5f * scale, base - 3.5f * scale), ImVec2(x + 3.5f * scale, base + 3.5f * scale), ink);   // locked: a square
    else if (set) dl->AddCircleFilled(ImVec2(x, base), 3.5f * scale, ink);
    else dl->AddCircle(ImVec2(x, base), 3.5f * scale, ink);
    dl->AddText(ImVec2(x + 3 * scale, at.y + 16 * scale), ink, set ? s.chord.c_str() : (s.hint.empty() ? "?" : ("? " + s.hint).c_str()));
  }
  if (hovered) ImGui::SetMouseCursor(under >= 0 ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
}

}  // namespace

void showChordBuilder(ChordBuilder& builder, const std::string& lane, int cursorTick, int barTicks) {
  // the strip always starts from what the lane holds (closing with unwritten chords asked first, so nothing is lost here)
  if (builder.open && builder.lane == lane) return;   // already open on it: the work in hand stays
  builder.open = true;
  builder.stale = true;
  builder.askBeforeClosing = false;
  builder.lane = lane;
  builder.selected = -1;
  builder.start = std::max(0, cursorTick) / std::max(1, barTicks) * std::max(1, barTicks);
  builder.slots.clear();
  builder.written.clear();
  builder.readPending = true;
}

// Puts the song's own lane back in the engine after a preview.
void endPreview(ChordBuilder& b, Document& doc, Engine& engine) {
  if (!b.previewLane.empty() && !engine.sendLane(doc.project(), b.previewLane)) doc.markLaneChanged(b.previewLane);   // (queue full: the next sync sends it)
  b.previewLane.clear();
  b.previewSent.clear();
}

// Preview in situ: while it is on, the engine plays the lane with the strip's chords in it (as "existing pattern" would write
// them), sent again whenever the strip changes, so the song can play and loop around them. Nothing changes in the song.
void keepPreview(ChordBuilder& b, Document& doc, Engine& engine) {
  if (!b.preview || !b.open) { if (!b.previewLane.empty()) endPreview(b, doc, engine); return; }
  if (!b.previewLane.empty() && b.previewLane != b.lane) endPreview(b, doc, engine);   // opened on another lane
  const std::string now = signatureOf(b);
  if (now == b.previewSent) return;
  const std::string status = b.status;
  const std::optional<Lane> lane = progressionLane(b, doc.project(), engine, false);
  b.status = status;   // (a preview says nothing in the status line)
  const bool sent = lane ? engine.sendLane(doc.project(), *lane) : engine.sendLane(doc.project(), b.lane);   // no chords yet: the song's own
  if (!sent) return;   // the queue is full: the next frame tries again
  b.previewSent = now;
  b.previewLane = b.lane;
}

bool drawChordBuilder(ChordBuilder& b, Document& doc, Engine& engine, LiveRing& ring) {
  {   // auditions sound and stop on time, open or not
    const double now = ImGui::GetTime();
    for (const ChordBuilder::Sound& s : b.queue) if (s.at <= now) ring.push({s.on ? LiveCommand::NoteOn : LiveCommand::NoteOff, s.note, 0.7});
    b.queue.erase(std::remove_if(b.queue.begin(), b.queue.end(), [&](const ChordBuilder::Sound& s) { return s.at <= now; }), b.queue.end());
  }
  if (!b.open) return false;
  loadTaste(b);
  if (b.habitsStale) {
    b.habits = settings().chordLog ? ch::habitsIn(folderPath(chordLogFolder())) : ch::Habits{};
    b.habitsStale = false;
    b.stale = true;
  }
  if (b.readPending) readFromLane(b, doc, engine);
  const Song& song = doc.project().song;
  const float scale = ImGui::GetStyle().FontScaleDpi;
  ImGui::SetNextWindowSize(ImVec2(640 * scale, 470 * scale), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowPos(ImVec2(220 * scale, 110 * scale), ImGuiCond_FirstUseEver);
  bool written = false;
  const bool wasOpen = b.open;
  if (ImGui::Begin("Chord progression###chordbuilder", &b.open, ImGuiWindowFlags_NoSavedSettings)) {
    const int barTicks = ticksPerBar(song);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "lane");
    ImGui::SameLine();
    ImGui::TextUnformatted(b.lane.c_str());
    ImGui::SameLine(0, 18 * scale);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "from bar");
    ImGui::SameLine();
    ImGui::PushID("from");
    if (framedButton("<") && b.start >= barTicks) b.start -= barTicks;
    ImGui::SameLine(0, 2 * scale);
    ImGui::Text("%d", b.start / barTicks + 1);
    ImGui::SameLine(0, 2 * scale);
    if (framedButton(">")) b.start += barTicks;
    ImGui::PopID();
    ImGui::SameLine(0, 18 * scale);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "bars");
    ImGui::SameLine();
    ImGui::PushID("bars");
    if (framedButton("<") && b.bars > 1) b.bars--;
    ImGui::SameLine(0, 2 * scale);
    ImGui::Text("%d", b.bars);
    ImGui::SameLine(0, 2 * scale);
    if (framedButton(">") && b.bars < 64) b.bars++;
    ImGui::PopID();
    ImGui::SameLine(0, 18 * scale);
    helpMark("Click the strip for a chord slot, drag it along (Alt: off the beat), right-click to remove it.\n"
             "Type a chord to set it, or the notes it should hold to steer the suggestions.\n"
             "Keep the suggestions you like and turn down the rest: the ranking learns your taste, for every song.\n"
             "Lock keeps a slot's chord (or notes) as it is (a square on the strip); keep and typing lock too. No works this chord and the unlocked ones after it out again.\n"
             "Play runs a playhead across the strip and lights the chord sounding.\n"
             "Closing with unwritten chords asks whether to write them; opened again, it starts from the lane's notes.\n"
             "Opened on a lane that has notes, the strip starts from them: known chords are set, other notes become hints.\n"
             "Read lane does that again (the slots on the strip are replaced).\n"
             "Write to new pattern: one pattern for the whole strip. Existing pattern: into the patterns already there (a gap gets one new pattern).");
    // (chords past the strip's end stay, out of sight, until the strip is long enough again)
    drawStrip(b, song, ring);

    ImGui::Spacing();
    if (framedButton("Play")) {
      stopAuditions(b, ring);
      const double secondsPerTick = 60.0 / std::max(1.0, song.bpm) / std::max(1, song.ticksPerBeat);
      b.playing = true;
      b.playStart = ImGui::GetTime() + 0.01;
      b.secondsPerTick = secondsPerTick;
      const std::vector<std::vector<int>> voiced = voicings(b, 4);
      const int end = b.bars * barTicks;
      for (std::size_t i = 0; i < b.slots.size(); i++) {
        if (voiced[i].empty()) continue;
        std::size_t next = i + 1;
        while (next < b.slots.size() && voiced[next].empty()) next++;
        const int to = next < b.slots.size() ? b.slots[next].tick : end;
        audition(b, ring, voiced[i], b.slots[i].tick * secondsPerTick + 0.01, std::max(0.05, (to - b.slots[i].tick) * secondsPerTick - 0.02));
      }
    }
    ImGui::SameLine(0, 14 * scale);
    if (framedButton("Stop")) stopAuditions(b, ring);
    ImGui::SameLine(0, 14 * scale);
    if (framedButton("Fill the open ones")) {   // each open slot gets the top suggestion, left to right (nothing is learned)
      for (std::size_t i = 0; i < b.slots.size(); i++) {
        if (!b.slots[i].chord.empty() || b.slots[i].locked) continue;
        const auto top = ch::suggest(b.taste, contextOf(b, static_cast<int>(i)), 1, b.slots[i].turnedDown, b.habits);
        if (!top.empty()) { b.slots[i].chord = top.front().chord.name; b.slots[i].origin = ch::Origin::Filled; }
      }
      select(b, b.selected);
    }
    ImGui::Dummy(ImVec2(1, 4 * scale));   // (a second row: hearing and writing)
    if (framedButton("preview in situ", b.preview)) b.preview = !b.preview;   // the song plays these chords in the lane until turned off
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Play the song (loop the part you want) and hear these chords in the lane.\nThe song is unchanged until you write.");
    ImGui::SameLine(0, 14 * scale);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "write to");
    ImGui::SameLine();
    if (framedButton("new pattern")) written = writeToLane(b, doc, engine, true);
    ImGui::SameLine(0, 14 * scale);
    if (framedButton("existing pattern")) written = writeToLane(b, doc, engine, false);
    ImGui::SameLine(0, 14 * scale);
    if (framedButton("Read lane")) { stopAuditions(b, ring); readFromLane(b, doc, engine); }   // the strip again from what the lane holds now
    ImGui::SameLine(0, 14 * scale);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "%s", b.status.c_str());
    ImGui::Separator();

    if (b.selected >= 0 && b.selected < static_cast<int>(b.slots.size())) {
      ChordSlot& slot = b.slots[static_cast<std::size_t>(b.selected)];
      ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "chord");
      ImGui::SameLine();
      const ImGuiInputTextFlags lockedText = slot.locked ? ImGuiInputTextFlags_ReadOnly : ImGuiInputTextFlags_None;
      ImGui::SetNextItemWidth(110 * scale);
      if (ImGui::InputText("##chord", b.chordBox, sizeof b.chordBox, lockedText)) {
        slot.chord = b.chordBox;
        slot.origin = ch::Origin::Hand;
        slot.locked = !slot.chord.empty();   // a chord typed in is yours: it stays
        b.stale = true;
      }
      const bool unreadable = !slot.chord.empty() && !chordOf(slot);
      if (unreadable) { ImGui::SameLine(); ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarm), "?"); }
      ImGui::SameLine(0, 18 * scale);
      ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "holds");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(110 * scale);
      if (ImGui::InputText("##hint", b.hintBox, sizeof b.hintBox, lockedText)) { slot.hint = b.hintBox; b.stale = true; }
      ImGui::SameLine(0, 18 * scale);
      checkbox("lock", &slot.locked);   // the chord (or the notes) at this slot stays as it is
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Lock this slot: its chord, or its notes, stay as they are.");
      ImGui::SameLine(0, 18 * scale);
      if (!slot.chord.empty() && framedButton("Hear")) if (const auto c = chordOf(slot)) audition(b, ring, ch::voice(*c, {}, 4), 0, kAuditionSeconds);
      ImGui::SameLine(0, 14 * scale);
      if (!slot.chord.empty() && !slot.locked && framedButton("Open it")) { slot.chord.clear(); b.chordBox[0] = 0; b.stale = true; }

      if (b.stale) { b.shown = ch::suggest(b.taste, contextOf(b, b.selected), 8, slot.turnedDown, b.habits); b.stale = false; }
      ImGui::Spacing();
      ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "fits here");
      const double best = b.shown.empty() ? 1 : std::max(0.01, b.shown.front().score);
      int keptIndex = -1, downIndex = -1;
      for (std::size_t i = 0; i < b.shown.size(); i++) {
        const ch::Suggestion& s = b.shown[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float bar = 60 * scale * static_cast<float>(std::clamp(s.score / best, 0.0, 1.0));
        ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x, at.y + ImGui::GetTextLineHeight() - 1), ImVec2(at.x + bar, at.y + ImGui::GetTextLineHeight() - 1), accentAlpha(110), 2.0f);
        ImGui::Dummy(ImVec2(66 * scale, 1));
        ImGui::SameLine();
        if (textButton(s.chord.name.c_str(), s.chord.name == slot.chord, true)) { stopAuditions(b, ring); audition(b, ring, ch::voice(s.chord, {}, 4), 0, kAuditionSeconds); }
        if (ImGui::IsItemHovered() && !s.why.empty()) ImGui::SetTooltip("%s", s.why.c_str());
        if (s.wildcard) { ImGui::SameLine(0, 4 * scale); ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarm), "*"); }
        if (!slot.locked) {   // (a locked slot's suggestions can be heard, not taken)
          ImGui::SameLine(150 * scale);
          if (framedButton("keep")) keptIndex = static_cast<int>(i);
          ImGui::SameLine(0, 12 * scale);
          if (framedButton("no")) downIndex = static_cast<int>(i);
        }
        ImGui::PopID();
      }
      if (keptIndex >= 0) {
        const ch::Suggestion kept = b.shown[static_cast<std::size_t>(keptIndex)];
        ch::learnKept(b.taste, kept, b.shown);
        saveTaste(b);
        slot.chord = kept.chord.name;
        slot.origin = ch::Origin::Picked;
        slot.locked = true;   // kept: it stays when a later suggestion is turned down
        int next = -1;   // on to the next open slot
        for (std::size_t i = static_cast<std::size_t>(b.selected) + 1; i < b.slots.size() && next < 0; i++) if (b.slots[i].chord.empty()) next = static_cast<int>(i);
        select(b, next >= 0 ? next : b.selected);
      } else if (downIndex >= 0) {
        const ch::Suggestion down = b.shown[static_cast<std::size_t>(downIndex)];
        ch::learnTurnedDown(b.taste, down, b.shown);
        saveTaste(b);
        slot.turnedDown.push_back(down.chord.name);
        regenerateFrom(b, b.selected);   // this slot (unless locked) and the unlocked ones after it are worked out again
        select(b, b.selected);
      }
    } else ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "Click the strip to place a chord.");

    ImGui::Separator();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "taste: %d kept, %d turned down", b.taste.kept, b.taste.turnedDown);
    ImGui::SameLine(0, 14 * scale);
    ImGui::PushID("taste");
    helpMark([&] {
      static std::string text;
      text = "What the ranking has learned (weight per feature):\n";
      for (int i = 0; i < ch::kFeatureCount; i++) {
        char line[64];
        std::snprintf(line, sizeof line, "%-16s %+.2f\n", ch::featureName(i), b.taste.weights[static_cast<std::size_t>(i)]);
        text += line;
      }
      return text.c_str();
    }());
    ImGui::PopID();
    ImGui::SameLine(0, 18 * scale);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "your moves: %d from %d song%s", static_cast<int>(b.habits.moves.size()), b.habits.songs, b.habits.songs == 1 ? "" : "s");
    ImGui::SameLine(0, 14 * scale);
    ImGui::PushID("habits");
    helpMark(habitsHelp(b.habits).c_str());
    ImGui::PopID();
    if (b.foundMoves > 0) {
      ImGui::SameLine(0, 14 * scale);
      if (framedButton("Learn this song")) b.learnSong = true;
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%d of its chord moves were there when it was opened, so they do not count as yours.\nPress this if you wrote them.", b.foundMoves);
    }
    ImGui::SameLine(0, 18 * scale);
    if (framedButton("Forget")) ImGui::OpenPopup("forget");
    if (ImGui::BeginPopup("forget")) {
      if (framedButton("Forget what it learned")) { b.taste = ch::defaultTaste(); saveTaste(b); b.stale = true; ImGui::CloseCurrentPopup(); }
      ImGui::EndPopup();
    }

    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput && b.selected >= 0 &&
        ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
      b.slots.erase(b.slots.begin() + b.selected);
      select(b, b.slots.empty() ? -1 : std::min(b.selected, static_cast<int>(b.slots.size()) - 1));
    }
  }
  // closing with unwritten work asks first (opened again, the strip starts from the lane)
  if (wasOpen && !b.open && unwritten(b)) { b.open = true; b.askBeforeClosing = true; }
  if (b.askBeforeClosing) {
    ImGui::OpenPopup("Write the progression?###chordclose");
    b.askBeforeClosing = false;
  }
  if (ImGui::BeginPopupModal("Write the progression?###chordclose", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
    ImGui::Text("The progression has not been written to %s.", b.lane.c_str());
    ImGui::Spacing();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "write to");
    ImGui::SameLine();
    if (framedButton("new pattern")) { written = writeToLane(b, doc, engine, true); b.open = false; ImGui::CloseCurrentPopup(); }
    ImGui::SameLine(0, 14 * scale);
    if (framedButton("existing pattern")) { written = writeToLane(b, doc, engine, false); b.open = false; ImGui::CloseCurrentPopup(); }
    ImGui::SameLine(0, 14 * scale);
    if (framedButton("Close without writing")) { b.open = false; ImGui::CloseCurrentPopup(); }
    ImGui::SameLine(0, 14 * scale);
    if (framedButton("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
  ImGui::End();
  if (!b.open) stopAuditions(b, ring);
  keepPreview(b, doc, engine);   // (closed: the song's own lane goes back)
  return written;
}

}  // namespace wax::app
