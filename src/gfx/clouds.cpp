module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

static_assert(sizeof(CloudConstants) == 16 * sizeof(float));

// The depths at binding 0, the noise at binding 1 and the map of clouds at
// binding 2, each with its sampler, read by the fragment shader.
vk::raii::DescriptorSetLayout create_cloud_source_layout(const Device &device) {
  try {
    const auto picture = [](std::uint32_t binding) {
      return vk::DescriptorSetLayoutBinding{
          .binding = binding,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eFragment,
      };
    };
    const std::array bindings{picture(0), picture(1), picture(2)};
    return vk::raii::DescriptorSetLayout{
        device.handle(), vk::DescriptorSetLayoutCreateInfo{
                             .bindingCount = static_cast<std::uint32_t>(bindings.size()),
                             .pBindings = bindings.data(),
                         }};
  } catch (...) {
    rethrow_as_gfx_error("describing what the clouds' pass reads");
  }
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
  const std::array numbers{layer.base,  layer.height, layer.cover,     layer.size,  layer.towards,
                           layer.speed, layer.seed,   layer.thickness, layer.wisps, layer.glow};
  if (!std::ranges::all_of(numbers, [](float number) { return std::isfinite(number); })) {
    throw Error{"Every number describing a layer of clouds must be an ordinary number."};
  }
  // A layer with no height would be divided by.
  const float half_height = 0.5F * std::max(layer.height, 1.0F);
  // The way a bearing points: north is -Z, east +X.
  const glm::vec2 drift =
      std::max(layer.speed, 0.0F) * glm::vec2{std::sin(layer.towards), -std::cos(layer.towards)};
  return {
      .centre = {0.0F, layer.base + half_height, 0.0F, std::max(layer.thickness, 0.0F)},
      .half_size = {1.0F, half_height, 1.0F, std::clamp(layer.wisps, 0.0F, 1.0F)},
      .shape = {std::floor(std::clamp(layer.seed, 0.0F, 1000.0F)),
                static_cast<float>(Clouds::steps), std::max(layer.glow, 0.0F), 1.0F},
      .layer = {std::clamp(layer.cover, 0.0F, 1.0F), std::max(layer.size, Clouds::least_cloud_size),
                drift.x, drift.y},
  };
}

CloudSource::CloudSource(const Device &device, const Clouds &clouds, vk::ImageView depths,
                         vk::Sampler sampler) {
  try {
    const vk::raii::Device &handle = device.handle();
    const vk::DescriptorPoolSize room{.type = vk::DescriptorType::eCombinedImageSampler,
                                      .descriptorCount = 3};
    m_pool = vk::raii::DescriptorPool{
        handle, vk::DescriptorPoolCreateInfo{
                    .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                    .maxSets = 1,
                    .poolSizeCount = 1,
                    .pPoolSizes = &room,
                }};
    const vk::DescriptorSetLayout layout = clouds.source_layout();
    m_set = std::move(vk::raii::DescriptorSets{
        handle, vk::DescriptorSetAllocateInfo{
                    .descriptorPool = *m_pool,
                    .descriptorSetCount = 1,
                    .pSetLayouts = &layout,
                }}.front());
    const std::array pictures{
        vk::DescriptorImageInfo{.sampler = sampler,
                                .imageView = depths,
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
        vk::DescriptorImageInfo{.sampler = clouds.noise().sampler(),
                                .imageView = clouds.noise().picture().view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
        vk::DescriptorImageInfo{.sampler = clouds.cover().sampler(),
                                .imageView = clouds.cover().view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
    };
    const std::array writes{
        vk::WriteDescriptorSet{.dstSet = *m_set,
                               .dstBinding = 0,
                               .descriptorCount = 1,
                               .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                               .pImageInfo = &pictures[0]},
        vk::WriteDescriptorSet{.dstSet = *m_set,
                               .dstBinding = 1,
                               .descriptorCount = 1,
                               .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                               .pImageInfo = &pictures[1]},
        vk::WriteDescriptorSet{.dstSet = *m_set,
                               .dstBinding = 2,
                               .descriptorCount = 1,
                               .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                               .pImageInfo = &pictures[2]},
    };
    handle.updateDescriptorSets(writes, nullptr);
  } catch (...) {
    rethrow_as_gfx_error("making what the clouds' pass reads");
  }
}

Clouds::Clouds(const Device &device, const CloudsOptions &options)
    : m_noise{device, options.noise_code}, m_cover{device},
      m_source_layout{create_cloud_source_layout(device)},
      m_pass{device,
             {.code = options.code,
              .target_format = options.target_format,
              .source_layout = *m_source_layout,
              .constants_size = sizeof(CloudConstants),
              .frame_layout = options.frame_layout,
              .blend = ScreenBlend::Veil}} {}

void Clouds::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
                  const CloudSource &source, const Cloud &cloud) const {
  draw(commands, frame, source, CloudConstants::from(cloud));
}

void Clouds::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
                  const CloudSource &source, const CloudLayer &layer) const {
  draw(commands, frame, source, CloudConstants::from(layer));
}

void Clouds::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
                  const CloudSource &source, const CloudConstants &constants) const {
  frame.bind(commands, m_pass.layout());
  m_pass.draw(commands, source.set(), std::as_bytes(std::span{&constants, 1}));
}

} // namespace airship::gfx
