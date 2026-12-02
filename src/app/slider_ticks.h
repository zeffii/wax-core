// Song ticks on time and rate sliders, as the web's src/graph/ticks.js. A parameter in ms or s is a time, and a few in Hz are rates
// (an LFO's speed, not a filter's frequency), so each can be read as a number of ticks at the song's tempo, and drawn with a faint
// line wherever a tick falls. A linear slider has a line at every tick; a log slider bunches the ticks at the short end, so it marks
// the halves of a tick and the powers of two of ticks instead. The beat (every ticks-per-beat) is marked stronger.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace wax::app {

enum class TimeKind { None, Ms, S, Hz };

// What a parameter can be read as in ticks: a time in ms or s, a rate in Hz, or nothing.
TimeKind timeKind(const std::string& nodeType, const std::string& param);
double toTicks(TimeKind kind, double value, double tickMs);
double fromTicks(TimeKind kind, double ticks, double tickMs);

struct TickMark {
  double pos = 0;     // on the slider, 0 to 1
  double value = 0;   // the parameter's value there
  double ticks = 0;
  bool beat = false;  // a whole beat
};

// The lines for one slider in slider order, no two closer than `gap` pixels. `toPos` is the slider's own mapping (0 to 1).
std::vector<TickMark> tickMarks(TimeKind kind, double min, double max, bool log, const std::function<double(double)>& toPos, double tickMs,
                                int perBeat, float width, float gap = 4);

// The mark a drag at `pos` snaps to, or none when no line is within `px` pixels.
std::optional<TickMark> snapTo(const std::vector<TickMark>& marks, double pos, float width, float px = 4);

// "3.02t": the value in ticks, short enough for a slider ("" when it is not finite).
std::string tickText(double ticks);

}  // namespace wax::app
