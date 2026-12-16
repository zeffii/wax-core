// A song as a video file for posting on X (Twitter): the sound under a black picture, in the most that X takes.
//   picture  1920x1080, 30 frames a second, H.264 High profile, progressive, closed GOP, 4:2:0, all black
//   sound    AAC-LC stereo at 192 kbps (the most Windows' own AAC encoder makes), 44.1 or 48 kHz
// Written with Windows' Media Foundation, so nothing extra is installed; elsewhere it says it cannot.
// X takes up to 2 minutes 20 seconds from accounts without a subscription: a longer song is still written whole.
#pragma once

#include <string>

#include "io/wav.h"

namespace wax {

// Throws std::runtime_error when the file cannot be written (or on a system without Media Foundation).
void writeBlackMp4(const std::string& path, const StereoAudio& audio);

// Whether this build can write one (Windows).
bool canWriteMp4();

}  // namespace wax
