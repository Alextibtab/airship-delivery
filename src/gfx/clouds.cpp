module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

static_assert(sizeof(CloudConstants) == 20 * sizeof(float));

// A layout of `count` pictures, each with its sampler, at bindings 0 up,
// read by the fragment shader.
vk::raii::DescriptorSetLayout create_pictures_layout(const Device &device, std::uint32_t count,
                                                     std::string_view doing) {
  try {
    std::vector<vk::DescriptorSetLayoutBinding> bindings;
    bindings.reserve(count);
    for (std::uint32_t binding = 0; binding < count; ++binding) {
      bindings.push_back({
          .binding = binding,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eFragment,
      });
    }
    return vk::raii::DescriptorSetLayout{
        device.handle(), vk::DescriptorSetLayoutCreateInfo{
                             .bindingCount = static_cast<std::uint32_t>(bindings.size()),
                             .pBindings = bindings.data(),
                         }};
  } catch (...) {
    rethrow_as_gfx_error(doing);
  }
}

// A set against `layout` holding `pictures`, in order from binding 0, and
// the pool it comes from.
std::pair<vk::raii::DescriptorPool, vk::raii::DescriptorSet>
create_pictures_set(const Device &device, vk::DescriptorSetLayout layout,
                    std::span<const vk::DescriptorImageInfo> pictures, std::string_view doing) {
  try {
    const vk::raii::Device &handle = device.handle();
    const auto count = static_cast<std::uint32_t>(pictures.size());
    const vk::DescriptorPoolSize room{.type = vk::DescriptorType::eCombinedImageSampler,
                                      .descriptorCount = count};
    vk::raii::DescriptorPool pool{handle,
                                  vk::DescriptorPoolCreateInfo{
                                      .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                                      .maxSets = 1,
                                      .poolSizeCount = 1,
                                      .pPoolSizes = &room,
                                  }};
    vk::raii::DescriptorSet set = std::move(vk::raii::DescriptorSets{
        handle, vk::DescriptorSetAllocateInfo{
                    .descriptorPool = *pool,
                    .descriptorSetCount = 1,
                    .pSetLayouts = &layout,
                }}.front());
    std::vector<vk::WriteDescriptorSet> writes;
    writes.reserve(count);
    for (std::uint32_t binding = 0; binding < count; ++binding) {
      writes.push_back({.dstSet = *set,
                        .dstBinding = binding,
                        .descriptorCount = 1,
                        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                        .pImageInfo = &pictures[binding]});
    }
    handle.updateDescriptorSets(writes, nullptr);
    return {std::move(pool), std::move(set)};
  } catch (...) {
    rethrow_as_gfx_error(doing);
  }
}

// Blends between a picture's pixels and repeats past its edges.
vk::raii::Sampler create_shade_sampler(const Device &device) {
  try {
    return vk::raii::Sampler{device.handle(), vk::SamplerCreateInfo{
                                                  .magFilter = vk::Filter::eLinear,
                                                  .minFilter = vk::Filter::eLinear,
                                                  .mipmapMode = vk::SamplerMipmapMode::eNearest,
                                                  .addressModeU = vk::SamplerAddressMode::eRepeat,
                                                  .addressModeV = vk::SamplerAddressMode::eRepeat,
                                                  .addressModeW = vk::SamplerAddressMode::eRepeat,
                                                  .maxLod = 0.0F,
                                              }};
  } catch (...) {
    rethrow_as_gfx_error("creating the sampler the clouds' shade is read by");
  }
}

// One pixel holding `through` in red, as a texture's four bytes.
Texture create_plain_shade(const Device &device, float through) {
  if (!std::isfinite(through)) {
    throw Error{"The share of the sun that gets through must be an ordinary number."};
  }
  const auto byte =
      static_cast<std::uint8_t>(std::lround(std::clamp(through, 0.0F, 1.0F) * 255.0F));
  const std::array pixel{std::byte{byte}, std::byte{0}, std::byte{0}, std::byte{255}};
  return Texture{
      device,
      pixel,
      {.extent = {.width = 1, .height = 1}, .colour_space = ColourSpace::Linear, .mipmaps = false}};
}

bool real(glm::vec3 numbers) {
  return std::isfinite(numbers.x) && std::isfinite(numbers.y) && std::isfinite(numbers.z);
}

} // namespace

CloudConstants CloudConstants::from(const Cloud &cloud) {
  // A number that is not one would pass through every limit below, since it is
  // neither less nor more than anything.
  if (!real(cloud.centre) || !real(cloud.size) || !std::isfinite(cloud.seed) ||
      !std::isfinite(cloud.thickness) || !std::isfinite(cloud.wisps) ||
      !std::isfinite(cloud.glow)) {
    throw Error{"Every number describing a cloud must be an ordinary number."};
  }
  return {
      .centre = {cloud.centre, std::max(cloud.thickness, 0.0F)},
      // A box with no size would be divided by.
      .half_size = {glm::max(cloud.size * 0.5F, glm::vec3{1.0F}),
                    std::clamp(cloud.wisps, 0.0F, 1.0F)},
      .shape = {std::floor(std::clamp(cloud.seed, 0.0F, 1000.0F)),
                static_cast<float>(Clouds::steps), std::max(cloud.glow, 0.0F), 0.0F},
  };
}

CloudConstants CloudConstants::from(const CloudLayer &layer) {
  // As for one cloud: a number that is not one would pass through the limits.
  const std::array numbers{layer.base,    layer.height, layer.cover,     layer.size,
                           layer.towards, layer.speed,  layer.seed,      layer.thickness,
                           layer.wisps,   layer.glow,   layer.step_rate, layer.reach};
  if (!std::ranges::all_of(numbers, [](float number) { return std::isfinite(number); })) {
    throw Error{"Every number describing a layer of clouds must be an ordinary number."};
  }
  // A layer with no height would be divided by.
  const float half_height = 0.5F * std::max(layer.height, 1.0F);
  const glm::vec2 drift = drift_of(layer);
  // More steps, each as many times shorter: the two go together, since
  // shorter steps alone would run out before the far end of the layer.
  const float rate = std::clamp(layer.step_rate, 1.0F, CloudLayer::most_step_rate);
  return {
      .centre = {0.0F, layer.base + half_height, 0.0F, std::max(layer.thickness, 0.0F)},
      .half_size = {1.0F, half_height, 1.0F, std::clamp(layer.wisps, 0.0F, 1.0F)},
      .shape = {std::floor(std::clamp(layer.seed, 0.0F, 1000.0F)),
                std::round(static_cast<float>(Clouds::steps) * rate), std::max(layer.glow, 0.0F),
                1.0F},
      .layer = {std::clamp(layer.cover, 0.0F, 1.0F), std::max(layer.size, Clouds::least_cloud_size),
                drift.x, drift.y},
      .walk = {Clouds::layer_step / rate,
               std::clamp(layer.reach, CloudLayer::least_reach, CloudLayer::most_reach), 0.0F,
               0.0F},
  };
}

CloudSource::CloudSource(const Device &device, const Clouds &clouds, vk::ImageView depths,
                         vk::Sampler sampler) {
  const std::array pictures{
      vk::DescriptorImageInfo{.sampler = clouds.noise().sampler(),
                              .imageView = clouds.noise().picture().view(),
                              .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
      vk::DescriptorImageInfo{.sampler = clouds.cover().sampler(),
                              .imageView = clouds.cover().view(),
                              .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
      vk::DescriptorImageInfo{.sampler = sampler,
                              .imageView = depths,
                              .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
  };
  std::tie(m_pool, m_set) = create_pictures_set(device, clouds.source_layout(), pictures,
                                                "making what the clouds' pass reads");
}

CloudsApartSource::CloudsApartSource(const Device &device, const Clouds &clouds,
                                     vk::ImageView apart, vk::ImageView depths,
                                     vk::Sampler sampler) {
  const std::array pictures{
      vk::DescriptorImageInfo{.sampler = sampler,
                              .imageView = apart,
                              .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
      vk::DescriptorImageInfo{.sampler = sampler,
                              .imageView = depths,
                              .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
  };
  std::tie(m_pool, m_set) =
      create_pictures_set(device, clouds.apart_layout(), pictures,
                          "making what laying the clouds over the picture reads");
}

Clouds::Clouds(const Device &device, const CloudsOptions &options)
    : m_noise{device, options.noise_code}, m_cover{device},
      // The noise at binding 0, the map of clouds at 1 and the depths at 2:
      // the two that say what shape the clouds are come first, where the
      // pass that draws their shade finds them too (shape_layout).
      m_source_layout{create_pictures_layout(device, 3, "describing what the clouds' pass reads")},
      // The clouds drawn apart at binding 0 and the depths at 1.
      m_apart_layout{create_pictures_layout(
          device, 2, "describing what laying the clouds over the picture reads")},
      m_shape_layout{create_pictures_layout(device, 2, "describing the clouds' shape")},
      m_pass{device,
             {.code = options.code,
              .target_format = options.target_format,
              .source_layout = *m_source_layout,
              .constants_size = sizeof(CloudConstants),
              .frame_layout = options.frame_layout,
              .blend = ScreenBlend::Veil}},
      m_apart_pass{device,
                   {.code = options.code,
                    .target_format = options.target_format,
                    .source_layout = *m_source_layout,
                    .constants_size = sizeof(CloudConstants),
                    .frame_layout = options.frame_layout,
                    .blend = ScreenBlend::VeilOnVeil}},
      m_lay_over{device,
                 {.code = options.upsample_code,
                  .target_format = options.target_format,
                  .source_layout = *m_apart_layout,
                  .blend = ScreenBlend::Veil}} {}

void Clouds::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
                  const CloudSource &source, const Cloud &cloud, CloudsOnto onto) const {
  draw(commands, frame, source, CloudConstants::from(cloud), onto);
}

void Clouds::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
                  const CloudSource &source, const CloudLayer &layer, CloudsOnto onto) const {
  draw(commands, frame, source, CloudConstants::from(layer), onto);
}

void Clouds::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
                  const CloudSource &source, const CloudConstants &constants,
                  CloudsOnto onto) const {
  const ScreenPass &pass = onto == CloudsOnto::Apart ? m_apart_pass : m_pass;
  frame.bind(commands, pass.layout());
  pass.draw(commands, source.set(), std::as_bytes(std::span{&constants, 1}));
}

void Clouds::lay_over(const vk::raii::CommandBuffer &commands,
                      const CloudsApartSource &source) const {
  m_lay_over.draw(commands, source.set());
}

PlainShade::PlainShade(const Device &device, float through)
    : m_picture{create_plain_shade(device, through)}, m_sampler{create_shade_sampler(device)} {}

CloudShade::CloudShade(const Device &device, const Clouds &clouds, const CloudShadeOptions &options)
    : m_across{options.across > 0.0F && std::isfinite(options.across)
                   ? options.across
                   : throw Error{"The clouds' shade must cover some ground."}},
      m_picture{device,
                {.extent = {.width = cloud_shade_size, .height = cloud_shade_size},
                 .format = format,
                 .usage = vk::ImageUsageFlagBits::eColorAttachment |
                          vk::ImageUsageFlagBits::eSampled |
                          // For reading it back, in tests.
                          vk::ImageUsageFlagBits::eTransferSrc}},
      m_sampler{create_shade_sampler(device)},
      m_pass{device,
             {.code = options.code,
              .target_format = format,
              .source_layout = clouds.shape_layout(),
              .constants_size = sizeof(CloudConstants),
              .frame_layout = options.frame_layout,
              // No light of its own, and its alpha the share that gets
              // through: laid over as a veil, it multiplies what is there.
              .blend = ScreenBlend::Veil}} {
  const std::array pictures{
      vk::DescriptorImageInfo{.sampler = clouds.noise().sampler(),
                              .imageView = clouds.noise().picture().view(),
                              .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
      vk::DescriptorImageInfo{.sampler = clouds.cover().sampler(),
                              .imageView = clouds.cover().view(),
                              .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
  };
  std::tie(m_pool, m_set) = create_pictures_set(device, clouds.shape_layout(), pictures,
                                                "making what the clouds' shade is drawn from");
}

void CloudShade::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
                      const std::optional<CloudLayer> &layer, const std::optional<Cloud> &cloud,
                      std::optional<std::uint32_t> part) const {
  if (part && *part >= cloud_shade_parts) {
    throw Error{std::format("The clouds' shade is drawn in {} strips; strip {} was asked for.",
                            cloud_shade_parts, *part)};
  }
  const auto change = [&](const vk::ImageMemoryBarrier2 &ends) {
    vk::ImageMemoryBarrier2 barrier = ends;
    barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
    barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
    barrier.image = m_picture.handle();
    barrier.subresourceRange = {
        .aspectMask = vk::ImageAspectFlagBits::eColor, .levelCount = 1, .layerCount = 1};
    commands.pipelineBarrier2(
        vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
  };
  // Drawn whole, nothing of what the picture held is kept ("undefined");
  // drawn a strip at a time, the rest of it is. What read it last was the
  // last frame's scene, in its fragment shaders.
  change({.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
          .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
          .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
          .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentRead |
                           vk::AccessFlagBits2::eColorAttachmentWrite,
          .oldLayout = part ? vk::ImageLayout::eShaderReadOnlyOptimal : vk::ImageLayout::eUndefined,
          .newLayout = vk::ImageLayout::eColorAttachmentOptimal});
  // What is drawn begins as 1 everywhere: all of the sun gets through.
  const vk::ClearValue all_through{vk::ClearColorValue{1.0F, 1.0F, 1.0F, 1.0F}};
  const vk::RenderingAttachmentInfo clear_sky{
      .imageView = m_picture.view(),
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = part ? vk::AttachmentLoadOp::eLoad : vk::AttachmentLoadOp::eClear,
      .storeOp = vk::AttachmentStoreOp::eStore,
      .clearValue = all_through,
  };
  const vk::Extent2D extent = m_picture.extent();
  // The rows drawn: all of them, or one strip's. The scissor keeps the
  // drawing to them, and the rest of the picture stays as it was.
  const std::uint32_t rows = extent.height / cloud_shade_parts;
  const vk::Rect2D drawn =
      part ? vk::Rect2D{.offset = {.x = 0, .y = static_cast<std::int32_t>(*part * rows)},
                        .extent = {.width = extent.width,
                                   .height = *part + 1 == cloud_shade_parts
                                                 ? extent.height - (*part * rows)
                                                 : rows}}
           : vk::Rect2D{.extent = extent};
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = {.extent = extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &clear_sky,
  });
  commands.setViewport(0, vk::Viewport{.width = static_cast<float>(extent.width),
                                       .height = static_cast<float>(extent.height),
                                       .minDepth = 0.0F,
                                       .maxDepth = 1.0F});
  commands.setScissor(0, drawn);
  if (part) {
    // A strip is not cleared by beginning to draw, since that would clear
    // the whole picture. `clearAttachments` clears a rectangle of what is
    // being drawn to, from inside the rendering.
    commands.clearAttachments(vk::ClearAttachment{.aspectMask = vk::ImageAspectFlagBits::eColor,
                                                  .colorAttachment = 0,
                                                  .clearValue = all_through},
                              vk::ClearRect{.rect = drawn, .baseArrayLayer = 0, .layerCount = 1});
  }
  const auto shade_of = [&](CloudConstants constants) {
    constants.walk.z = m_across;
    constants.walk.w = m_across / static_cast<float>(extent.width);
    // In the game the frame's values name this very picture as the clouds'
    // shade (binding 4), and it is being drawn to here. That is allowed for
    // as long as shaders/cloud-shade.slang never reads `cloud_shade`: a
    // binding a shader does not use is not looked at. A pass that read the
    // picture it was drawing to would get what the GPU pleased.
    frame.bind(commands, m_pass.layout());
    m_pass.draw(commands, *m_set, std::as_bytes(std::span{&constants, 1}));
  };
  if (layer) {
    shade_of(CloudConstants::from(*layer));
  }
  if (cloud) {
    shade_of(CloudConstants::from(*cloud));
  }
  commands.endRendering();
  change({.srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
          .srcAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
          .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
          .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
          .oldLayout = vk::ImageLayout::eColorAttachmentOptimal,
          .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
}

} // namespace airship::gfx
