// Piano 3, part 2 of 3: what the bridge's force becomes on its way to the ears.
//
// The soundboard is linear, so it was simulated once (tools/piano3/board.py: a ribbed spruce plate and its two bridges) and is used here as
// responses: one for each of ten places along the bridges, to two microphones. On top come the bloom (the dense first reflections in the case,
// which let a note open up after the strike) and the air (a second of quiet ringing from case, frame and undamped strings).
// The board with its bloom is one bank of convolutions, shared by every key; the air is a second, fed with what the board gives.
#pragma once

#include <memory>
#include <vector>

#include "nodes/fft.h"

namespace wax::piano3 {

inline constexpr int kZones = 10, kWides = 3;
inline constexpr int kWideAt = kZones, kBoardInputs = kZones + kWides;

// Responses from every input to both ears. An empty one is silence.
struct Responses {
  std::vector<std::vector<float>> to[2];
};

// The responses for a sample rate, made the first time they are asked for (some tenths of a second) and shared from then on.
struct PianoResponses { Responses board, air; };
std::shared_ptr<const PianoResponses> pianoResponses(double sampleRate);

// Many inputs, two outputs, no added delay: the first 128 samples of each response are run directly, up to 2048 in blocks of 128 and the
// rest in blocks of 1024, whose work is spread over the time there is until they are due.
class ConvolutionBank {
public:
  explicit ConvolutionBank(const Responses& responses);

  // One sample: the inputs in, both ears out. `in` holds one number per input.
  void next(const float* in, float& left, float& right);

  void clear();   // forgets everything heard

private:
  static constexpr int kSmall = 128, kLarge = 1024, kSmallParts = 15, kLargeFrom = kSmall + kSmall * kSmallParts;

  struct Spectrum { std::vector<float> re, im; };
  // One size of block: the responses' and the inputs' spectra.
  struct Stage {
    int block = 0, parts = 0, at = 0;                          // `at`: which of the kept input spectra is the newest
    std::vector<Spectrum> response[2];                         // [input * parts + part]
    std::vector<Spectrum> heard;                               // [input * parts + age]
    std::vector<std::vector<double>> last;                     // the previous and the present block of each input
    Spectrum sum[2];
  };

  void setUp(Stage& stage, const Responses& responses, int block, int from, int parts);
  void take(Stage& stage, int input);                           // the spectrum of an input's newest block
  void multiply(Stage& stage, int input);                       // ... through its responses into the sums
  void give(Stage& stage, std::vector<float>* out);             // the sums back to sound
  void smallBlock();
  void largeStep(int step);

  int inputs_;
  std::vector<float> head_[2];                                  // the first samples of each response, reversed [input * kSmall]
  std::vector<float> recent_;                                   // the newest inputs, kept twice so a stretch is always in one piece
  std::vector<char> used_[2];                                   // whether an input reaches an ear at all
  int write_ = 0, count_ = 0, large_ = 0;
  Stage small_, big_;
  std::vector<float> smallOut_[2], bigOut_[2], bigNext_[2];
  std::vector<std::vector<float>> bigIn_;                       // the block of 1024 being filled, per input
  std::vector<double> workRe_, workIm_;
};

}  // namespace wax::piano3
