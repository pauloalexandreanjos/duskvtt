#pragma once
#include "lighting.hpp"
#include <duskgpu/duskgpu.hpp>
#include <span>

namespace app_ui {
using RenderLight = vtt::LightSource;
class LightingRenderer {
public:
  ~LightingRenderer();
  bool init(dusk::GraphicsContext &, const std::filesystem::path &shaders);
  void reset() { mask_ = dusk::INVALID_TARGET_ID; }
  // Run before the swapchain render pass. Only three reusable mask targets
  // are needed, independent of how many lights illuminate the scene.
  bool prepare(dusk::Renderer &, dusk::Frame &, const vtt::BoardCamera &,
               vtt::Point viewport, const vtt::Scene &,
               std::span<const RenderLight>, vtt::Point offset = {});
  bool draw(dusk::Frame &, dusk::Target &, dusk::Rect boardClip);

private:
  bool resizeTargets(int width, int height);
  void releaseTargets();
  SDL_GPUDevice *device_ = nullptr;
  SDL_GPUTextureFormat format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
  std::array<SDL_GPUTexture *, 3> textures_{};
  int width_ = 0, height_ = 0;
  dusk::ShaderManager shaders_;
  dusk::GraphicsPipeline pipeline_;
  dusk::Sampler sampler_;
  dusk::PostProcessingTargetID mask_ = dusk::INVALID_TARGET_ID;
};
} // namespace app_ui
