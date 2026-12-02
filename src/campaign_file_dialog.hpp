#pragma once

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_error.h>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace app_ui {
// SDL's callback may run on a worker thread and may outlive the application.
// Its shared result has no App/UI pointers; poll consumes it on the main
// thread.
class CampaignFileDialog {
public:
  struct Result {
    std::string path;
    std::string error;
  };
  using OpenDialog = decltype(&SDL_ShowOpenFileDialog);
  enum class Filter { Campaign, Image, Pdf, Music };
  bool pending() const { return bool(state_); }
  void open(SDL_Window *window, OpenDialog show = SDL_ShowOpenFileDialog,
            Filter filter = Filter::Campaign) {
    if (pending())
      return;
    state_ = std::make_shared<State>();
    static const SDL_DialogFileFilter campaignFilters[]{
        {"Campaign JSON", "json"}};
    static const SDL_DialogFileFilter imageFilters[]{
        {"Scene image", "png;jpg;jpeg;webp;bmp;tga;gif;tif;tiff;avif;qoi"}};
    static const SDL_DialogFileFilter pdfFilters[]{{"PDF document", "pdf"}};
    static const SDL_DialogFileFilter musicFilters[]{{"Music", "mp3;wav;ogg;flac;m4a;aac"}};
    auto *request = new std::shared_ptr<State>(state_);
    show(
        [](void *userdata, const char *const *files, int) {
          std::unique_ptr<std::shared_ptr<State>> request(
              static_cast<std::shared_ptr<State> *>(userdata));
          Result result;
          if (!files)
            result.error = SDL_GetError();
          else if (*files)
            result.path = *files;
          if (!files && result.error.empty())
            result.error = "Could not open the file picker.";
          std::lock_guard lock((*request)->mutex);
          (*request)->result = std::move(result);
        },
        request, window,
        filter == Filter::Music ? musicFilters : filter == Filter::Image ? imageFilters :
            (filter == Filter::Pdf ? pdfFilters : campaignFilters), 1, nullptr,
        false);
  }
  std::optional<Result> poll() {
    auto state = state_;
    if (!state)
      return {};
    std::lock_guard lock(state->mutex);
    if (!state->result)
      return {};
    auto result = std::move(state->result);
    state_.reset();
    return result;
  }
  // Abandoning a pending picker also makes any late callback harmless.
  void cancel() { state_.reset(); }

private:
  struct State {
    std::mutex mutex;
    std::optional<Result> result;
  };
  std::shared_ptr<State> state_;
};
} // namespace app_ui
