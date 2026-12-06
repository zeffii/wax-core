#include "app/wave_trace.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>

#include "app/itchan_model.h"
#include "project/samples.h"

namespace wax::app {

namespace {

constexpr int kItC5 = 60;           // the IT note a sample plays at its own speed (C-5)
constexpr int kMidiC0 = 12;         // a note's MIDI number for C-0
constexpr int kPointsPerSlice = 48; // samples read for each slice's lowest and highest (enough for a faint picture)
constexpr double kFadeFull = 65536; // as the IT channel: a fade takes 64 times the instrument's fadeout every tick

// "C-4" as a MIDI note (60); -1 for a note off, -2 for a cut, nothing for an empty or other cell.
std::optional<int> noteOfCell(const std::string& cell) {
  if (cell == "===") return -1;
  if (cell == "^^^") return -2;
  static const char* const kNames[12] = {"C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"};
  if (cell.size() < 3) return std::nullopt;
  for (int pc = 0; pc < 12; pc++) {
    if (cell.compare(0, 2, kNames[pc]) != 0) continue;
    const std::string octave = cell.substr(2);
    if (octave.empty() || !std::all_of(octave.begin(), octave.end(), [](char c) { return c >= '0' && c <= '9'; })) return std::nullopt;
    return (std::stoi(octave) + 1) * 12 + pc;
  }
  return std::nullopt;
}

// A two-digit hex cell ("1A") as its number; nothing for an empty cell.
std::optional<int> hexOfCell(const std::string& cell) {
  if (cell.empty() || !std::all_of(cell.begin(), cell.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); })) return std::nullopt;
  return std::stoi(cell, nullptr, 16);
}

int intAt(const Json& j, const char* key, int fallback) { return j.is_object() && j.contains(key) && j[key].is_number() ? static_cast<int>(j[key].get<double>()) : fallback; }

// A note sounding in the trace: where it is in its bank sample and how it moves.
struct Voice {
  bool on = false;
  const EditableSample* sample = nullptr;
  itmodel::Range range;
  itmodel::Loops loops;
  double pos = 0, perTick = 0;   // in frames of the bank sample
  int dir = 1;
  bool keyOn = true;
  double amp = 1, fade = 1, fadeStep = 0;
  bool cutOnOff = true;          // no instrument: a note off is a cut

  // Moves on by `frames`, round the loop that holds it (the sustain loop while the key is down), or off the end of the stretch.
  void advance(double frames) {
    const itmodel::LoopInfo* loop = keyOn && loops.sus.active ? &loops.sus : loops.loop.active ? &loops.loop : nullptr;
    pos += dir * frames;
    if (!loop) {
      if (pos >= range.end || pos < range.start) on = false;
      return;
    }
    const double lo = loop->start, hi = loop->end, span = hi - lo;
    if (span < 1) { on = false; return; }
    if (!loop->pingpong) {
      if (pos >= hi) pos = lo + std::fmod(pos - lo, span);
      return;
    }
    for (int guard = 0; guard < 64 && (pos >= hi || pos < lo); guard++) {   // a ping-pong loop turns at its ends
      if (pos >= hi) { pos = 2 * hi - pos - 1; dir = -1; }
      else if (pos < lo) { pos = 2 * lo - pos; dir = 1; }
    }
  }

  float valueAt() const {
    const std::size_t i = static_cast<std::size_t>(std::clamp(pos, 0.0, static_cast<double>(sample->frames() - 1)));
    return sample->stereo() ? 0.5f * (sample->left[i] + sample->right[i]) : sample->left[i];
  }
};

}  // namespace

const EditableSample* WaveTraces::bank(const Document& doc, const std::string& id) {
  Bank& b = banks_[id];
  if (b.revision != doc.revision()) {
    b.revision = doc.revision();
    b.ok = false;
    const Json& samples = doc.project().samples;
    if (samples.is_object() && samples.contains(id)) {
      try { b.sample = readSample(samples[id]); b.ok = b.sample.frames() > 1; } catch (const std::exception&) { b.ok = false; }
    }
  }
  return b.ok ? &b.sample : nullptr;
}

const WaveTrace* WaveTraces::of(const Document& doc, const Engine& engine, const Lane& lane, const std::vector<std::vector<std::string>>& rows) {
  Entry& entry = lanes_[lane.id];
  if (entry.revision == doc.revision()) return entry.on ? &entry.trace : nullptr;
  entry.revision = doc.revision();
  entry.on = false;
  entry.trace.clear();

  const Project& project = doc.project();
  const Instrument* instrument = nullptr;
  for (const Instrument& i : project.instruments) if (i.id == lane.instrument) instrument = &i;
  if (!instrument) return nullptr;
  const GraphNode* node = nullptr;
  for (const GraphNode& n : instrument->graph.nodes)
    if (n.type == "itchan" && n.data.is_object() && n.data.contains("patternWave") && n.data["patternWave"].is_boolean() && n.data["patternWave"].get<bool>()) { node = &n; break; }
  if (!node) return nullptr;

  // the lane's columns the trace reads: the first note column, and the IT channel's Ins and Vol columns
  int noteColumn = -1, insColumn = -1, volColumn = -1;
  const std::vector<Column>& columns = engine.laneColumns(lane.id);
  for (std::size_t c = 0; c < columns.size(); c++) {
    const Column& col = columns[c];
    if (col.kind == ColumnKind::Note && col.target.empty() && noteColumn < 0) noteColumn = static_cast<int>(c);
    if (col.kind == ColumnKind::Param && col.node == node->id && col.param == "ins") insColumn = static_cast<int>(c);
    if (col.kind == ColumnKind::Param && col.node == node->id && col.param == "vcol") volColumn = static_cast<int>(c);
  }
  if (noteColumn < 0) return nullptr;
  entry.on = true;

  const Json& data = node->data;
  const std::vector<std::string> slots = sampleSlots(*instrument, node->id);
  const bool hasInstruments = data.contains("ins") && data["ins"].is_array() && !data["ins"].empty();
  const Song& song = project.song;
  const double secondsPerTick = 60.0 / std::max(1.0, song.bpm) / std::max(1, song.ticksPerBeat);
  const auto cellAt = [&](const std::vector<std::string>& cells, int c) -> std::string { return c >= 0 && c < static_cast<int>(cells.size()) ? cells[static_cast<std::size_t>(c)] : std::string(); };

  entry.trace.assign(rows.size() * kWaveSlices * 2, 0.0f);
  Voice voice;
  int ins = 0;
  for (std::size_t tick = 0; tick < rows.size(); tick++) {
    const std::vector<std::string>& cells = rows[tick];
    if (const auto value = hexOfCell(cellAt(cells, insColumn))) ins = *value;
    const std::optional<int> vol = hexOfCell(cellAt(cells, volColumn));
    const std::optional<int> note = noteOfCell(cellAt(cells, noteColumn));
    if (note && *note == -2) voice.on = false;
    else if (note && *note == -1) {
      if (voice.cutOnOff) voice.on = false;
      else voice.keyOn = false;
    } else if (note) {   // a new note: its slot by the instrument's map, else the Ins number
      const int itNote = *note - kMidiC0;
      int slot = ins, played = itNote;
      const Json* inst = nullptr;
      if (hasInstruments) {
        inst = ins >= 0 && ins < static_cast<int>(data["ins"].size()) && data["ins"][static_cast<std::size_t>(ins)].is_object() ? &data["ins"][static_cast<std::size_t>(ins)] : nullptr;
        slot = -1;
        if (inst && (*inst).contains("map") && (*inst)["map"].is_array() && itNote >= 0 && itNote < static_cast<int>((*inst)["map"].size()) && (*inst)["map"][static_cast<std::size_t>(itNote)].is_number())
          slot = static_cast<int>((*inst)["map"][static_cast<std::size_t>(itNote)].get<double>());
        if (inst && (*inst).contains("notes") && (*inst)["notes"].is_array() && itNote >= 0 && itNote < static_cast<int>((*inst)["notes"].size()) && (*inst)["notes"][static_cast<std::size_t>(itNote)].is_number())
          played = static_cast<int>((*inst)["notes"][static_cast<std::size_t>(itNote)].get<double>());
      }
      voice = Voice();
      const EditableSample* sample = slot >= 0 && slot < static_cast<int>(slots.size()) ? bank(doc, slots[static_cast<std::size_t>(slot)]) : nullptr;
      if (sample) {
        voice.on = true;
        voice.sample = sample;
        voice.range = itmodel::rangeOf(data, slot, sample->frames());
        voice.loops = itmodel::loopsOf(*sample, data, slot);
        voice.pos = voice.range.start;
        voice.perTick = sample->rate * std::pow(2.0, (played - kItC5) / 12.0) * secondsPerTick;
        voice.cutOnOff = inst == nullptr;
        voice.fadeStep = inst ? intAt(*inst, "fade", 0) * 64 / kFadeFull : 0;
      }
    }
    if (vol && *vol <= 64 && voice.on) voice.amp = *vol / 64.0;   // the Vol column's 0-64 set the note's volume (the rest are effects)
    if (!voice.on) continue;

    const double perSlice = voice.perTick / kWaveSlices;
    const int points = std::max(1, std::min(kPointsPerSlice, static_cast<int>(std::ceil(perSlice))));
    const float scaleBy = static_cast<float>(voice.amp * voice.fade);
    for (int s = 0; s < kWaveSlices && voice.on; s++) {
      float lo = voice.valueAt(), hi = lo;
      for (int p = 0; p < points && voice.on; p++) {
        voice.advance(perSlice / points);
        if (voice.on) { const float v = voice.valueAt(); lo = std::min(lo, v); hi = std::max(hi, v); }
      }
      const std::size_t at = (tick * kWaveSlices + static_cast<std::size_t>(s)) * 2;
      entry.trace[at] = lo * scaleBy;
      entry.trace[at + 1] = hi * scaleBy;
    }
    if (!voice.keyOn && voice.fadeStep > 0) {   // a released note fades out by its instrument's fadeout (none: it goes on)
      voice.fade -= voice.fadeStep;
      if (voice.fade <= 0) voice.on = false;
    }
  }
  return &entry.trace;
}

}  // namespace wax::app
