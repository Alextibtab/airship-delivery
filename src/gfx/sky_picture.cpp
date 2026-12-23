module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

constexpr std::uint32_t cube_faces = 6;

vk::raii::DescriptorSetLayout create_picture_layout(const Device &device) {
  try {
    const auto binding = [](std::uint32_t number, vk::DescriptorType type) {
      return vk::DescriptorSetLayoutBinding{
          .binding = number,
          .descriptorType = type,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eFragment,
      };
    };
    const std::array bindings{
        binding(0, vk::DescriptorType::eCombinedImageSampler),
        binding(1, vk::DescriptorType::eCombinedImageSampler),
        binding(2, vk::DescriptorType::eUniformBuffer),
    };
    return vk::raii::DescriptorSetLayout{
        device.handle(), vk::DescriptorSetLayoutCreateInfo{
                             .bindingCount = static_cast<std::uint32_t>(bindings.size()),
                             .pBindings = bindings.data(),
                         }};
  } catch (...) {
    rethrow_as_gfx_error("describing what the pass that draws the sky all round reads");
  }
}

// Changes the layout of the picture's six faces together.
void change_layout(const vk::raii::CommandBuffer &commands, vk::Image image,
                   const vk::ImageMemoryBarrier2 &change) {
  vk::ImageMemoryBarrier2 barrier = change;
  barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.image = image;
  barrier.subresourceRange = {
      .aspectMask = vk::ImageAspectFlagBits::eColor, .levelCount = 1, .layerCount = cube_faces};
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

} // namespace

SkyPicture::SkyPicture(const Device &device, const SkyTables &tables,
                       const SkyPictureOptions &options)
    : m_cube{device, options.size, 1}, m_faces{cube_face_views(device, m_cube)},
      m_layout{create_picture_layout(device)},
      m_pass{device,
             {.code = options.code,
              .target_format = m_cube.format(),
              .source_layout = *m_layout,
              .constants_size = sizeof(SkyFaceConstants)}} {
  if (options.slots == 0) {
    throw Error{"The sky's picture needs values for at least one frame in flight."};
  }
  try {
    const vk::raii::Device &handle = device.handle();
    const auto slots = static_cast<std::uint32_t>(options.slots);
    const std::array sizes{
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eUniformBuffer,
                               .descriptorCount = slots},
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eCombinedImageSampler,
                               .descriptorCount = 2 * slots},
    };
    m_pool = vk::raii::DescriptorPool{
        handle, vk::DescriptorPoolCreateInfo{
                    // The sets are freed one by one when the picture is destroyed.
                    .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                    .maxSets = slots,
                    .poolSizeCount = static_cast<std::uint32_t>(sizes.size()),
                    .pPoolSizes = sizes.data(),
                }};
    const std::vector<vk::DescriptorSetLayout> layouts(options.slots, *m_layout);
    m_sets = vk::raii::DescriptorSets{handle, vk::DescriptorSetAllocateInfo{
                                                  .descriptorPool = *m_pool,
                                                  .descriptorSetCount = slots,
                                                  .pSetLayouts = layouts.data(),
                                              }};
    const std::array pictures{
        vk::DescriptorImageInfo{.sampler = tables.sampler(),
                                .imageView = tables.sky_view().view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
        vk::DescriptorImageInfo{.sampler = tables.sampler(),
                                .imageView = tables.moon_view().view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
    };
    for (std::size_t slot = 0; slot < options.slots; ++slot) {
      const Buffer &values = m_values.emplace_back(device, sizeof(SkyPictureValues),
                                                   vk::BufferUsageFlagBits::eUniformBuffer);
      const vk::DescriptorBufferInfo buffer{
          .buffer = values.handle(), .offset = 0, .range = sizeof(SkyPictureValues)};
      const std::array writes{
          vk::WriteDescriptorSet{.dstSet = *m_sets[slot],
                                 .dstBinding = 0,
                                 .descriptorCount = 1,
                                 .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                                 .pImageInfo = &pictures[0]},
          vk::WriteDescriptorSet{.dstSet = *m_sets[slot],
                                 .dstBinding = 1,
                                 .descriptorCount = 1,
                                 .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                                 .pImageInfo = &pictures[1]},
          vk::WriteDescriptorSet{.dstSet = *m_sets[slot],
                                 .dstBinding = 2,
                                 .descriptorCount = 1,
                                 .descriptorType = vk::DescriptorType::eUniformBuffer,
                                 .pBufferInfo = &buffer},
      };
      handle.updateDescriptorSets(writes, nullptr);
    }
  } catch (...) {
    rethrow_as_gfx_error("making what the pass that draws the sky all round reads");
  }
}

void SkyPicture::draw(const vk::raii::CommandBuffer &commands, std::size_t slot,
                      const Atmosphere &air, glm::vec3 eye, const Sun &sun) {
  if (slot >= m_values.size()) {
    throw Error{std::format(
        "The sky's picture has values for {} frames in flight; it was asked for slot {}.",
        m_values.size(), slot)};
  }
  const std::optional<glm::vec3> towards_sun = one_unit_long(sun.towards);
  if (!towards_sun) {
    throw Error{"The sun needs a direction: its `towards` has no length."};
  }
  const SkyPictureValues values{
      // The world's lengths are metres, the air's kilometres. Below the
      // ground is taken as on it.
      .towards_sun = {*towards_sun, air.ground_radius + (std::max(eye.y, 0.0F) / 1000.0F)},
      .sun_light = {sky_light_of(sun), air.ground_radius},
      .towards_moon = {sun.moon
                           ? one_unit_long(sun.moon->towards).value_or(glm::vec3{0.0F, -1.0F, 0.0F})
                           : glm::vec3{0.0F, -1.0F, 0.0F},
                       air.top_radius},
      .moon_light = {moon_sky_light_of(sun),
                     sun.moon ? std::clamp(sun.moon->air_colour, 0.0F, 1.0F) : 0.0F},
  };
  m_values[slot].write(std::as_bytes(std::span{&values, 1}));

  const std::uint32_t side = m_cube.size();
  // What the picture held is not wanted: every pixel is drawn. It was last
  // read by a fragment shader, or copied by a test, and that must be over
  // before the drawing starts.
  change_layout(commands, m_cube.handle(),
                {.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader |
                                 vk::PipelineStageFlagBits2::eCopy,
                 .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                 .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .oldLayout = vk::ImageLayout::eUndefined,
                 .newLayout = vk::ImageLayout::eColorAttachmentOptimal});
  commands.setViewport(0, vk::Viewport{
                              .width = static_cast<float>(side),
                              .height = static_cast<float>(side),
                              .minDepth = 0.0F,
                              .maxDepth = 1.0F,
                          });
  commands.setScissor(0, vk::Rect2D{.extent = {.width = side, .height = side}});
  for (std::uint32_t face = 0; face < cube_faces; ++face) {
    const vk::RenderingAttachmentInfo attachment{
        .imageView = *m_faces[face],
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eDontCare,
        .storeOp = vk::AttachmentStoreOp::eStore,
    };
    commands.beginRendering(vk::RenderingInfo{
        .renderArea = {.extent = {.width = side, .height = side}},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &attachment,
    });
    const SkyFaceConstants constants{.face = face, .size = static_cast<float>(side)};
    m_pass.draw(commands, *m_sets[slot], std::as_bytes(std::span{&constants, 1}));
    commands.endRendering();
  }
  change_layout(commands, m_cube.handle(),
                {.srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                 .srcAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                 .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                 .oldLayout = vk::ImageLayout::eColorAttachmentOptimal,
                 .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
}

} // namespace airship::gfx
