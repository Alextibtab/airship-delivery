module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

// `[[vk::binding(0, 0)]]` in shaders/mesh.slang: binding 0 of the frame's set.
constexpr std::uint32_t constants_binding = 0;

// The same direction, one unit long; or nothing, if it has no length to speak
// of (all zeros) or is not made of real numbers.
//
// The length is worked out with doubles. Squaring a very long or a very short
// float gives infinity or zero, and a direction that is merely long or short
// would be turned away as if it had no length.
std::optional<glm::vec3> one_unit_long(glm::vec3 direction) {
  const double x = static_cast<double>(direction.x);
  const double y = static_cast<double>(direction.y);
  const double z = static_cast<double>(direction.z);
  const double length = std::sqrt(x * x + y * y + z * z);
  // Written this way round so that "not a number" fails it too.
  if (!(length > 0.0) || !std::isfinite(length)) {
    return std::nullopt;
  }
  return glm::vec3{static_cast<float>(x / length), static_cast<float>(y / length),
                   static_cast<float>(z / length)};
}

} // namespace

FrameConstants FrameConstants::from(const glm::mat4 &view_projection, const Sun &sun) {
  const std::optional<glm::vec3> towards = one_unit_long(sun.towards);
  if (!towards) {
    throw Error{"The sun needs a direction: its `towards` has no length."};
  }
  return {
      .view_projection = view_projection,
      .towards_sun = glm::vec4{*towards, 0.0F},
      .sun_colour = glm::vec4{sun.colour, 0.0F},
      .ambient = glm::vec4{sun.ambient, 0.0F},
  };
}

vk::raii::DescriptorSetLayout create_frame_layout(const Device &device) {
  try {
    const vk::DescriptorSetLayoutBinding constants{
        .binding = constants_binding,
        .descriptorType = vk::DescriptorType::eUniformBuffer,
        .descriptorCount = 1,
        // The vertex shader reads the camera, the fragment shader the sun.
        .stageFlags = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
    };
    return vk::raii::DescriptorSetLayout{
        device.handle(),
        vk::DescriptorSetLayoutCreateInfo{.bindingCount = 1, .pBindings = &constants}};
  } catch (...) {
    rethrow_as_gfx_error("creating the frame layout");
  }
}

FrameUniforms::FrameUniforms(const Device &device, vk::DescriptorSetLayout layout)
    : m_buffer{device, sizeof(FrameConstants), vk::BufferUsageFlagBits::eUniformBuffer} {
  try {
    // A shader must never read memory nobody has written.
    write(FrameConstants{});

    const vk::raii::Device &handle = device.handle();
    const vk::DescriptorPoolSize size{
        .type = vk::DescriptorType::eUniformBuffer,
        .descriptorCount = 1,
    };
    m_pool = vk::raii::DescriptorPool{
        handle, vk::DescriptorPoolCreateInfo{
                    // Lets a set be freed on its own, which vk::raii does when
                    // m_set is destroyed.
                    .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                    .maxSets = 1,
                    .poolSizeCount = 1,
                    .pPoolSizes = &size,
                }};
    m_set = std::move(vk::raii::DescriptorSets{
        handle, vk::DescriptorSetAllocateInfo{
                    .descriptorPool = *m_pool,
                    .descriptorSetCount = 1,
                    .pSetLayouts = &layout,
                }}.front());

    // Point the set's one binding at the whole buffer. This is done once: the
    // set refers to the buffer, not to what is in it, so writing new values
    // into the buffer each frame is all that is needed afterwards.
    const vk::DescriptorBufferInfo buffer{
        .buffer = m_buffer.handle(),
        .offset = 0,
        .range = sizeof(FrameConstants),
    };
    handle.updateDescriptorSets(
        vk::WriteDescriptorSet{
            .dstSet = *m_set,
            .dstBinding = constants_binding,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eUniformBuffer,
            .pBufferInfo = &buffer,
        },
        nullptr);
  } catch (...) {
    rethrow_as_gfx_error("creating the frame's uniform buffer");
  }
}

void FrameUniforms::write(const FrameConstants &constants) {
  m_buffer.write(std::as_bytes(std::span{&constants, 1}));
}

void FrameUniforms::bind(const vk::raii::CommandBuffer &commands,
                         vk::PipelineLayout pipeline_layout) const {
  commands.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipeline_layout, frame_set, *m_set,
                              nullptr);
}

} // namespace airship::gfx
