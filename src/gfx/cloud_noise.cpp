module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

// The shader's groups are 4 by 4 by 4 (its `numthreads`).
constexpr std::uint32_t group = 4;
static_assert(CloudNoise::size % group == 0);

// Three whole numbers and a fourth to tell one use from another, scrambled
// into one that looks random: shaders/cloud-noise.slang's `scrambled`, step
// for step. Unsigned multiplication drops what does not fit in 32 bits, as
// the GPU's does.
std::uint32_t scrambled(glm::uvec3 cell, std::uint32_t salt) {
  std::uint32_t h = (cell.x * 0x9E3779B1U) ^ (cell.y * 0x85EBCA77U) ^ (cell.z * 0xC2B2AE3DU) ^
                    (salt * 0x27D4EB2FU);
  h ^= h >> 15U;
  h *= 0x2C1B3C6DU;
  h ^= h >> 12U;
  h *= 0x297A2D39U;
  h ^= h >> 15U;
  return h;
}

// The same as a number from 0 up to, but not reaching, 1.
float random(glm::uvec3 cell, std::uint32_t salt) {
  return static_cast<float>(scrambled(cell, salt) >> 8U) * (1.0F / 16777216.0F);
}

// Which cell of a grid `cells` across a whole number of cells from the
// corner is in, counting round past either edge.
glm::uvec3 wrapped(glm::ivec3 cell, std::uint32_t cells) {
  const auto count = static_cast<int>(cells);
  const auto round = [&](int along) {
    return static_cast<std::uint32_t>(((along % count) + count) % count);
  };
  return {round(cell.x), round(cell.y), round(cell.z)};
}

float value_noise(glm::vec3 place, std::uint32_t cells, std::uint32_t salt) {
  const glm::vec3 corner = glm::floor(place);
  const glm::vec3 within = place - corner;
  const glm::vec3 blend = within * within * (3.0F - 2.0F * within);
  const glm::uvec3 low = wrapped(glm::ivec3{corner}, cells);
  const glm::uvec3 high = wrapped(glm::ivec3{corner} + 1, cells);
  const auto along_x = [&](std::uint32_t y, std::uint32_t z) {
    return glm::mix(random({low.x, y, z}, salt), random({high.x, y, z}, salt), blend.x);
  };
  return glm::mix(glm::mix(along_x(low.y, low.z), along_x(high.y, low.z), blend.y),
                  glm::mix(along_x(low.y, high.z), along_x(high.y, high.z), blend.y), blend.z);
}

float worley_noise(glm::vec3 place, std::uint32_t cells, std::uint32_t salt) {
  const glm::ivec3 home{glm::floor(place)};
  float nearest = 1.0F;
  for (int z = -1; z <= 1; ++z) {
    for (int y = -1; y <= 1; ++y) {
      for (int x = -1; x <= 1; ++x) {
        const glm::ivec3 cell = home + glm::ivec3{x, y, z};
        const glm::uvec3 round = wrapped(cell, cells);
        const glm::vec3 point =
            glm::vec3{cell} +
            glm::vec3{random(round, salt), random(round, salt + 1), random(round, salt + 2)};
        const glm::vec3 apart = point - place;
        nearest = std::min(nearest, glm::dot(apart, apart));
      }
    }
  }
  return 1.0F - std::sqrt(nearest);
}

vk::raii::Sampler create_repeating_sampler(const Device &device) {
  try {
    return vk::raii::Sampler{device.handle(), vk::SamplerCreateInfo{
                                                  .magFilter = vk::Filter::eLinear,
                                                  .minFilter = vk::Filter::eLinear,
                                                  .mipmapMode = vk::SamplerMipmapMode::eNearest,
                                                  // Past an edge, go on from the other side.
                                                  .addressModeU = vk::SamplerAddressMode::eRepeat,
                                                  .addressModeV = vk::SamplerAddressMode::eRepeat,
                                                  .addressModeW = vk::SamplerAddressMode::eRepeat,
                                                  .maxLod = 0.0F,
                                              }};
  } catch (...) {
    rethrow_as_gfx_error("creating the sampler the cloud noise is read by");
  }
}

void change_noise_layout(const vk::raii::CommandBuffer &commands, vk::Image image,
                         const vk::ImageMemoryBarrier2 &change) {
  vk::ImageMemoryBarrier2 barrier = change;
  barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.image = image;
  barrier.subresourceRange = {
      .aspectMask = vk::ImageAspectFlagBits::eColor, .levelCount = 1, .layerCount = 1};
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

} // namespace

glm::vec4 cloud_noise_at(glm::ivec3 place) {
  const glm::vec3 at =
      (glm::vec3{wrapped(place, CloudNoise::size)} + 0.5F) / static_cast<float>(CloudNoise::size);
  const float soft = (8.0F * value_noise(at * 4.0F, 4, 1) + 4.0F * value_noise(at * 8.0F, 8, 2) +
                      2.0F * value_noise(at * 16.0F, 16, 3) + value_noise(at * 32.0F, 32, 4)) /
                     15.0F;
  return {soft, worley_noise(at * 5.0F, 5, 10), worley_noise(at * 11.0F, 11, 20),
          worley_noise(at * 23.0F, 23, 30)};
}

CloudNoise::CloudNoise(const Device &device, std::span<const std::uint32_t> code)
    : m_device{&device},
      m_picture{device,
                {.extent = {.width = size, .height = size},
                 .format = vk::Format::eR8G8B8A8Unorm,
                 // Written by the compute pass, read by the shaders that draw
                 // clouds, and copied out by read_back.
                 .usage = vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled |
                          vk::ImageUsageFlagBits::eTransferSrc,
                 .depth = size}},
      m_sampler{create_repeating_sampler(device)} {
  try {
    // Everything but the picture and its sampler is only needed while the
    // block is filled, and goes when this is done.
    const vk::raii::Device &handle = device.handle();
    const vk::DescriptorSetLayoutBinding binding{
        .binding = 0,
        .descriptorType = vk::DescriptorType::eStorageImage,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eCompute,
    };
    const vk::raii::DescriptorSetLayout layout{
        handle, vk::DescriptorSetLayoutCreateInfo{.bindingCount = 1, .pBindings = &binding}};
    const ComputePass pass{device, {.code = code, .layout = *layout}};
    const vk::DescriptorPoolSize room{.type = vk::DescriptorType::eStorageImage,
                                      .descriptorCount = 1};
    const vk::raii::DescriptorPool pool{
        handle, vk::DescriptorPoolCreateInfo{
                    .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                    .maxSets = 1,
                    .poolSizeCount = 1,
                    .pPoolSizes = &room,
                }};
    const vk::raii::DescriptorSets sets{handle, vk::DescriptorSetAllocateInfo{
                                                    .descriptorPool = *pool,
                                                    .descriptorSetCount = 1,
                                                    .pSetLayouts = &*layout,
                                                }};
    const vk::DescriptorImageInfo written{.imageView = m_picture.view(),
                                          .imageLayout = vk::ImageLayout::eGeneral};
    handle.updateDescriptorSets(
        vk::WriteDescriptorSet{.dstSet = *sets.front(),
                               .dstBinding = 0,
                               .descriptorCount = 1,
                               .descriptorType = vk::DescriptorType::eStorageImage,
                               .pImageInfo = &written},
        nullptr);
    const vk::Image image = m_picture.handle();
    run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
      change_noise_layout(commands, image,
                          {.dstStageMask = vk::PipelineStageFlagBits2::eComputeShader,
                           .dstAccessMask = vk::AccessFlagBits2::eShaderStorageWrite,
                           .oldLayout = vk::ImageLayout::eUndefined,
                           .newLayout = vk::ImageLayout::eGeneral});
      pass.run(commands, *sets.front(), {size / group, size / group, size / group});
      change_noise_layout(commands, image,
                          {.srcStageMask = vk::PipelineStageFlagBits2::eComputeShader,
                           .srcAccessMask = vk::AccessFlagBits2::eShaderStorageWrite,
                           .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                           .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                           .oldLayout = vk::ImageLayout::eGeneral,
                           .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
    });
  } catch (...) {
    rethrow_as_gfx_error("filling the cloud noise");
  }
}

std::vector<std::array<std::uint8_t, 4>> CloudNoise::read_back() const {
  const std::size_t count = std::size_t{size} * size * size;
  Buffer buffer{*m_device, count * 4, vk::BufferUsageFlagBits::eTransferDst};
  const vk::Image image = m_picture.handle();
  run_commands(*m_device, [&](const vk::raii::CommandBuffer &commands) {
    change_noise_layout(commands, image,
                        {.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                         .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                         .dstStageMask = vk::PipelineStageFlagBits2::eCopy,
                         .dstAccessMask = vk::AccessFlagBits2::eTransferRead,
                         .oldLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
                         .newLayout = vk::ImageLayout::eTransferSrcOptimal});
    commands.copyImageToBuffer(
        image, vk::ImageLayout::eTransferSrcOptimal, buffer.handle(),
        vk::BufferImageCopy{
            .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
            .imageExtent = {.width = size, .height = size, .depth = size},
        });
    change_noise_layout(commands, image,
                        {.srcStageMask = vk::PipelineStageFlagBits2::eCopy,
                         .srcAccessMask = vk::AccessFlagBits2::eTransferRead,
                         .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                         .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                         .oldLayout = vk::ImageLayout::eTransferSrcOptimal,
                         .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
  });
  std::vector<std::array<std::uint8_t, 4>> places(count);
  std::memcpy(places.data(), buffer.bytes().data(), count * 4);
  return places;
}

} // namespace airship::gfx
