#pragma once

#include <SDL3/SDL.h>
#include <climits>

namespace app_audio {
// Each effect has its own reusable stream. Replaying restarts the sound
// instead of queuing delayed sounds behind previous activations.
class SoundEffect {
public:
  SoundEffect() = default;
  ~SoundEffect() { reset(); }
  SoundEffect(const SoundEffect &) = delete;
  SoundEffect &operator=(const SoundEffect &) = delete;

  bool load(const char *path) {
    reset();
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
      return false;
    initialized_ = true;
    SDL_AudioSpec spec{};
    if (!SDL_LoadWAV(path, &spec, &samples_, &length_) || !length_ ||
        length_ > INT_MAX) {
      reset();
      return false;
    }
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
                                        &spec, nullptr, nullptr);
    if (!stream_) {
      reset();
      return false;
    }
    return true;
  }
  bool play() {
    return stream_ && SDL_PauseAudioStreamDevice(stream_) &&
           SDL_ClearAudioStream(stream_) &&
           SDL_PutAudioStreamData(stream_, samples_,
                                  static_cast<int>(length_)) &&
           SDL_FlushAudioStream(stream_) &&
           SDL_ResumeAudioStreamDevice(stream_);
  }
  void stop() {
    if (stream_) {
      SDL_PauseAudioStreamDevice(stream_);
      SDL_ClearAudioStream(stream_);
    }
  }

private:
  void reset() {
    if (stream_)
      SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
    SDL_free(samples_);
    samples_ = nullptr;
    length_ = 0;
    if (initialized_)
      SDL_QuitSubSystem(SDL_INIT_AUDIO);
    initialized_ = false;
  }
  SDL_AudioStream *stream_ = nullptr;
  Uint8 *samples_ = nullptr;
  Uint32 length_ = 0;
  bool initialized_ = false;
};
} // namespace app_audio
