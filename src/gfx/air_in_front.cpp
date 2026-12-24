module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

// The shader's struct is laid out by the same rules, with nothing between
// one field and the next: a matrix, the air's sixteen numbers, and five
// groups of four.
static_assert(sizeof(AirInFrontValues) == (16 + 16 + 5 * 4) * sizeof(float));

constexpr std::size_t half_floats_per_pixel = 4;

vk::raii::DescriptorSetLayout create_air_layout(const Device &device) {
  try {
    const auto binding = [](std::uint32_t number, vk::DescriptorType type) {
      return vk::DescriptorSetLayoutBinding{
          .binding = number,
          .descriptorType = type,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eCompute,
      };
    };
    const std::array bindings{
        binding(0, vk::DescriptorType::eCombinedImageSampler),
        binding(1, vk::DescriptorType::eCombinedImageSampler),
        binding(2, vk::DescriptorType::eUniformBuffer),
        // A picture the shader writes to by a pixel's number, with no
        // sampler: a "storage image".
        binding(3, vk::DescriptorType::eStorageImage),
    };
    return vk::raii::DescriptorSetLayout{
        device.handle(), vk::DescriptorSetLayoutCreateInfo{
                             .bindingCount = static_cast<std::uint32_t>(bindings.size()),
                             .pBindings = bindings.data(),
                         }};
  } catch (...) {
    rethrow_as_gfx_error("describing what the pass that works out the air in front reads");
  }
}

void change_layout(const vk::raii::CommandBuffer &commands, vk::Image image,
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

AirInFront::AirInFront(const Device &device, const SkyTables &tables,
                       const AirInFrontOptions &options)
    : m_device{&device},
      m_table{device,
              {.extent = {.width = side, .height = side},
               .format = vk::Format::eR16G16B16A16Sfloat,
               // Written by the compute pass, read by the shaders that draw,
               // and copied out by read_back.
               .usage = vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled |
                        vk::ImageUsageFlagBits::eTransferSrc,
               .depth = slices}},
      // Blending, and held to the edges, in all three directions: what a
      // cube's sampler is too.
      m_sampler{create_cube_sampler(device)}, m_layout{create_air_layout(device)},
      m_pass{device, {.code = options.code, .layout = *m_layout}} {
  if (options.slots == 0) {
    throw Error{"The air in front needs values for at least one frame in flight."};
  }
  try {
    const vk::raii::Device &handle = device.handle();
    const auto slots = static_cast<std::uint32_t>(options.slots);
    const std::array sizes{
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eUniformBuffer,
                               .descriptorCount = slots},
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eCombinedImageSampler,
                               .descriptorCount = 2 * slots},
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eStorageImage, .descriptorCount = slots},
    };
    m_pool = vk::raii::DescriptorPool{
        handle, vk::DescriptorPoolCreateInfo{
                    // The sets are freed one by one when the table is destroyed.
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
                                .imageView = tables.transmittance().view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
        vk::DescriptorImageInfo{.sampler = tables.sampler(),
                                .imageView = tables.multiple_scattering().view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
    };
    // A picture that is written to by a pixel's number is in the "general"
    // layout while it is, the one layout that allows it.
    const vk::DescriptorImageInfo written{.imageView = m_table.view(),
                                          .imageLayout = vk::ImageLayout::eGeneral};
    for (std::size_t slot = 0; slot < options.slots; ++slot) {
      const Buffer &values = m_values.emplace_back(device, sizeof(AirInFrontValues),
                                                   vk::BufferUsageFlagBits::eUniformBuffer);
      const vk::DescriptorBufferInfo buffer{
          .buffer = values.handle(), .offset = 0, .range = sizeof(AirInFrontValues)};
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
          vk::WriteDescriptorSet{.dstSet = *m_sets[slot],
                                 .dstBinding = 3,
                                 .descriptorCount = 1,
                                 .descriptorType = vk::DescriptorType::eStorageImage,
                                 .pImageInfo = &written},
      };
      handle.updateDescriptorSets(writes, nullptr);
    }
  } catch (...) {
    rethrow_as_gfx_error("making what the pass that works out the air in front reads");
  }
}

void AirInFront::fill(const vk::raii::CommandBuffer &commands, std::size_t slot,
                      const Atmosphere &air, const AirInFrontView &view, const Sun &sun) {
  if (slot >= m_values.size()) {
    throw Error{std::format(
        "The air in front has values for {} frames in flight; it was asked for slot {}.",
        m_values.size(), slot)};
  }
  const std::optional<glm::vec3> towards_sun = one_unit_long(sun.towards);
  if (!towards_sun) {
    throw Error{"The sun needs a direction: its `towards` has no length."};
  }
  const AirInFrontValues values{
      .from_screen = from_screen_about(view.view_projection, view.eye),
      .air = atmosphere_constants(air),
      // The world's lengths are metres, the air's kilometres. Below the
      // ground is taken as on it.
      .eye = {view.eye, air.ground_radius + (std::max(view.eye.y, 0.0F) / 1000.0F)},
      .towards_sun = {*towards_sun, std::max(view.reach, 1.0F) / 1000.0F},
      .sun_light = {sky_light_as_drawn(sun), 0.0F},
      .towards_moon = {sun.moon
                           ? one_unit_long(sun.moon->towards).value_or(glm::vec3{0.0F, -1.0F, 0.0F})
                           : glm::vec3{0.0F, -1.0F, 0.0F},
                       sun.moon ? std::clamp(sun.moon->air_colour, 0.0F, 1.0F) : 0.0F},
      .moon_light = {moon_sky_light_as_drawn(sun), 0.0F},
  };
  m_values[slot].write(std::as_bytes(std::span{&values, 1}));

  // What the table held is not wanted: every place is written. It was last
  // read by a fragment shader, or copied by read_back, and that must be over
  // before the writing starts.
  change_layout(commands, m_table.handle(),
                {.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader |
                                 vk::PipelineStageFlagBits2::eCopy,
                 .dstStageMask = vk::PipelineStageFlagBits2::eComputeShader,
                 .dstAccessMask = vk::AccessFlagBits2::eShaderStorageWrite,
                 .oldLayout = vk::ImageLayout::eUndefined,
                 .newLayout = vk::ImageLayout::eGeneral});
  // The shader's groups are 8 by 8 (its `numthreads`), and each run fills a
  // whole row of the table from front to back.
  constexpr std::uint32_t group = 8;
  m_pass.run(commands, *m_sets[slot], {side / group, side / group, 1});
  change_layout(commands, m_table.handle(),
                {.srcStageMask = vk::PipelineStageFlagBits2::eComputeShader,
                 .srcAccessMask = vk::AccessFlagBits2::eShaderStorageWrite,
                 .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                 .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                 .oldLayout = vk::ImageLayout::eGeneral,
                 .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
}

namespace {

// How far in a distance is, counted in slices: 1 at the first slice's far
// end, and `slices` at the reach and beyond.
float slices_in(float distance, float reach) {
  return static_cast<float>(AirInFront::slices) *
         std::sqrt(std::clamp(distance / std::max(reach, 1.0F), 0.0F, 1.0F));
}

} // namespace

float AirInFront::depth_of(float distance, float reach) {
  return (std::max(slices_in(distance, reach), 1.0F) - 0.5F) / static_cast<float>(slices);
}

float AirInFront::share_of_first(float distance, float reach) {
  const float in = std::min(slices_in(distance, reach), 1.0F);
  return in * in;
}

std::vector<glm::vec4> AirInFront::read_back() const {
  const std::size_t pixel_count = std::size_t{side} * side * slices;
  Buffer buffer{*m_device, pixel_count * half_floats_per_pixel * sizeof(std::uint16_t),
                vk::BufferUsageFlagBits::eTransferDst};
  const vk::Image image = m_table.handle();
  run_commands(*m_device, [&](const vk::raii::CommandBuffer &commands) {
    change_layout(commands, image,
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
            .imageExtent = {.width = side, .height = side, .depth = slices},
        });
    change_layout(commands, image,
                  {.srcStageMask = vk::PipelineStageFlagBits2::eCopy,
                   .srcAccessMask = vk::AccessFlagBits2::eTransferRead,
                   .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                   .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                   .oldLayout = vk::ImageLayout::eTransferSrcOptimal,
                   .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
  });
  std::vector<glm::vec4> places;
  places.reserve(pixel_count);
  const std::span<const std::byte> bytes = buffer.bytes();
  for (std::size_t pixel = 0; pixel < pixel_count; ++pixel) {
    std::array<std::uint16_t, half_floats_per_pixel> halves{};
    std::memcpy(halves.data(), &bytes[pixel * sizeof(halves)], sizeof(halves));
    places.emplace_back(from_half_float(halves[0]), from_half_float(halves[1]),
                        from_half_float(halves[2]), from_half_float(halves[3]));
  }
  return places;
}

namespace {

// No light, and all of what is behind.
constexpr glm::vec4 no_air{0.0F, 0.0F, 0.0F, 1.0F};

} // namespace

PlainAir::PlainAir(const Device &device, std::span<const glm::vec4> slices)
    : m_table{device,
              {.extent = {.width = 1, .height = 1},
               .format = vk::Format::eR16G16B16A16Sfloat,
               .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst,
               .depth = static_cast<std::uint32_t>(std::max(slices.size(), std::size_t{1}))}},
      m_sampler{create_cube_sampler(device)} {
  // The numbers as the table holds them, four 16-bit floats to a place, are
  // written to a buffer and copied from there into the picture.
  const std::span<const glm::vec4> held = slices.empty() ? std::span{&no_air, 1} : slices;
  std::vector<std::uint16_t> halves;
  halves.reserve(held.size() * half_floats_per_pixel);
  for (const glm::vec4 &slice : held) {
    for (int part = 0; part < 4; ++part) {
      halves.push_back(half_float(slice[part]));
    }
  }
  Buffer buffer{device, halves.size() * sizeof(std::uint16_t),
                vk::BufferUsageFlagBits::eTransferSrc};
  buffer.write(std::as_bytes(std::span{halves}));
  const vk::Image image = m_table.handle();
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    change_layout(commands, image,
                  {.dstStageMask = vk::PipelineStageFlagBits2::eCopy,
                   .dstAccessMask = vk::AccessFlagBits2::eTransferWrite,
                   .oldLayout = vk::ImageLayout::eUndefined,
                   .newLayout = vk::ImageLayout::eTransferDstOptimal});
    commands.copyBufferToImage(
        buffer.handle(), image, vk::ImageLayout::eTransferDstOptimal,
        vk::BufferImageCopy{
            .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
            .imageExtent = {.width = 1, .height = 1, .depth = m_table.depth()},
        });
    change_layout(commands, image,
                  {.srcStageMask = vk::PipelineStageFlagBits2::eCopy,
                   .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
                   .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                   .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                   .oldLayout = vk::ImageLayout::eTransferDstOptimal,
                   .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
  });
}

} // namespace airship::gfx
