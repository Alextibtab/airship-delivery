module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

ComputePass::ComputePass(const Device &device, const ComputePassOptions &options)
    : m_constants_size{options.constants_size} {
  if (options.layout == vk::DescriptorSetLayout{}) {
    throw Error{"A compute pass needs to be told what it reads and writes."};
  }
  try {
    const vk::raii::Device &handle = device.handle();
    const vk::raii::ShaderModule shader = create_shader_module(device, options.code);
    const vk::PushConstantRange constants{
        .stageFlags = vk::ShaderStageFlagBits::eCompute,
        .offset = 0,
        .size = options.constants_size,
    };
    m_layout = vk::raii::PipelineLayout{
        handle, vk::PipelineLayoutCreateInfo{
                    .setLayoutCount = 1,
                    .pSetLayouts = &options.layout,
                    .pushConstantRangeCount = options.constants_size > 0 ? 1U : 0U,
                    .pPushConstantRanges = &constants,
                }};
    // One stage and nothing else: a compute pipeline has no vertices, no
    // rasterizer and no image it draws to.
    m_pipeline = vk::raii::Pipeline{handle, nullptr,
                                    vk::ComputePipelineCreateInfo{
                                        .stage = {.stage = vk::ShaderStageFlagBits::eCompute,
                                                  .module = *shader,
                                                  .pName = options.entry},
                                        .layout = *m_layout,
                                    }};
  } catch (...) {
    rethrow_as_gfx_error("creating a compute pass");
  }
}

void ComputePass::run(const vk::raii::CommandBuffer &commands, vk::DescriptorSet set,
                      std::array<std::uint32_t, 3> groups,
                      std::span<const std::byte> constants) const {
  if (constants.size() != m_constants_size) {
    throw Error{std::format("A compute pass built for {} bytes of settings was given {}.",
                            m_constants_size, constants.size())};
  }
  if (groups[0] == 0 || groups[1] == 0 || groups[2] == 0) {
    throw Error{std::format("A compute pass was asked to run {} by {} by {} groups.", groups[0],
                            groups[1], groups[2])};
  }
  commands.bindPipeline(vk::PipelineBindPoint::eCompute, *m_pipeline);
  commands.bindDescriptorSets(vk::PipelineBindPoint::eCompute, *m_layout, 0, set, nullptr);
  if (!constants.empty()) {
    commands.pushConstants<std::byte>(*m_layout, vk::ShaderStageFlagBits::eCompute, 0, constants);
  }
  commands.dispatch(groups[0], groups[1], groups[2]);
}

} // namespace airship::gfx
