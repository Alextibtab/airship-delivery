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
  // The way a bearing points: north is -Z, east +X.
  const glm::vec2 drift =
      std::max(layer.speed, 0.0F) * glm::vec2{std::sin(layer.towards), -std::cos(layer.towards)};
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
      // the two that say what shape the clouds are come first, where a pass
      // that reads nothing else finds them too (shape_layout).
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

} // namespace airship::gfx
