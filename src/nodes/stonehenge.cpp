#include "nodes/stonehenge.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "nodes/shared_dsp.h"

namespace wax {
namespace {

#include "nodes/stonehenge_data.inc"

constexpr double kDataRate = 48000;
constexpr int kReach = 16;   // samples the interpolation looks at on each side

// The data at a fractional position: windowed-sinc interpolation. (The data holds nothing above 20.5 kHz, so 44.1 kHz needs no filter.)
double valueAt(const std::int16_t* data, double position) {
  const int whole = static_cast<int>(std::floor(position));
  const double fraction = position - whole;
  if (fraction < 1e-9) return whole < kStonehengeFrames ? data[whole] : 0.0;
  const double wave = std::sin(kPi * fraction) / kPi;   // the sinc's sine is the same for every tap but for its sign
  double sum = 0;
  for (int k = 1 - kReach; k <= kReach; k++) {
    const int at = whole + k;
    if (at < 0 || at >= kStonehengeFrames) continue;
    const double away = fraction - k, across = away / kReach, window = (1 - across * across) * (1 - across * across);
    sum += data[at] * (k % 2 ? -wave : wave) / away * window;
  }
  return sum;
}

}  // namespace

std::shared_ptr<const SampleMessage> makeStonehenge(double sampleRate, RoomSource source) {
  auto message = std::make_shared<SampleMessage>();
  message->rate = sampleRate;
  const std::size_t length = static_cast<std::size_t>(kStonehengeFrames * sampleRate / kDataRate);
  const double step = kDataRate / sampleRate;
  std::vector<float>* ears[2] = {&message->data, &message->right};
  for (int ear = 0; ear < 2; ear++) {
    ears[ear]->resize(length);
    for (std::size_t i = 0; i < length; i++)
      (*ears[ear])[i] = static_cast<float>(valueAt(kStonehenge[static_cast<std::size_t>(source)][ear], static_cast<double>(i) * step) / 32768);
  }
  return message;
}

}  // namespace wax
