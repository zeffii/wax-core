#include "io/mp4_export.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

namespace wax {

void rgbToNv12(const std::uint8_t* rgb, int width, int height, std::uint8_t* nv12) {
  // BT.709, studio range (Y 16-235, Cb Cr 16-240), in 16.16 fixed point
  const auto luma = [](int r, int g, int b) { return static_cast<std::uint8_t>((11966 * r + 40254 * g + 4064 * b + (16 << 16) + 32768) >> 16); };
  std::uint8_t* y = nv12;
  for (int i = 0, n = width * height; i < n; i++) y[i] = luma(rgb[3 * i], rgb[3 * i + 1], rgb[3 * i + 2]);
  std::uint8_t* uv = nv12 + static_cast<std::ptrdiff_t>(width) * height;
  for (int row = 0; row < height / 2; row++) {
    for (int col = 0; col < width / 2; col++) {
      int r = 0, g = 0, b = 0;   // the average of the 2x2 block
      for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++) {
        const std::uint8_t* p = rgb + 3 * ((2 * row + dy) * width + 2 * col + dx);
        r += p[0]; g += p[1]; b += p[2];
      }
      const int cb = (-6596 * r - 22189 * g + 28785 * b + (128 << 18) + (1 << 17)) >> 18;
      const int cr = (28785 * r - 26145 * g - 2640 * b + (128 << 18) + (1 << 17)) >> 18;
      uv[2 * col] = static_cast<std::uint8_t>(std::clamp(cb, 16, 240));
      uv[2 * col + 1] = static_cast<std::uint8_t>(std::clamp(cr, 16, 240));
    }
    uv += width;
  }
}

}  // namespace wax

#ifdef _WIN32

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX   // (windows.h would make min and max macros, which break std::max)
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>

#ifdef _MSC_VER
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#endif

namespace wax {

namespace {

constexpr UINT32 kWidth = kMp4Width, kHeight = kMp4Height, kFps = kMp4Fps;
constexpr UINT32 kVideoBitrate = 5'000'000;           // X asks for at least 5000 kbps
constexpr UINT32 kAudioBytesPerSecond = 24000;        // 192 kbps, the most the encoder offers
constexpr LONGLONG kSecond = 10'000'000;              // Media Foundation counts time in 100 ns units
constexpr UINT32 kAudioChunk = 4096;                  // frames of sound per sample handed to the writer

// Releases a COM object when it goes out of scope.
template <class T>
struct Com {
  T* p = nullptr;
  ~Com() { if (p) p->Release(); }
  T** put() { return &p; }
  T* operator->() const { return p; }
  operator T*() const { return p; }
};

void check(HRESULT hr, const char* what) {
  if (FAILED(hr)) {
    char text[160];
    std::snprintf(text, sizeof text, "MP4 export: %s failed (0x%08lX)", what, static_cast<unsigned long>(hr));
    throw std::runtime_error(text);
  }
}

// Media Foundation started (and COM on this thread) for as long as it lives.
struct MediaFoundation {
  bool comStarted = false;
  MediaFoundation() {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    comStarted = SUCCEEDED(co);
    check(MFStartup(MF_VERSION, MFSTARTUP_FULL), "starting Media Foundation");
  }
  ~MediaFoundation() {
    MFShutdown();
    if (comStarted) CoUninitialize();
  }
};

std::wstring widen(const std::string& utf8) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
  std::wstring out(static_cast<std::size_t>(std::max(0, n)), L'\0');
  if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, out.data(), n);
  if (!out.empty() && out.back() == L'\0') out.pop_back();
  return out;
}

// A sample holding a copy of `bytes`, at `time` for `duration` (100 ns units).
void writeSample(IMFSinkWriter* writer, DWORD stream, const void* bytes, DWORD size, LONGLONG time, LONGLONG duration) {
  Com<IMFMediaBuffer> buffer;
  check(MFCreateMemoryBuffer(size, buffer.put()), "making a buffer");
  BYTE* data = nullptr;
  check(buffer->Lock(&data, nullptr, nullptr), "locking a buffer");
  std::memcpy(data, bytes, size);
  buffer->Unlock();
  check(buffer->SetCurrentLength(size), "sizing a buffer");
  Com<IMFSample> sample;
  check(MFCreateSample(sample.put()), "making a sample");
  check(sample->AddBuffer(buffer), "filling a sample");
  check(sample->SetSampleTime(time), "timing a sample");
  check(sample->SetSampleDuration(duration), "timing a sample");
  check(writer->WriteSample(stream, sample), "writing a sample");
}

}  // namespace

bool canWriteMp4() { return true; }

void writeMp4(const std::string& path, const StereoAudio& audio, const Mp4Picture& picture) {
  const UINT32 rate = audio.sampleRate == 48000 ? 48000 : 44100;   // (the AAC encoder takes these two)
  if (static_cast<UINT32>(audio.sampleRate) != rate) throw std::runtime_error("MP4 export: the sound must be at 44.1 or 48 kHz");
  MediaFoundation mf;

  Com<IMFAttributes> settings;
  check(MFCreateAttributes(settings.put(), 2), "making the writer settings");
  settings->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
  settings->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
  Com<IMFSinkWriter> writer;
  const std::wstring file = widen(path);
  check(MFCreateSinkWriterFromURL(file.c_str(), nullptr, settings, writer.put()), "opening the file");

  // the picture: H.264 out, NV12 (black) in
  DWORD video = 0;
  {
    Com<IMFMediaType> out;
    check(MFCreateMediaType(out.put()), "the video type");
    out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    out->SetUINT32(MF_MT_AVG_BITRATE, kVideoBitrate);
    out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    MFSetAttributeSize(out, MF_MT_FRAME_SIZE, kWidth, kHeight);
    MFSetAttributeRatio(out, MF_MT_FRAME_RATE, kFps, 1);
    MFSetAttributeRatio(out, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    out->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    out->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    check(writer->AddStream(out, &video), "adding the video stream");
    Com<IMFMediaType> in;
    check(MFCreateMediaType(in.put()), "the picture type");
    in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(in, MF_MT_FRAME_SIZE, kWidth, kHeight);
    MFSetAttributeRatio(in, MF_MT_FRAME_RATE, kFps, 1);
    MFSetAttributeRatio(in, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    in->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    in->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    check(writer->SetInputMediaType(video, in, nullptr), "setting the picture type");
  }
  // the sound: AAC-LC out, 16-bit PCM in
  DWORD sound = 0;
  {
    Com<IMFMediaType> out;
    check(MFCreateMediaType(out.put()), "the audio type");
    out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    out->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
    out->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    out->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
    out->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    out->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kAudioBytesPerSecond);
    out->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0);
    out->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);   // AAC-LC
    check(writer->AddStream(out, &sound), "adding the audio stream");
    Com<IMFMediaType> in;
    check(MFCreateMediaType(in.put()), "the sound type");
    in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    in->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    in->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    in->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
    in->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    in->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    in->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * 4);
    check(writer->SetInputMediaType(sound, in, nullptr), "setting the sound type");
  }
  check(writer->BeginWriting(), "starting to write");

  // the frame handed to the encoder: black (Y at 16, U and V at 128) unless there is a picture to draw
  std::vector<BYTE> frame(static_cast<std::size_t>(kWidth) * kHeight * 3 / 2, 128);
  std::fill(frame.begin(), frame.begin() + static_cast<std::ptrdiff_t>(kWidth) * kHeight, static_cast<BYTE>(16));
  std::vector<std::uint8_t> rgb(picture ? static_cast<std::size_t>(kWidth) * kHeight * 3 : 0);

  const std::size_t frames = audio.frames();
  const LONGLONG length = static_cast<LONGLONG>(frames) * kSecond / rate;
  const LONGLONG frameTime = kSecond / kFps;
  std::vector<std::int16_t> pcm(static_cast<std::size_t>(kAudioChunk) * 2);
  std::size_t at = 0;   // the next frame of sound
  LONGLONG nextPicture = 0;
  // sound and pictures interleaved by time, so the writer holds little of either
  while (at < frames || nextPicture < length) {
    const LONGLONG soundTime = static_cast<LONGLONG>(at) * kSecond / rate;
    if (at < frames && (soundTime <= nextPicture || nextPicture >= length)) {
      const std::size_t n = std::min<std::size_t>(kAudioChunk, frames - at);
      for (std::size_t i = 0; i < n; i++) {
        const auto toShort = [](float x) { return static_cast<std::int16_t>(std::lround(std::clamp(x, -1.0f, 1.0f) * 32767.0f)); };
        pcm[2 * i] = toShort(audio.left[at + i]);
        pcm[2 * i + 1] = toShort(audio.right[at + i]);
      }
      const LONGLONG end = static_cast<LONGLONG>(at + n) * kSecond / rate;
      writeSample(writer, sound, pcm.data(), static_cast<DWORD>(n * 4), soundTime, end - soundTime);
      at += n;
    } else {
      if (picture) {
        picture(static_cast<double>(nextPicture) / kSecond, rgb.data());
        rgbToNv12(rgb.data(), kWidth, kHeight, frame.data());
      }
      writeSample(writer, video, frame.data(), static_cast<DWORD>(frame.size()), nextPicture, frameTime);
      nextPicture += frameTime;
    }
  }
  check(writer->Finalize(), "finishing the file");
}

}  // namespace wax

#else

namespace wax {

bool canWriteMp4() { return false; }

void writeMp4(const std::string&, const StereoAudio&, const Mp4Picture&) {
  throw std::runtime_error("MP4 export uses Windows' own encoders: not available on this system");
}

}  // namespace wax

#endif
