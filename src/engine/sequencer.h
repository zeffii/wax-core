// Plays the song: splits each block at tick boundaries so events land on the exact sample, writes parameter columns
// into the parameter block, and sends note events to the lanes' instruments.
// Port of webtracker src/audio/sequencer.js.
//
// Not ported yet: the messages a preset sends to nodes.
#pragma once

#include <cstdint>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "engine/limiter.h"
#include "engine/runtime.h"
#include "nodeseq/nodeseq.h"
#include "seq/lane.h"

namespace wax {

// What the sequencer needs of the song. The tempo in the header is where the song starts; after that the master
// lane's cells move the tempo parameters, which are read every tick.
struct SongSettings {
  double bpm = 120;
  int ticksPerBeat = 4;
  int length = 16;
  double swing = 0.5;
  int beatsPerBar = 4;
  MasterSlots master;   // not present: the song's own tempo is used
};

class Sequencer {
public:
  Sequencer(double sampleRate, GraphRuntime& runtime, int maxBlock = 512);
  ~Sequencer();

  void setSong(const SongSettings& song);
  // The tempo the song starts at each time it plays follows the header's values as they are edited (the master tempo node's bpm,
  // swing and ticks per beat); a parameter that is not one of those is ignored. Any thread.
  void setStartParam(int slot, double value);
  void setLane(const PreparedLane& lane);
  // The same in two steps, so a lane can be edited while the song plays. buildLane does the slow part (any thread, touches
  // nothing that plays). installLane swaps it in at the start of a block (audio thread) and hands back the lane it replaced,
  // which the caller should destroy somewhere else; its notes keep sounding and their note-offs still find them.
  std::shared_ptr<void> buildLane(const PreparedLane& lane);
  std::shared_ptr<void> installLane(std::shared_ptr<void> built);
  // The graph of the Node Sequencer (the song's `nodeseq`), with what its names mean on this machine.
  void setNodeseq(const Json& graph, const nodeseq::Resolve& resolve);
  const nodeseq::NodeSeq& nodeseq() const { return nodeseq_; }

  // From a tick. With `once`, the song is played one time: when its last row has had its full length the sequencer
  // stops (every note is released) instead of starting again from the top.
  void play(int from = 0, bool once = false);
  // The song loop (audio thread reads it each tick): ticks start to end, end not included; end <= start: no loop, the whole song plays round.
  void setLength(int ticks) { length_.store(ticks, std::memory_order_relaxed); }   // the song's length in ticks (live: inserting silence)
  void setLoop(int start, int end) { loopStart_.store(start, std::memory_order_relaxed); loopEnd_.store(end, std::memory_order_relaxed); }
  // Plays one row once without starting the song: every lane's events at that tick fire together and what they started is let go a beat later. Does nothing while the song plays.
  void row(int tick);
  void stop();

  // Fills left and right with n samples (n is at most maxBlock).
  void process(float* left, float* right, int n);

  bool playing() const { return playing_; }
  int tick() const { return tick_; }
  // While set, every tick that fires adds the sample it fires at (counted from the first process call) to `log` (for a video of the song).
  void logTicks(std::vector<double>* log) { tickLog_ = log; }
  // The tick being heard (audio thread): with delay compensation on, what is heard is the slowest chain late, so this is where the
  // sound is, not where the song is (as the web's transport). Without it, the same as tick().
  int heardTick();

private:
  struct CommandTable;
  struct LaneState;
  struct Tempo {
    double bpm;
    double swing;
    int tpb;
  };

  Tempo tempo() const;
  void resetTempo();
  void fireTick();
  void playRow(LaneState& lane);
  void release(LaneState& lane, int noteColumn, bool implied = false);
  void allOff(LaneState& lane);
  void releaseAll();
  void restoreAmp(LaneState& lane);
  void handOverCurves(const LaneState& old, LaneState& fresh);
  void applyCurves(int span);
  void writeParam(int slot, double min, double max, bool log, double x);
  void touch(int slot);
  static std::size_t liveStart(const codelane::Events& live, int tick);
  void playLive(LaneState& lane, double upTo);
  double liveSpan();
  double elapsedInTick() const;
  std::size_t liveCursor(const codelane::Events& live) const;
  void letGo(const std::string& machine, int note, int count);
  void handOverHeld(const LaneState& old, LaneState& fresh);
  void leaveTick();

  double sampleRate_;
  GraphRuntime& runtime_;
  float* params_;
  Limiter limiter_;
  // the Node Sequencer runs on the same clock, subdividing each tick (the swing of a tick carries into its subticks)
  nodeseq::NodeSeq nodeseq_;
  int subIdx_ = 0;
  double subLen_ = 0, subCountdown_ = 0;
  std::vector<float> scratchLeft_, scratchRight_;

  SongSettings song_;
  bool songSet_ = false;
  // where the tempo starts when the song plays (the master tempo node's units: swing in percent)
  std::atomic<float> startBpm_{120}, startSwing_{50}, startTpb_{4};
  std::vector<std::shared_ptr<LaneState>> lanes_;   // in the order they were first set
  int nextColumnKey_ = 0;
  bool midSong_ = false;   // a tick has been played since the song was started, so the next one follows it
  int sounding_ = 0;       // the tick now sounding (fireTick has moved tick_ on to the next one)
  bool hasLive_ = false;   // some lane is a code lane

  int tick_ = 0;
  double songPos_ = 0;     // where the song is, in ticks and fractions of one
  double countdown_ = 0;   // samples until the next tick
  double tickLen_ = 0;     // samples in the tick now sounding (swing makes them differ)
  bool playing_ = false;
  bool once_ = false;
  double preview_ = 0;     // samples left of a single played row, after which what it started is let go
  std::atomic<int> loopStart_{0}, loopEnd_{0};
  std::atomic<int> length_{16};
  bool wrapped_ = false;   // once: the last row has fired
  std::vector<double>* tickLog_ = nullptr;
  double samplesOut_ = 0;   // samples processed so far (for the tick log)
  bool gainSet_ = false;
  double gain_ = 1;        // the master volume the last span ended on
};

}  // namespace wax
