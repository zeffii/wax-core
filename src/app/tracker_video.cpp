#include "app/tracker_video.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "app/pattern_colour.h"
#include "seq/automation.h"
#include "seq/lane.h"
#include "imgui/imstb_truetype.h"

namespace wax::app {

namespace {

#include "app/font_plex_mono.inc"

struct Rgb {
  int r, g, b;
};

constexpr Rgb kBackground{8, 8, 10};
constexpr Rgb kText{200, 200, 205};
constexpr Rgb kDim{90, 90, 98};
constexpr Rgb kPlayBand{40, 16, 16};
constexpr Rgb kTrack{30, 30, 34};
constexpr Rgb kWaveWhite{232, 230, 222};

Rgb unpack(unsigned int packed) {
  return {static_cast<int>(packed & 255), static_cast<int>(packed >> 8 & 255), static_cast<int>(packed >> 16 & 255)};
}

// An RGB picture to draw on, with a clip rectangle.
struct Canvas {
  std::uint8_t* px = nullptr;
  int width = 0, height = 0;
  int clipX0 = 0, clipY0 = 0, clipX1 = 0, clipY1 = 0;

  void clipTo(int x0, int y0, int x1, int y1) {
    clipX0 = std::max(0, x0); clipY0 = std::max(0, y0); clipX1 = std::min(width, x1); clipY1 = std::min(height, y1);
  }
  void clipAll() { clipTo(0, 0, width, height); }

  void clear(Rgb colour) {
    for (int i = 0, n = width * height; i < n; i++) {
      px[3 * i] = static_cast<std::uint8_t>(colour.r);
      px[3 * i + 1] = static_cast<std::uint8_t>(colour.g);
      px[3 * i + 2] = static_cast<std::uint8_t>(colour.b);
    }
  }

  void blend(int x, int y, Rgb colour, int alpha) {
    std::uint8_t* p = px + 3 * (static_cast<std::ptrdiff_t>(y) * width + x);
    p[0] = static_cast<std::uint8_t>(p[0] + (colour.r - p[0]) * alpha / 255);
    p[1] = static_cast<std::uint8_t>(p[1] + (colour.g - p[1]) * alpha / 255);
    p[2] = static_cast<std::uint8_t>(p[2] + (colour.b - p[2]) * alpha / 255);
  }

  // A filled rectangle from (x0, y0) to (x1, y1), edges rounded to whole pixels.
  void rect(double x0, double y0, double x1, double y1, Rgb colour, int alpha) {
    const int left = std::max(clipX0, static_cast<int>(std::lround(x0))), right = std::min(clipX1, static_cast<int>(std::lround(x1)));
    const int top = std::max(clipY0, static_cast<int>(std::lround(y0))), bottom = std::min(clipY1, static_cast<int>(std::lround(y1)));
    for (int y = top; y < bottom; y++) for (int x = left; x < right; x++) blend(x, y, colour, alpha);
  }
};

// The embedded mono font at one size: ASCII glyphs rendered once, drawn by blending their coverage.
class Font {
public:
  explicit Font(float pixels) {
    stbtt_InitFont(&info_, kPlexMono, 0);
    const float scale = stbtt_ScaleForPixelHeight(&info_, pixels);
    int ascent = 0, descent = 0, gap = 0;
    stbtt_GetFontVMetrics(&info_, &ascent, &descent, &gap);
    ascent_ = static_cast<int>(std::lround(ascent * scale));
    height_ = static_cast<int>(std::lround((ascent - descent) * scale));
    int advance = 0, bearing = 0;
    stbtt_GetCodepointHMetrics(&info_, 'M', &advance, &bearing);
    advance_ = advance * scale;
    for (int c = 32; c < 127; c++) {
      Glyph& g = glyphs_[static_cast<std::size_t>(c - 32)];
      unsigned char* bitmap = stbtt_GetCodepointBitmap(&info_, scale, scale, c, &g.width, &g.height, &g.x, &g.y);
      if (bitmap) g.coverage.assign(bitmap, bitmap + g.width * g.height);
      stbtt_FreeBitmap(bitmap, nullptr);
    }
  }

  float advance() const { return advance_; }
  int height() const { return height_; }

  // Text with its top at `top`; one character per advance (the font is mono).
  void draw(Canvas& canvas, double left, double top, const std::string& text, Rgb colour, int alpha) const {
    const int baseline = static_cast<int>(std::lround(top)) + ascent_;
    for (std::size_t i = 0; i < text.size(); i++) {
      const unsigned char c = static_cast<unsigned char>(text[i]);
      if (c <= 32 || c >= 127) continue;
      const Glyph& g = glyphs_[static_cast<std::size_t>(c - 32)];
      const int x0 = static_cast<int>(std::lround(left + static_cast<double>(i) * advance_)) + g.x, y0 = baseline + g.y;
      for (int y = std::max(0, canvas.clipY0 - y0); y < g.height && y0 + y < canvas.clipY1; y++) {
        for (int x = std::max(0, canvas.clipX0 - x0); x < g.width && x0 + x < canvas.clipX1; x++) {
          const int cover = g.coverage[static_cast<std::size_t>(y * g.width + x)];
          if (cover) canvas.blend(x0 + x, y0 + y, colour, cover * alpha / 255);
        }
      }
    }
  }

  // A right-aligned variant: the text ends at `right`.
  void drawRight(Canvas& canvas, double right, double top, const std::string& text, Rgb colour, int alpha) const {
    draw(canvas, right - static_cast<double>(text.size()) * advance_, top, text, colour, alpha);
  }

private:
  struct Glyph {
    int width = 0, height = 0, x = 0, y = 0;
    std::vector<unsigned char> coverage;
  };
  stbtt_fontinfo info_{};
  std::array<Glyph, 95> glyphs_;
  int ascent_ = 0, height_ = 0;
  float advance_ = 0;
};

// How many characters a column's cells take.
int columnChars(const Column& column) {
  switch (column.kind) {
    case ColumnKind::Note: return column.rel ? 2 : 3;
    case ColumnKind::Vel: return 2;
    case ColumnKind::Trig: return 1;
    case ColumnKind::Cmd: return 6;
    case ColumnKind::Spacer: return 0;
    case ColumnKind::Param: return column.denom > 255 ? 4 : column.denom > 15 ? 2 : 1;
  }
  return 2;
}

// A lane laid out: which of its cells show, at which character each starts, and how wide the lane is.
struct LaneLayout {
  std::vector<std::size_t> cells;   // indices into the row's cells
  std::vector<int> at;              // the character each starts at
  std::vector<int> chars;           // and how many it takes
  int width = 0;                    // in characters
  int cellsWidth = 0;               // the cells alone (a sampled lane's wave strip follows them)
};

constexpr int kWaveChars = 8;       // a sampled lane's wave strip, beside its cells

LaneLayout layOut(const VideoLane& lane, bool notesOnly) {
  LaneLayout layout;
  int at = 0;
  for (std::size_t c = 0; c < lane.columns.size(); c++) {
    const Column& column = lane.columns[c];
    if (column.kind == ColumnKind::Spacer) continue;
    if (notesOnly && column.kind != ColumnKind::Note && column.kind != ColumnKind::Vel) continue;
    int chars = columnChars(column);
    for (const std::vector<std::string>& row : lane.rows) if (c < row.size()) chars = std::max(chars, static_cast<int>(row[c].size()));
    if (!layout.cells.empty()) at++;   // a space between cells
    layout.cells.push_back(c);
    layout.at.push_back(at);
    layout.chars.push_back(chars);
    at += chars;
  }
  layout.cellsWidth = at;
  layout.width = lane.sampled ? at + 1 + kWaveChars : at;
  return layout;
}

// How bright each tick of a lane is drawn: where the lane's Volume curve ("out.gain") is, along its own 0..1 scale. Outside the curve's anchors
// and in its gaps the level holds where the curve last was (as the sound does); before its first anchor it is where the curve starts.
// No curve (or one switched off): 1 throughout.
std::vector<float> volumeLevels(const Lane& lane, int length) {
  std::vector<float> level(static_cast<std::size_t>(std::max(0, length)), 1.0f);
  if (!lane.raw.is_object() || length < 2) return level;
  for (const Json& curve : lane.raw.value("curves", Json::array())) {
    if (!curve.is_object() || curve.value("target", std::string()) != "out.gain") continue;
    const std::vector<double> values = sampleCurve(curve, 0, length - 1, length);
    const auto first = std::find_if(values.begin(), values.end(), [](double x) { return !std::isnan(x); });
    if (first == values.end()) continue;
    double held = *first;
    for (std::size_t t = 0; t < values.size(); t++) {
      if (!std::isnan(values[t])) held = values[t];
      level[t] = static_cast<float>(std::clamp(held, 0.0, 1.0));
    }
    break;
  }
  return level;
}

}  // namespace

std::vector<VideoLane> videoLanes(const Project& project, const std::function<const std::vector<Column>&(const std::string& laneId)>& columnsOf) {
  std::vector<VideoLane> lanes;
  for (const Lane& lane : project.lanes) {
    if (lane.instrument == "master") continue;
    VideoLane shown;
    shown.name = lane.id;
    shown.instrument = lane.instrument;
    if (const Instrument* machine = project.findInstrument(lane.instrument))
      for (const GraphNode& node : machine->graph.nodes)
        if (node.type == "sampler" || node.type == "itchan" || node.type == "modchan" || node.type == "xmchan") shown.sampled = true;
    shown.columns = columnsOf(lane.id);
    if (shown.columns.empty()) continue;
    shown.rows = flattenLane(lane, project.song.length);
    const std::vector<RowOwner> owners = rowOwners(lane, project.song.length);
    shown.tint.assign(owners.size(), 0);
    for (std::size_t t = 0; t < owners.size(); t++)
      if (owners[t].pattern >= 0) shown.tint[t] = patternColour(lane.patterns[static_cast<std::size_t>(owners[t].pattern)], 255);
    shown.level = volumeLevels(lane, project.song.length);
    lanes.push_back(std::move(shown));
  }
  return lanes;
}

std::vector<std::string> sampledInstruments(const std::vector<VideoLane>& lanes) {
  std::vector<std::string> ids;
  for (const VideoLane& lane : lanes)
    if (lane.sampled && std::find(ids.begin(), ids.end(), lane.instrument) == ids.end()) ids.push_back(lane.instrument);
  return ids;
}

void attachWaves(std::vector<VideoLane>& lanes, std::map<std::string, std::vector<float>>& recorded, double sampleRate) {
  for (VideoLane& lane : lanes) {
    const auto found = recorded.find(lane.instrument);
    if (!lane.sampled || found == recorded.end()) continue;
    lane.wave = found->second;   // (a copy: two lanes may play the same machine)
    lane.waveRate = sampleRate;
  }
}

struct TrackerVideo::Impl {
  std::string title;
  double bpm = 120;
  int ticksPerBeat = 4, beatsPerBar = 4, length = 0;
  std::vector<VideoLane> lanes;
  std::vector<LaneLayout> layouts;
  std::vector<NoteRoll> rolls;
  std::vector<double> tickSeconds;
  int width = 0, height = 0;
  Font titleFont{34}, smallFont{22};
  std::unique_ptr<Font> cellFont;
  int rowHeight = 26;
  int rowStep = 1;       // show every this many rows
  double laneGap = 3;   // characters between lanes
  double firstLane = 0;  // where the first lane starts (pixels)

  std::vector<float> wavePeaks;   // per lane, its loudest sample (the wave is drawn to fill the lane)

  // The time at a song position (ticks, with a fraction): the inverse of tickAt.
  double secondsAt(double position) const {
    if (tickSeconds.empty()) return 0;
    const double clamped = std::max(0.0, position);
    const std::size_t t = std::min(static_cast<std::size_t>(clamped), tickSeconds.size() - 1);
    double span = 0;
    if (t + 1 < tickSeconds.size()) span = tickSeconds[t + 1] - tickSeconds[t];
    else if (t > 0) span = tickSeconds[t] - tickSeconds[t - 1];
    return tickSeconds[t] + (clamped - static_cast<double>(t)) * span;
  }

  // The song position at `seconds`, in ticks with a fraction (the playhead moves smoothly between rows).
  double tickAt(double seconds) const {
    if (tickSeconds.empty()) return 0;
    if (seconds <= tickSeconds.front()) return 0;
    const auto next = std::upper_bound(tickSeconds.begin(), tickSeconds.end(), seconds);
    const std::size_t t = static_cast<std::size_t>(next - tickSeconds.begin()) - 1;
    double span = 0;
    if (t + 1 < tickSeconds.size()) span = tickSeconds[t + 1] - tickSeconds[t];
    else if (t > 0) span = tickSeconds[t] - tickSeconds[t - 1];   // after the last row: on at the same pace
    const double fraction = span > 0 ? (seconds - tickSeconds[t]) / span : 0;
    return std::min(static_cast<double>(length) + 0.0, static_cast<double>(t) + fraction);
  }
};

TrackerVideo::TrackerVideo(const Project& project, std::vector<VideoLane> lanes, std::vector<double> tickSeconds, int width, int height, int rowStep)
    : impl_(std::make_unique<Impl>()) {
  Impl& v = *impl_;
  v.rowStep = std::clamp(rowStep, 1, 4);
  v.title = project.song.name;
  for (char& c : v.title) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  v.bpm = project.song.bpm;
  v.ticksPerBeat = std::max(1, project.song.ticksPerBeat);
  v.beatsPerBar = std::max(1, project.song.beatsPerBar);
  v.length = project.song.length;
  v.lanes = std::move(lanes);
  v.tickSeconds = std::move(tickSeconds);
  v.width = width;
  v.height = height;

  // The cells' size: as large as fits the lanes across (up to 22 px); when every column would need smaller than 17 px (too small to read on
  // a phone), only the notes and velocities show.
  const double room = width - 2 * 60 - 6 * v.smallFont.advance();   // margins, and the row numbers
  const auto charsAcross = [&](bool notesOnly) {
    v.layouts.clear();
    int chars = 0;
    for (const VideoLane& lane : v.lanes) { v.layouts.push_back(layOut(lane, notesOnly)); chars += v.layouts.back().width; }
    const std::size_t gaps = v.lanes.empty() ? 0 : v.lanes.size() - 1;
    return chars + v.laneGap * static_cast<double>(gaps);
  };
  constexpr double kAdvancePerPixel = 0.6;   // Plex Mono: a character is 0.6 of the size across
  double chars = charsAcross(false);
  if (chars * kAdvancePerPixel * 17 > room) chars = charsAcross(true);
  const float size = static_cast<float>(std::clamp(room / std::max(1.0, chars * kAdvancePerPixel), 11.0, 22.0));
  v.cellFont = std::make_unique<Font>(size);
  v.rowHeight = static_cast<int>(std::lround(size * 1.2));
  const double across = chars * v.cellFont->advance();
  v.firstLane = 60 + 6 * v.smallFont.advance() + std::max(0.0, (room - across) / 2);

  for (const VideoLane& lane : v.lanes) {
    float peak = 0;
    for (const float x : lane.wave) peak = std::max(peak, std::abs(x));
    v.wavePeaks.push_back(peak);
  }
  for (const VideoLane& lane : v.lanes) {
    NoteRolls once;
    v.rolls.push_back(once.of(lane.name, 0, lane.rows, lane.columns));
  }
}

TrackerVideo::~TrackerVideo() = default;

void TrackerVideo::draw(double seconds, std::uint8_t* rgb) {
  Impl& v = *impl_;
  Canvas canvas{rgb, v.width, v.height};
  canvas.clipAll();
  canvas.clear(kBackground);
  const double position = v.tickAt(seconds);
  const int tick = static_cast<int>(std::floor(position));

  // the header: the song's name, then where the song is (bar.beat, time, tempo), and a line for how far through it is
  const double margin = 60;
  v.titleFont.draw(canvas, margin, 34, v.title, kText, 255);
  const int beat = tick / v.ticksPerBeat;
  char where[96];
  std::snprintf(where, sizeof where, "%03d.%d   %d:%05.2f   %g BPM", beat / v.beatsPerBar + 1, beat % v.beatsPerBar + 1,
                static_cast<int>(seconds / 60), std::fmod(seconds, 60.0), v.bpm);
  v.smallFont.drawRight(canvas, v.width - margin, 42, where, kDim, 255);
  const double lineY = 92, through = v.length > 0 ? std::clamp(position / v.length, 0.0, 1.0) : 0;
  canvas.rect(margin, lineY, v.width - margin, lineY + 2, kTrack, 255);
  canvas.rect(margin, lineY, margin + (v.width - 2 * margin) * through, lineY + 2, kText, 255);

  // the rows: the playhead row fixed in the middle, the song moving up through it
  const double namesTop = 120, top = 160, bottom = v.height - 30;
  const double middle = std::round((top + bottom) / 2);
  const double rowHeight = v.rowHeight;
  const double ch = v.cellFont->advance();
  const double textDrop = (rowHeight - v.cellFont->height()) / 2;
  canvas.rect(0, middle - rowHeight / 2 - 1, v.width, middle + rowHeight / 2 + 1, kPlayBand, 255);
  canvas.clipTo(0, static_cast<int>(top), v.width, static_cast<int>(bottom));
  // (with a row step of 2 or more, one line of text stands for that many ticks: only every step-th row shows, and the rows move slower)
  const int step = v.rowStep;
  const auto positionAtY = [&](double y) { return position + (y - middle) / rowHeight * step; };
  const auto yAt = [&](double tickPosition) { return middle + (tickPosition - position) / step * rowHeight; };
  const int first = (static_cast<int>(std::floor(positionAtY(top))) / step - 1) * step;   // (a shown row: a multiple of the step)
  const int last = static_cast<int>(std::ceil(positionAtY(bottom))) + step;
  const int shownTick = tick / step * step;   // the shown row in the playhead band
  // row t is in the middle halfway through its time, so it is inside the playhead band for as long as it (and the rows it stands for) sound
  const auto rowTop = [&](int t) { return yAt(t); };
  const auto fade = [&](int t) { return std::max(40, 255 - static_cast<int>(std::abs((t + step / 2.0 - position) / step) * 9)); };

  // row numbers in hex, the first of each beat brighter
  const bool longSong = v.length > 0xFFF;
  for (int t = std::max(0, first); t <= last && t < v.length; t += step) {
    char number[8];
    std::snprintf(number, sizeof number, longSong ? "%04X" : "%03X", t);
    v.cellFont->draw(canvas, margin, rowTop(t) + textDrop, number, t % v.ticksPerBeat == 0 ? kText : kDim, fade(t));
  }

  double laneX = v.firstLane;
  for (std::size_t i = 0; i < v.lanes.size(); i++) {
    const VideoLane& lane = v.lanes[i];
    // the lane's Volume curve dims its rows (never quite out: a silent stretch still shows faintly)
    const auto brightness = [&lane](int t, int alpha) {
      const float level = t >= 0 && t < static_cast<int>(lane.level.size()) ? lane.level[static_cast<std::size_t>(t)] : 1.0f;
      return static_cast<int>(std::lround(alpha * (0.12f + 0.88f * level)));
    };
    const LaneLayout& layout = v.layouts[i];
    const NoteRoll& roll = v.rolls[i];
    const double laneWidth = layout.width * ch;
    // its name, in the colour of the pattern under the playhead
    canvas.clipAll();
    const unsigned int nowTint = tick >= 0 && tick < static_cast<int>(lane.tint.size()) ? lane.tint[static_cast<std::size_t>(tick)] : 0;
    const std::size_t nameChars = static_cast<std::size_t>(std::max(1.0, laneWidth / v.smallFont.advance()));
    v.smallFont.draw(canvas, laneX, namesTop, lane.name.substr(0, nameChars), nowTint ? unpack(nowTint) : kDim, brightness(std::clamp(tick, 0, v.length - 1), 255));
    canvas.clipTo(static_cast<int>(laneX) - 2, static_cast<int>(top), static_cast<int>(laneX + laneWidth) + 2, static_cast<int>(bottom));

    // a sampled lane's sound, running down the rows as they do: across each line of pixels, the lowest and highest the wave went in that
    // line's stretch of time, centred in the lane and scaled to the lane's loudest
    if (!lane.wave.empty() && v.wavePeaks[i] > 0) {
      const double stripLeft = laneX + (layout.cellsWidth + 1) * ch, half = kWaveChars * ch / 2;
      const double centre = stripLeft + half, scale = half / v.wavePeaks[i];
      canvas.rect(centre, top, centre + 1, bottom, kTrack, 255);   // the strip's zero line
      // off-white, leaning a little towards the colour of the pattern on that row
      const auto waveColour = [&lane](int t) {
        const unsigned int packed = t >= 0 && t < static_cast<int>(lane.tint.size()) ? lane.tint[static_cast<std::size_t>(t)] : 0;
        const Rgb tint = packed ? unpack(packed) : kWaveWhite;
        return Rgb{(3 * kWaveWhite.r + tint.r) / 4, (3 * kWaveWhite.g + tint.g) / 4, (3 * kWaveWhite.b + tint.b) / 4};
      };
      // only the outline: each edge joined to where it was on the line of pixels above
      double lastLow = centre, lastHigh = centre;
      for (int y = static_cast<int>(top); y < static_cast<int>(bottom); y++) {
        const double from = v.secondsAt(positionAtY(y)), to = v.secondsAt(positionAtY(y + 1));
        const auto a = static_cast<std::ptrdiff_t>(from * lane.waveRate), b = static_cast<std::ptrdiff_t>(to * lane.waveRate);
        float low = 0, high = 0;
        if (b > 0 && a < static_cast<std::ptrdiff_t>(lane.wave.size())) {
          for (std::ptrdiff_t k = std::max<std::ptrdiff_t>(0, a); k <= std::min<std::ptrdiff_t>(b, static_cast<std::ptrdiff_t>(lane.wave.size()) - 1); k++) {
            low = std::min(low, lane.wave[static_cast<std::size_t>(k)]);
            high = std::max(high, lane.wave[static_cast<std::size_t>(k)]);
          }
        }
        const double xLow = std::round(centre + low * scale), xHigh = std::round(centre + high * scale);
        if (xHigh - xLow >= 1 || lastHigh - lastLow >= 1) {
          const int t = static_cast<int>(std::floor(positionAtY(y)));
          const int alpha = brightness(t, 210);
          const Rgb colour = waveColour(t);
          canvas.rect(std::min(xLow, lastLow), y, std::max(xLow, lastLow) + 1, y + 1, colour, alpha);
          canvas.rect(std::min(xHigh, lastHigh), y, std::max(xHigh, lastHigh) + 1, y + 1, colour, alpha);
        }
        lastLow = xLow;
        lastHigh = xHigh;
      }
    }

    // the piano roll behind: a bar per sounding note, pitch across the lane, its first row capped
    if (roll.high > roll.low) {
      const double key = layout.cellsWidth * ch / (roll.high - roll.low + 1);
      for (int t = std::max(0, first); t <= last && t < static_cast<int>(lane.rows.size()); t++) {
        const Rgb colour = lane.tint[static_cast<std::size_t>(t)] ? unpack(lane.tint[static_cast<std::size_t>(t)]) : kText;
        for (int voice = 0; voice < NoteRoll::kVoices; voice++) {
          const std::size_t at = (static_cast<std::size_t>(t) * NoteRoll::kVoices + static_cast<std::size_t>(voice)) * 2;
          const int note = static_cast<int>(roll.notes[at]);
          if (note < 0) continue;
          const double x = laneX + (note - roll.low) * key, y = yAt(t), below = yAt(t + 1);   // (every tick, shown row or not)
          canvas.rect(x, y, x + std::max(2.0, key - 1), below, colour, brightness(t, 60));
          if (roll.notes[at + 1] > 0) canvas.rect(x, y, x + std::max(2.0, key - 1), y + std::min(3.0, std::max(2.0, below - y)), colour, brightness(t, 200));
        }
      }
    }

    // between shown rows (a row step of 2 or more): a note off or cut on a hidden row is a 2 px line across its note cell, on the edge below
    // the shown row it falls in (in its time it would cross that row's text)
    if (step > 1) {
      for (int t = std::max(0, first); t <= last && t < static_cast<int>(lane.rows.size()); t++) {
        if (t % step == 0) continue;
        const std::vector<std::string>& cells = lane.rows[static_cast<std::size_t>(t)];
        for (std::size_t k = 0; k < layout.cells.size(); k++) {
          const std::size_t c = layout.cells[k];
          if (c >= cells.size() || lane.columns[c].kind != ColumnKind::Note || (cells[c] != "===" && cells[c] != "^^^")) continue;
          const double x = laneX + layout.at[k] * ch, y = std::round(yAt(t / step * step + step)) - 1;
          canvas.rect(x, y, x + layout.chars[k] * ch, y + 2, kText, brightness(t, fade(t)));
        }
      }
    }

    // the cells: the playhead row in the pattern's colour, the rest fading with distance
    for (int t = std::max(0, first); t <= last && t < static_cast<int>(lane.rows.size()); t += step) {
      const std::vector<std::string>& cells = lane.rows[static_cast<std::size_t>(t)];
      if (cells.empty()) continue;
      const Rgb colour = t == shownTick && lane.tint[static_cast<std::size_t>(t)] ? unpack(lane.tint[static_cast<std::size_t>(t)]) : kText;
      const double y = rowTop(t) + textDrop;
      for (std::size_t k = 0; k < layout.cells.size(); k++) {
        const std::size_t c = layout.cells[k];
        const std::string text = c < cells.size() ? cells[c] : std::string(static_cast<std::size_t>(layout.chars[k]), '.');
        v.cellFont->draw(canvas, laneX + layout.at[k] * ch, y, text, colour, brightness(t, fade(t)));
      }
    }
    laneX += laneWidth + v.laneGap * ch;
  }
  canvas.clipAll();
}

}  // namespace wax::app
