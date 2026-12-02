#include "music.hpp"
#include <SDL3/SDL.h>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace {
std::string utf8(const std::filesystem::path &path) {
  const auto s = path.u8string();
  return {s.begin(), s.end()};
}
struct Decoder {
  AVFormatContext *format = nullptr;
  AVCodecContext *codec = nullptr;
  SwrContext *resampler = nullptr;
  AVFrame *frame = av_frame_alloc();
  AVPacket *packet = av_packet_alloc();
  int index = -1;
  bool drained = false;
  double duration = 0, from = 0, decoded = 0;
  ~Decoder() {
    close();
    av_frame_free(&frame);
    av_packet_free(&packet);
  }
  void close() {
    swr_free(&resampler);
    avcodec_free_context(&codec);
    avformat_close_input(&format);
    index = -1;
    drained = false;
    duration = from = decoded = 0;
  }
  bool open(const std::filesystem::path &path, std::string &error) {
    close();
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec || !std::filesystem::is_regular_file(status) ||
        std::filesystem::is_symlink(status) ||
        !std::filesystem::file_size(path, ec) || ec ||
        std::filesystem::file_size(path, ec) > vtt::MaxAssetBytes || ec) {
      error = "Choose a nonempty audio file under 64 MiB, not a link.";
      return false;
    }
    AVDictionary *options = nullptr;
    av_dict_set(&options, "protocol_whitelist", "file", 0);
    av_dict_set(&options, "format_whitelist", "wav,mp3,ogg,flac,mov,aac", 0);
    const auto opened =
        avformat_open_input(&format, utf8(path).c_str(), nullptr, &options);
    av_dict_free(&options);
    if (opened < 0 || avformat_find_stream_info(format, nullptr) < 0 ||
        (index = av_find_best_stream(format, AVMEDIA_TYPE_AUDIO, -1, -1,
                                     nullptr, 0)) < 0) {
      error = "The file does not contain supported music.";
      close();
      return false;
    }
    const auto *stream = format->streams[index];
    const auto *implementation =
        avcodec_find_decoder(stream->codecpar->codec_id);
    if (!implementation || !frame || !packet ||
        !(codec = avcodec_alloc_context3(implementation)) ||
        avcodec_parameters_to_context(codec, stream->codecpar) < 0 ||
        avcodec_open2(codec, implementation, nullptr) < 0 ||
        codec->sample_rate <= 0) {
      error = "Could not decode this audio format.";
      close();
      return false;
    }
    duration = format->duration != AV_NOPTS_VALUE
                   ? double(format->duration) / AV_TIME_BASE
               : stream->duration != AV_NOPTS_VALUE
                   ? stream->duration * av_q2d(stream->time_base)
                   : 0;
    if (!std::isfinite(duration) || duration <= 0 ||
        duration > vtt::MaxMusicDuration) {
      error = "Music must have a duration between zero and 24 hours.";
      close();
      return false;
    }
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    if (swr_alloc_set_opts2(&resampler, &stereo, AV_SAMPLE_FMT_FLT, 48000,
                            &codec->ch_layout, codec->sample_fmt,
                            codec->sample_rate, 0, nullptr) < 0 ||
        swr_init(resampler) < 0) {
      error = "Could not prepare the audio decoder.";
      close();
      return false;
    }
    return true;
  }
  bool seek(double seconds) {
    const auto *stream = format->streams[index];
    const int64_t origin =
        stream->start_time == AV_NOPTS_VALUE ? 0 : stream->start_time;
    const auto timestamp =
        origin + int64_t(seconds / av_q2d(stream->time_base));
    if (av_seek_frame(format, index, timestamp, AVSEEK_FLAG_BACKWARD) < 0)
      return false;
    avcodec_flush_buffers(codec);
    swr_close(resampler);
    if (swr_init(resampler) < 0)
      return false;
    drained = false;
    from = seconds;
    decoded = seconds;
    return true;
  }
  // One decoded frame; empty PCM at EOF. Reads only local files and keeps
  // decoded audio bounded independently of a track's duration.
  bool next(std::vector<float> &pcm, std::string &error) {
    pcm.clear();
    for (;;) {
      const auto received = avcodec_receive_frame(codec, frame);
      if (received == AVERROR_EOF)
        return true;
      if (received == 0)
        break;
      if (received != AVERROR(EAGAIN)) {
        error = "Music decoding failed.";
        return false;
      }
      bool found = false;
      while (av_read_frame(format, packet) >= 0) {
        if (packet->stream_index == index) {
          found = true;
          break;
        }
        av_packet_unref(packet);
      }
      const auto sent = found     ? avcodec_send_packet(codec, packet)
                        : drained ? AVERROR_EOF
                                  : avcodec_send_packet(codec, nullptr);
      av_packet_unref(packet);
      if (!found)
        drained = true;
      if (sent == AVERROR_EOF)
        return true;
      if (sent < 0) {
        error = "Music decoding failed.";
        return false;
      }
    }
    const auto count = av_rescale_rnd(
        swr_get_delay(resampler, codec->sample_rate) + frame->nb_samples, 48000,
        codec->sample_rate, AV_ROUND_UP);
    if (count <= 0 || count > 480000) {
      error = "Invalid audio frame.";
      return false;
    }
    pcm.resize(size_t(count) * 2);
    uint8_t *output = reinterpret_cast<uint8_t *>(pcm.data());
    const auto samples = swr_convert(
        resampler, &output, int(count),
        const_cast<const uint8_t **>(frame->extended_data), frame->nb_samples);
    if (samples < 0) {
      error = "Music resampling failed.";
      return false;
    }
    const auto *stream = format->streams[index];
    const auto origin =
        stream->start_time == AV_NOPTS_VALUE ? 0 : stream->start_time;
    const double begin = frame->best_effort_timestamp == AV_NOPTS_VALUE
                             ? decoded
                             : (frame->best_effort_timestamp - origin) *
                                   av_q2d(stream->time_base);
    decoded = begin + double(frame->nb_samples) / codec->sample_rate;
    pcm.resize(size_t(samples) * 2);
    const size_t skip = size_t(
        std::clamp(std::ceil((from - begin) * 48000), 0., double(samples)));
    if (skip)
      pcm.erase(pcm.begin(), pcm.begin() + skip * 2);
    av_frame_unref(frame);
    return true;
  }
};
} // namespace

namespace vtt {
std::optional<double> inspectMusic(const std::filesystem::path &path,
                                   std::string &error) {
  error.clear();
  Decoder decoder;
  if (!decoder.open(path, error))
    return {};
  return decoder.duration;
}
} // namespace vtt

namespace app_audio {
struct MusicAudio::Impl {
  struct Request {
    std::filesystem::path path;
    double position = 0;
    bool playing = false;
    float volume = 1;
  } request;
  mutable std::mutex mutex;
  std::condition_variable cv;
  uint64_t serial = 0;
  bool ready = false;
  std::string error;
  std::jthread worker;
  Impl() : worker([this](std::stop_token stop) { run(stop); }) {}
  ~Impl() {
    worker.request_stop();
    cv.notify_all();
    worker.join();
  }
  void run(std::stop_token stop) {
    Decoder decoder;
    SDL_AudioStream *stream = nullptr;
    bool initialized = false, playing = false;
    std::filesystem::path path;
    uint64_t applied = 0;
    std::vector<float> pcm;
    auto report = [&](std::string message, bool loaded = false) {
      std::lock_guard lock(mutex);
      if (serial == applied) {
        error = std::move(message);
        ready = loaded;
      }
    };
    while (!stop.stop_requested()) {
      Request next;
      uint64_t generation;
      {
        std::unique_lock lock(mutex);
        if (applied == serial &&
            (!playing || !stream ||
             SDL_GetAudioStreamQueued(stream) > 48000 * 8 / 2))
          cv.wait_for(lock, std::chrono::milliseconds(10), [&] {
            return stop.stop_requested() || applied != serial;
          });
        if (stop.stop_requested())
          break;
        generation = serial;
        if (applied != serial)
          next = request;
      }
      if (applied != generation) {
        applied = generation;
        playing = false;
        if (stream) {
          SDL_PauseAudioStreamDevice(stream);
          SDL_ClearAudioStream(stream);
        }
        std::string failure;
        if (next.path.empty()) {
          decoder.close();
          path.clear();
          report("");
          continue;
        }
        if (path != next.path || !decoder.codec) {
          path = next.path;
          if (!decoder.open(path, failure)) {
            report(failure);
            continue;
          }
        }
        if (!initialized)
          initialized = SDL_InitSubSystem(SDL_INIT_AUDIO);
        if (initialized && !stream) {
          SDL_AudioSpec spec{SDL_AUDIO_F32, 2, 48000};
          stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
                                             &spec, nullptr, nullptr);
        }
        if (!stream) {
          report(std::string("Audio device unavailable: ") + SDL_GetError());
          continue;
        }
        if (!decoder.seek(std::clamp(next.position, 0., decoder.duration))) {
          report("Could not seek in this music file.");
          continue;
        }
        SDL_SetAudioStreamGain(stream, std::clamp(next.volume, 0.f, 1.f));
        playing = next.playing;
        if (playing)
          SDL_ResumeAudioStreamDevice(stream);
        report("", true);
      }
      if (!playing || !stream || !decoder.codec ||
          SDL_GetAudioStreamQueued(stream) > 48000 * 8 / 2)
        continue;
      std::string failure;
      if (!decoder.next(pcm, failure)) {
        playing = false;
        report(failure);
        continue;
      }
      if (pcm.empty()) {
        if (decoder.drained) {
          SDL_FlushAudioStream(stream);
          if (!SDL_GetAudioStreamQueued(stream))
            playing = false;
          else {
            std::unique_lock lock(mutex);
            cv.wait_for(lock, std::chrono::milliseconds(10));
          }
        }
        continue;
      }
      std::lock_guard lock(mutex);
      if (serial == applied &&
          !SDL_PutAudioStreamData(stream, pcm.data(),
                                  int(pcm.size() * sizeof(float)))) {
        error = SDL_GetError();
        ready = false;
        playing = false;
      }
    }
    if (stream)
      SDL_DestroyAudioStream(stream);
    if (initialized)
      SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }
};
MusicAudio::MusicAudio() : impl_(std::make_unique<Impl>()) {}
MusicAudio::~MusicAudio() = default;
void MusicAudio::apply(const std::filesystem::path &path, double position,
                       bool playing, float volume) {
  std::lock_guard lock(impl_->mutex);
  impl_->request = {path, position, playing, volume};
  ++impl_->serial;
  impl_->ready = false;
  impl_->error.clear();
  impl_->cv.notify_all();
}
void MusicAudio::stop() { apply({}, 0, false, 1); }
bool MusicAudio::ready() const {
  std::lock_guard lock(impl_->mutex);
  return impl_->ready;
}
std::string MusicAudio::error() const {
  std::lock_guard lock(impl_->mutex);
  return impl_->error;
}
} // namespace app_audio
