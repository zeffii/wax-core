// A song as a video file for posting on X (Twitter): the sound under a picture (black, or drawn frame by frame), in the most that X takes.
//   picture  1920x1080, 30 frames a second, H.264 High profile, progressive, 4:2:0 (BT.709)
//   sound    AAC-LC stereo at 192 kbps (the most Windows' own AAC encoder makes), 44.1 or 48 kHz
// Written with Windows' Media Foundation, so nothing extra is installed; elsewhere it says it cannot.
// X takes up to 2 minutes 20 seconds from accounts without a subscription: a longer song is still written whole.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "io/wav.h"

namespace wax {

constexpr int kMp4Width = 1920, kMp4Height = 1080, kMp4Fps = 30;

// Draws the frame shown at `seconds` into `rgb`: kMp4Width * kMp4Height pixels, three bytes each (red, green, blue), top row first.
using Mp4Picture = std::function<void(double seconds, std::uint8_t* rgb)>;

// Throws std::runtime_error when the file cannot be written (or on a system without Media Foundation). No picture: all black.
void writeMp4(const std::string& path, const StereoAudio& audio, const Mp4Picture& picture = {});

// The frame as the encoder takes it: NV12 (a plane of luma, then a half-size plane of interleaved Cb Cr), BT.709 limited range.
void rgbToNv12(const std::uint8_t* rgb, int width, int height, std::uint8_t* nv12);

// Whether this build can write one (Windows).
bool canWriteMp4();

}  // namespace wax
