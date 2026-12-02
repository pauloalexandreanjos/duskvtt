#include "lighting_renderer.hpp"
#include "scenes.hpp"
#include <array>
#include <cmath>

namespace app_ui {
using namespace dusk;
namespace {
// Silhouette extrusion follows DuskGPU's dynamic light demo. Each light gets
// its own shadow mask so one wall never erases illumination from other lights.
bool shadow(Renderer &renderer, Target &target, const std::array<Pos, 4> &wall,
            Pos light, float reach) {
  struct Edge {
    Pos a, b, outward;
  };
  for (size_t i = 0; i < wall.size(); ++i) {
    const auto a = wall[i], b = wall[(i + 1) % wall.size()];
    const float length = std::hypot(b.x - a.x, b.y - a.y);
    if (length <= 0)
      continue;
    const Edge edge{a, b, {(b.y - a.y) / length, (a.x - b.x) / length}};
    if (((edge.a.x + edge.b.x) / 2 - light.x) * edge.outward.x +
            ((edge.a.y + edge.b.y) / 2 - light.y) * edge.outward.y <=
        0)
      continue;
    const auto extrude = [&](Pos vertex) {
      float dx = vertex.x - light.x, dy = vertex.y - light.y;
      float length = std::hypot(dx, dy);
      if (length < .001f) {
        dx = edge.outward.x;
        dy = edge.outward.y;
        length = 1;
      }
      return Pos{vertex.x + dx / length * reach,
                 vertex.y + dy / length * reach};
    };
    if (!renderer.drawQuad(target,
                           {edge.a, edge.b, extrude(edge.a), extrude(edge.b)},
                           Color::black()))
      return false;
  }
  return renderer.drawQuad(target, {wall[0], wall[1], wall[3], wall[2]},
                           Color::black());
}
} // namespace
bool LightingRenderer::init(GraphicsContext &gpu,
                            const std::filesystem::path &path) {
  device_ = gpu.getDevice().pointer();
  format_ = gpu.getDevice().getSwapchainTextureFormat();
  shaders_.init(gpu.getDevice(), path)
      .loadVertex("light-mask", "light-mask.vert.spv", 0, 0, 0, 0)
      .loadFragment("light-mask", "light-mask.frag.spv", 1, 0, 0, 0);
  return shaders_.ready() && sampler_.init(gpu.getDevice()) &&
         pipeline_.init(gpu.getDevice(), shaders_, "light-mask", "light-mask");
}
LightingRenderer::~LightingRenderer() { releaseTargets(); }
void LightingRenderer::releaseTargets() {
  for (auto &texture : textures_) {
    if (texture)
      SDL_ReleaseGPUTexture(device_, texture);
    texture = nullptr;
  }
  width_ = height_ = 0;
}
bool LightingRenderer::resizeTargets(int width, int height) {
  if (width_ == width && height_ == height)
    return true;
  std::array<SDL_GPUTexture *, 3> updated{};
  SDL_GPUTextureCreateInfo info{};
  info.type = SDL_GPU_TEXTURETYPE_2D;
  info.format = format_;
  info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
  info.width = width;
  info.height = height;
  info.layer_count_or_depth = info.num_levels = 1;
  info.sample_count = SDL_GPU_SAMPLECOUNT_1;
  for (auto &texture : updated) {
    texture = SDL_CreateGPUTexture(device_, &info);
    if (!texture) {
      for (auto *created : updated)
        if (created)
          SDL_ReleaseGPUTexture(device_, created);
      return false;
    }
  }
  // SDL defers releasing textures still used by an earlier submitted frame.
  // Keeping just the current size bounds memory during continuous resizing.
  releaseTargets();
  textures_ = updated;
  width_ = width;
  height_ = height;
  return true;
}
bool LightingRenderer::prepare(Renderer &renderer, Frame &frame,
                               const vtt::BoardCamera &camera,
                               vtt::Point viewport, const vtt::Scene &scene,
                               std::span<const RenderLight> lights,
                               vtt::Point offset) {
  mask_ = INVALID_TARGET_ID;
  if (!scene.allowsTokens() || !scene.lighting.enabled)
    return true;
  auto &screen = frame.getSwapchainTarget();
  const int w = screen.width(), h = screen.height();
  if (viewport.x <= 0 || viewport.y <= 0 || !pipeline_.getPipeline())
    return false;
  if (!resizeTargets(w, h))
    return false;
  std::array<PostProcessingTargetID, 3> ids;
  for (size_t i = 0; i < ids.size(); ++i) {
    ids[i] = frame.createPostProcesingTarget(textures_[i], w, h);
    if (ids[i] == INVALID_TARGET_ID)
      return false;
  }
  const float sx = w / viewport.x, sy = h / viewport.y;
  auto &initial = frame.getPostProcessingTarget(ids[0]);
  initial.clear().color(Color(.06f, .06f, .06f, 1)).beginPass();
  if (!initial.getRenderPass())
    return false;
  initial.endPass();
  size_t previous = 0, next = 1;
  auto &scratch = frame.getPostProcessingTarget(ids[2]);
  for (const auto &source : lights) {
    if (!std::isfinite(source.radius) || source.radius <= 0)
      continue;
    const auto center = camera.toScreen(source.center);
    const double rx = std::min(1e9, source.radius * camera.scale() * sx),
                 ry = std::min(1e9, source.radius * camera.scale() * sy);
    const Pos light{(center.x + offset.x) * sx, (center.y + offset.y) * sy};
    if (light.x + rx < 0 || light.y + ry < 0 || light.x - rx > w ||
        light.y - ry > h)
      continue;
    // A source embedded in a solid rectangular wall cannot illuminate outside
    // it.
    if (std::any_of(scene.lighting.walls.begin(), scene.lighting.walls.end(),
                    [&](const auto &wall) {
                      return vtt::wallContains(wall, source.center);
                    }))
      continue;
    scratch.clear().color(Color(0, 0, 0, 0)).beginPass();
    if (!scratch.getRenderPass())
      return false;
    bool success =
        renderer.drawRadialLight(scratch,
                                 {float(light.x - rx), float(light.y - ry),
                                  float(rx * 2), float(ry * 2)},
                                 Color::white());
    const float reach =
        float(std::min(1e30, std::hypot(double(w), double(h)) * 2 +
                                 std::hypot(double(light.x), double(light.y)) +
                                 std::max(rx, ry) * 2));
    for (const auto &wall : scene.lighting.walls) {
      std::array<Pos, 4> corners;
      const auto world = vtt::wallCorners(wall);
      for (size_t i = 0; i < corners.size(); ++i) {
        const auto p = camera.toScreen(world[i]);
        corners[i] = {(p.x + offset.x) * sx, (p.y + offset.y) * sy};
      }
      success &= shadow(renderer, scratch, corners, light, reach);
    }
    scratch.endPass();
    if (!success)
      return false;
    auto &sum = frame.getPostProcessingTarget(ids[next]);
    sum.clear().beginPass();
    if (!sum.getRenderPass())
      return false;
    renderer.drawTextureFullscreen(
        sum, frame.getPostProcessingTarget(ids[previous]).toTexture());
    success = renderer.drawTextureAdditive(sum, scratch.toTexture());
    sum.endPass();
    if (!success)
      return false;
    std::swap(previous, next);
  }
  mask_ = ids[previous];
  return true;
}
bool LightingRenderer::draw(Frame &frame, Target &target, Rect clip) {
  if (mask_ == INVALID_TARGET_ID || clip.w <= 0 || clip.h <= 0)
    return true;
  auto *pass = target.getRenderPass();
  if (!pass)
    return false;
  target.scissor(clip);
  SDL_BindGPUGraphicsPipeline(pass, pipeline_.getPipeline());
  const SDL_GPUTextureSamplerBinding binding{
      frame.getPostProcessingTarget(mask_).getTexture(), sampler_.getSampler()};
  SDL_BindGPUFragmentSamplers(pass, 0, &binding, 1);
  SDL_DrawGPUPrimitives(pass, 4, 1, 0, 0);
  target.disableScissor();
  return true;
}
} // namespace app_ui
