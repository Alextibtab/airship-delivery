module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

// The fan's list of triangles in a buffer the GPU can read it from.
Buffer fan_buffer(const Device &device, std::span<const std::uint32_t> fan) {
  Buffer buffer{device, fan.size_bytes(), vk::BufferUsageFlagBits::eIndexBuffer};
  buffer.write(std::as_bytes(fan));
  return buffer;
}

} // namespace

std::vector<std::uint32_t> SeaSurface::fan() {
  std::vector<std::uint32_t> triangles;
  triangles.reserve(std::size_t{6} * spokes * rings);
  for (std::uint32_t ring = 0; ring < rings; ++ring) {
    for (std::uint32_t spoke = 0; spoke < spokes; ++spoke) {
      const std::uint32_t next = (spoke + 1) % spokes;
      // The four corners of the patch between this ring and the next one
      // out, and this spoke and the next one round.
      const std::uint32_t near_this = ring * spokes + spoke;
      const std::uint32_t near_next = ring * spokes + next;
      const std::uint32_t far_this = (ring + 1) * spokes + spoke;
      const std::uint32_t far_next = (ring + 1) * spokes + next;
      triangles.insert(triangles.end(), {near_this, far_next, far_this});
      // At the middle the two near corners are one place, and the patch is
      // one triangle, not two.
      if (ring > 0) {
        triangles.insert(triangles.end(), {near_this, near_next, far_next});
      }
    }
  }
  return triangles;
}

SeaSurface::SeaSurface(const Device &device, const SeaSurfaceOptions &options)
    : m_pipeline{device,
                 {.code = options.code,
                  .reads = Corners::None,
                  .target_format = options.target_format,
                  .frame_layout = options.frame_layout,
                  .material_layout = options.material_layout}},
      m_fan{fan_buffer(device, fan())}, m_fan_count{static_cast<std::uint32_t>(fan().size())} {}

DrawConstants SeaSurface::constants_for(const Sea &sea) {
  DrawConstants constants;
  // The fourth column of a matrix is what it moves things by.
  constants.model[3] = {0.0F, sea.level, 0.0F, 1.0F};
  // The sea is not see-through, so the fourth number of its colour is free
  // to carry how many pixels long a ripple is drawn in full from.
  constants.colour = {glm::max(sea.colour, glm::vec3{0.0F}),
                      std::clamp(sea.ripples_drawn_from, Sea::finest_drawn, Sea::coarsest_drawn)};
  // Not metal, and as rough as asked. The sea has no picture of bumps and
  // gives off no light, so the numbers a mesh uses for those carry its
  // ripples (shaders/sea.slang): how steep, how long the largest is, and
  // how fast that one drifts east (+X) and south (+Z).
  constants.material = {0.0F, std::clamp(sea.roughness, 0.0F, 1.0F),
                        std::clamp(sea.ripples, 0.0F, most_ripples),
                        std::max(sea.ripple_size, least_ripple_size)};
  const float speed = std::max(sea.ripple_speed, 0.0F);
  constants.emissive = {speed * std::sin(sea.ripple_towards), -speed * std::cos(sea.ripple_towards),
                        sea.moved_by_waves ? 1.0F : 0.0F, 0.0F};
  return constants;
}

void SeaSurface::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
                      const Sea &sea, bool waves, std::uint32_t rows) const {
  m_pipeline.bind(commands);
  frame.bind(commands, m_pipeline.layout());
  DrawConstants constants = constants_for(sea);
  const bool moved = sea.moved_by_waves && waves;
  constants.emissive.z = moved ? 1.0F : 0.0F;
  constants.emissive.w = static_cast<float>(rows);
  m_pipeline.push(commands, constants);
  // No mesh is bound: the shader works each corner out from its number. For
  // the four triangles the numbers are 0 to 11 in turn. For the fan they are
  // read from its list (an index buffer, with no vertex buffer for it to
  // index: the number is all the shader is given), so that a corner shared
  // by six triangles is worked out once.
  if (moved) {
    commands.bindIndexBuffer(m_fan.handle(), 0, vk::IndexType::eUint32);
    commands.drawIndexed(m_fan_count, 1, 0, 0, 0);
  } else {
    commands.draw(corners, 1, 0, 0);
  }
}

} // namespace airship::gfx
