module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

// `[[vk::binding(0, 0)]]` in shaders/display.slang: the binding, then the set.
constexpr std::uint32_t source_binding = 0;

constexpr auto source_type = vk::DescriptorType::eCombinedImageSampler;

} // namespace

vk::raii::Sampler create_screen_sampler(const Device &device) {
  try {
    return vk::raii::Sampler{device.handle(),
                             vk::SamplerCreateInfo{
                                 .magFilter = vk::Filter::eNearest,
                                 .minFilter = vk::Filter::eNearest,
                                 .mipmapMode = vk::SamplerMipmapMode::eNearest,
                                 .addressModeU = vk::SamplerAddressMode::eClampToEdge,
                                 .addressModeV = vk::SamplerAddressMode::eClampToEdge,
                                 .addressModeW = vk::SamplerAddressMode::eClampToEdge,
                             }};
  } catch (...) {
    rethrow_as_gfx_error("creating a sampler");
  }
}

vk::raii::DescriptorSetLayout create_screen_source_layout(const Device &device,
                                                          std::uint32_t pictures) {
  if (pictures == 0) {
    throw Error{"A full-screen pass needs at least one picture to read."};
  }
  try {
    // One binding for each picture, numbered from source_binding up.
    std::vector<vk::DescriptorSetLayoutBinding> sources;
    sources.reserve(pictures);
    for (std::uint32_t picture = 0; picture < pictures; ++picture) {
      sources.push_back({
          .binding = source_binding + picture,
          .descriptorType = source_type,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eFragment,
      });
    }
    return vk::raii::DescriptorSetLayout{
        device.handle(),
        vk::DescriptorSetLayoutCreateInfo{.bindingCount = pictures, .pBindings = sources.data()}};
  } catch (...) {
    rethrow_as_gfx_error("creating a full-screen pass's source layout");
  }
}

ScreenSource::ScreenSource(const Device &device, vk::DescriptorSetLayout layout, vk::ImageView view,
                           vk::Sampler sampler)
    : ScreenSource{device, layout, std::span{&view, 1}, sampler} {}

ScreenSource::ScreenSource(const Device &device, vk::DescriptorSetLayout layout,
                           std::span<const vk::ImageView> views, vk::Sampler sampler) {
  if (views.empty()) {
    throw Error{"A full-screen pass needs at least one picture to read."};
  }
  const auto pictures = static_cast<std::uint32_t>(views.size());
  try {
    // A pool and a set, made and filled in as a Material's are (material.cpp).
    const vk::raii::Device &handle = device.handle();
    const vk::DescriptorPoolSize size{.type = source_type, .descriptorCount = pictures};
    m_pool = vk::raii::DescriptorPool{
        handle, vk::DescriptorPoolCreateInfo{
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
    // One write for each picture. The writes point at the images' details,
    // which therefore must not move while they are being gathered: the room
    // for them all is made first.
    std::vector<vk::DescriptorImageInfo> images;
    images.reserve(views.size());
    std::vector<vk::WriteDescriptorSet> writes;
    for (std::uint32_t picture = 0; picture < pictures; ++picture) {
      images.push_back({
          .sampler = sampler,
          .imageView = views[picture],
          .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
      });
      writes.push_back({
          .dstSet = *m_set,
          .dstBinding = source_binding + picture,
          .descriptorCount = 1,
          .descriptorType = source_type,
          .pImageInfo = &images.back(),
      });
    }
    handle.updateDescriptorSets(writes, nullptr);
  } catch (...) {
    rethrow_as_gfx_error("creating a full-screen pass's source");
  }
}

ScreenPass::ScreenPass(const Device &device, const ScreenPassOptions &options)
    : m_target_format{options.target_format}, m_constants_size{options.constants_size},
      m_reads_pictures{options.source_layout != vk::DescriptorSetLayout{}},
      m_source_set{options.frame_layout != vk::DescriptorSetLayout{} ? 1U : 0U} {
  if (m_source_set == 1 && !m_reads_pictures) {
    throw Error{"A full-screen pass that reads the frame's values reads a picture as well."};
  }
  try {
    const vk::raii::Device &handle = device.handle();
    const vk::raii::ShaderModule shader = create_shader_module(device, options.code);
    // The shader's settings, if it has any, are read by the fragment shader.
    const vk::PushConstantRange constants{
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
        .offset = 0,
        .size = options.constants_size,
    };
    // The pictures alone, or the frame's values and then the pictures.
    const std::array both{options.frame_layout, options.source_layout};
    const std::span<const vk::DescriptorSetLayout> sets =
        m_source_set == 1 ? std::span<const vk::DescriptorSetLayout>{both}
                          : std::span{&options.source_layout, m_reads_pictures ? 1U : 0U};
    m_layout = vk::raii::PipelineLayout{
        handle, vk::PipelineLayoutCreateInfo{
                    .setLayoutCount = static_cast<std::uint32_t>(sets.size()),
                    .pSetLayouts = sets.data(),
                    .pushConstantRangeCount = options.constants_size > 0 ? 1U : 0U,
                    .pPushConstantRanges = &constants,
                }};

    const std::array stages{
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eVertex,
            .module = *shader,
            .pName = options.vertex_entry,
        },
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eFragment,
            .module = *shader,
            .pName = options.fragment_entry,
        },
    };
    // Empty: the vertex shader is given nothing but each corner's number.
    const vk::PipelineVertexInputStateCreateInfo vertex_input{};
    const vk::PipelineInputAssemblyStateCreateInfo input_assembly{
        .topology = vk::PrimitiveTopology::eTriangleList,
    };
    const vk::PipelineViewportStateCreateInfo viewport{.viewportCount = 1, .scissorCount = 1};
    const vk::PipelineRasterizationStateCreateInfo rasterization{
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = vk::CullModeFlagBits::eNone,
        .frontFace = vk::FrontFace::eCounterClockwise,
        .lineWidth = 1.0F,
    };
    const vk::PipelineMultisampleStateCreateInfo multisample{
        .rasterizationSamples = vk::SampleCountFlagBits::e1,
    };
    // No depth state at all: with no depth image named below, it may be left
    // out. Every pixel of the triangle is written.
    // Laid over like a veil: the colour as it is, plus what was there times
    // the colour's alpha. The image's own alpha is left as it was.
    const bool veil = options.blend != ScreenBlend::Replace;
    // Onto a veil, the alpha there is multiplied by the colour's as well.
    const bool onto_veil = options.blend == ScreenBlend::VeilOnVeil;
    const vk::PipelineColorBlendAttachmentState blend_attachment{
        .blendEnable = veil ? vk::True : vk::False,
        .srcColorBlendFactor = vk::BlendFactor::eOne,
        .dstColorBlendFactor = vk::BlendFactor::eSrcAlpha,
        .colorBlendOp = vk::BlendOp::eAdd,
        .srcAlphaBlendFactor = vk::BlendFactor::eZero,
        .dstAlphaBlendFactor = onto_veil ? vk::BlendFactor::eSrcAlpha : vk::BlendFactor::eOne,
        .alphaBlendOp = vk::BlendOp::eAdd,
        .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
    };
    const vk::PipelineColorBlendStateCreateInfo blend{
        .attachmentCount = 1,
        .pAttachments = &blend_attachment,
    };
    const std::array dynamic_states{vk::DynamicState::eViewport, vk::DynamicState::eScissor};
    const vk::PipelineDynamicStateCreateInfo dynamic_state{
        .dynamicStateCount = static_cast<std::uint32_t>(dynamic_states.size()),
        .pDynamicStates = dynamic_states.data(),
    };
    const vk::StructureChain<vk::GraphicsPipelineCreateInfo, vk::PipelineRenderingCreateInfo>
        create{
            vk::GraphicsPipelineCreateInfo{
                .stageCount = static_cast<std::uint32_t>(stages.size()),
                .pStages = stages.data(),
                .pVertexInputState = &vertex_input,
                .pInputAssemblyState = &input_assembly,
                .pViewportState = &viewport,
                .pRasterizationState = &rasterization,
                .pMultisampleState = &multisample,
                .pColorBlendState = &blend,
                .pDynamicState = &dynamic_state,
                .layout = *m_layout,
            },
            vk::PipelineRenderingCreateInfo{
                .colorAttachmentCount = 1,
                .pColorAttachmentFormats = &m_target_format,
            },
    };
    m_pipeline = vk::raii::Pipeline{handle, nullptr, create.get<vk::GraphicsPipelineCreateInfo>()};
  } catch (...) {
    rethrow_as_gfx_error("building a full-screen pass");
  }
}

void ScreenPass::draw(const vk::raii::CommandBuffer &commands, const ScreenSource &source,
                      std::span<const std::byte> constants) const {
  draw(commands, source.set(), constants);
}

void ScreenPass::draw(const vk::raii::CommandBuffer &commands, vk::DescriptorSet set,
                      std::span<const std::byte> constants) const {
  if (!m_reads_pictures) {
    throw Error{"A full-screen pass that reads no picture was given one to read."};
  }
  if (constants.size() != m_constants_size) {
    throw Error{std::format("A full-screen pass built for {} bytes of settings was given {}.",
                            m_constants_size, constants.size())};
  }
  commands.bindPipeline(vk::PipelineBindPoint::eGraphics, *m_pipeline);
  commands.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *m_layout, m_source_set, set,
                              nullptr);
  if (!constants.empty()) {
    commands.pushConstants<std::byte>(*m_layout, vk::ShaderStageFlagBits::eFragment, 0, constants);
  }
  // Three corners, one triangle, no vertex buffer.
  commands.draw(3, 1, 0, 0);
}

void ScreenPass::draw(const vk::raii::CommandBuffer &commands,
                      std::span<const std::byte> constants) const {
  if (m_reads_pictures) {
    throw Error{"A full-screen pass that reads a picture was not given one."};
  }
  if (constants.size() != m_constants_size) {
    throw Error{std::format("A full-screen pass built for {} bytes of settings was given {}.",
                            m_constants_size, constants.size())};
  }
  commands.bindPipeline(vk::PipelineBindPoint::eGraphics, *m_pipeline);
  if (!constants.empty()) {
    commands.pushConstants<std::byte>(*m_layout, vk::ShaderStageFlagBits::eFragment, 0, constants);
  }
  // Three corners, one triangle, no vertex buffer.
  commands.draw(3, 1, 0, 0);
}

} // namespace airship::gfx
