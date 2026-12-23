module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

SeaSurface::SeaSurface(const Device &device, const SeaSurfaceOptions &options)
    : m_pipeline{device,
                 {.code = options.code,
                  .reads = Corners::None,
                  .target_format = options.target_format,
                  .frame_layout = options.frame_layout,
                  .material_layout = options.material_layout}} {}

DrawConstants SeaSurface::constants_for(const Sea &sea) {
  DrawConstants constants;
  // The fourth column of a matrix is what it moves things by.
  constants.model[3] = {0.0F, sea.level, 0.0F, 1.0F};
  constants.colour = {glm::max(sea.colour, glm::vec3{0.0F}), 1.0F};
  // Not metal; as rough as asked; no picture of bumps.
  constants.material = {0.0F, std::clamp(sea.roughness, 0.0F, 1.0F), 0.0F, 0.0F};
  return constants;
}

void SeaSurface::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
                      const Sea &sea) const {
  m_pipeline.bind(commands);
  frame.bind(commands, m_pipeline.layout());
  m_pipeline.push(commands, constants_for(sea));
  // No mesh is bound: the shader works each corner out from its number.
  commands.draw(corners, 1, 0, 0);
}

} // namespace airship::gfx
