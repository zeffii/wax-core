#include "live/loopback.h"

#include "miniaudio/miniaudio.h"

namespace wax {

struct Loopback::Impl {
  ma_context context{};
  ma_device device{};
  bool contextUp = false, deviceUp = false;
  Recorder* recorder = nullptr;
};

#ifdef _WIN32
namespace {

void onCapture(ma_device* device, void*, const void* input, ma_uint32 frames) {
  auto* impl = static_cast<Loopback::Impl*>(device->pUserData);
  if (input) impl->recorder->capture(static_cast<const float*>(input), static_cast<int>(frames));
}

}  // namespace
#endif

Loopback::Loopback() : impl_(std::make_unique<Impl>()) { impl_->recorder = &recorder_; }

Loopback::~Loopback() {
  if (impl_->deviceUp) ma_device_uninit(&impl_->device);
  if (impl_->contextUp) ma_context_uninit(&impl_->context);
}

bool Loopback::start(double sampleRate) {
#ifdef _WIN32
  ma_backend wasapi[] = {ma_backend_wasapi};   // loopback is WASAPI's
  if (ma_context_init(wasapi, 1, nullptr, &impl_->context) != MA_SUCCESS) { error_ = "The sound card couldn't be opened for recording."; return false; }
  impl_->contextUp = true;
  ma_device_config config = ma_device_config_init(ma_device_type_loopback);
  config.capture.format = ma_format_f32;
  config.capture.channels = 2;
  config.sampleRate = static_cast<ma_uint32>(sampleRate);
  config.dataCallback = onCapture;
  config.pUserData = impl_.get();
  if (ma_device_init(&impl_->context, &config, &impl_->device) != MA_SUCCESS) { error_ = "The sound card's output couldn't be opened for recording."; return false; }
  impl_->deviceUp = true;
  recorder_.start();
  if (ma_device_start(&impl_->device) != MA_SUCCESS) { recorder_.stop(); error_ = "The sound card's output couldn't be started for recording."; return false; }
  return true;
#else
  (void)sampleRate;
  error_ = "Recording the sound card's output needs Windows.";
  return false;
#endif
}

}  // namespace wax
