// Recording the sound card's output: everything the computer is playing (other programs too), taken back as it goes to the default output
// device. Windows only (WASAPI loopback); elsewhere start() says it can't. The captured frames go into a Recorder, as Wax's own output does.
#pragma once

#include <memory>
#include <string>

#include "live/recorder.h"

namespace wax {

class Loopback {
public:
  Loopback();
  ~Loopback();
  Loopback(const Loopback&) = delete;
  Loopback& operator=(const Loopback&) = delete;

  // Opens the default output device for capture at `sampleRate` (converted if the device runs at another) and starts recording into
  // recorder(). False, with error() saying why, when it can't.
  bool start(double sampleRate);
  Recorder& recorder() { return recorder_; }
  const std::string& error() const { return error_; }

  struct Impl;   // (public only so the capture callback can name it)

private:
  std::unique_ptr<Impl> impl_;
  Recorder recorder_;
  std::string error_;
};

}  // namespace wax
