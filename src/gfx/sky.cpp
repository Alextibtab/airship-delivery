module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

// The shader's struct is 16 numbers of four bytes, and the pass is built for
// exactly as many bytes as this one has, so nothing may come between them.
static_assert(sizeof(AtmosphereConstants) == 16 * sizeof(float));
static_assert(sizeof(SkyViewConstants) == 18 * sizeof(float));
static_assert(sizeof(SkyValues) % 16 == 0);

// Changes a table's layout (renderer.cpp explains layouts and barriers).
void change_layout(const vk::raii::CommandBuffer &commands, vk::Image image, vk::ImageLayout from,
                   vk::ImageLayout to, vk::PipelineStageFlags2 stage_before,
                   vk::AccessFlags2 access_before, vk::PipelineStageFlags2 stage_after,
                   vk::AccessFlags2 access_after) {
  const vk::ImageMemoryBarrier2 barrier{
      .srcStageMask = stage_before,
      .srcAccessMask = access_before,
      .dstStageMask = stage_after,
      .dstAccessMask = access_after,
      .oldLayout = from,
      .newLayout = to,
      .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
      .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
      .image = image,
      .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                           .levelCount = 1,
                           .layerCount = 1},
  };
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

vk::raii::Sampler create_table_sampler(const Device &device) {
  try {
    return vk::raii::Sampler{device.handle(),
                             vk::SamplerCreateInfo{
                                 .magFilter = vk::Filter::eLinear,
                                 .minFilter = vk::Filter::eLinear,
                                 .mipmapMode = vk::SamplerMipmapMode::eNearest,
                                 .addressModeU = vk::SamplerAddressMode::eClampToEdge,
                                 .addressModeV = vk::SamplerAddressMode::eClampToEdge,
                                 .addressModeW = vk::SamplerAddressMode::eClampToEdge,
                             }};
  } catch (...) {
    rethrow_as_gfx_error("creating the sky tables' sampler");
  }
}

Image table_image(const Device &device, vk::Extent2D extent) {
  return Image{device,
               {.extent = extent,
                .format = sky_table_format,
                // Drawn to, read by the sky's other passes, and copied out of
                // by tests.
                .usage = vk::ImageUsageFlagBits::eColorAttachment |
                         vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferSrc}};
}

// Fills the whole of `table` with one draw of `pass`, reading `source` if it
// is given.
void fill(const vk::raii::CommandBuffer &commands, const ScreenPass &pass, const Image &table,
          std::span<const std::byte> constants, const ScreenSource *source = nullptr) {
  // What the table held is not wanted: every pixel is drawn. It may have been
  // read since it was last filled, by a fragment shader or by a copy (a test
  // copies tables out), and that reading must be over before the drawing
  // starts.
  change_layout(commands, table.handle(), vk::ImageLayout::eUndefined,
                vk::ImageLayout::eColorAttachmentOptimal,
                vk::PipelineStageFlagBits2::eFragmentShader | vk::PipelineStageFlagBits2::eCopy, {},
                vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                vk::AccessFlagBits2::eColorAttachmentWrite);
  const vk::RenderingAttachmentInfo attachment{
      .imageView = table.view(),
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eDontCare,
      .storeOp = vk::AttachmentStoreOp::eStore,
  };
  const vk::Extent2D extent = table.extent();
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = {.extent = extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &attachment,
  });
  commands.setViewport(0, vk::Viewport{
                              .width = static_cast<float>(extent.width),
                              .height = static_cast<float>(extent.height),
                              .minDepth = 0.0F,
                              .maxDepth = 1.0F,
                          });
  commands.setScissor(0, vk::Rect2D{.extent = extent});
  if (source != nullptr) {
    pass.draw(commands, *source, constants);
  } else {
    pass.draw(commands, constants);
  }
  commands.endRendering();
  change_layout(
      commands, table.handle(), vk::ImageLayout::eColorAttachmentOptimal,
      vk::ImageLayout::eShaderReadOnlyOptimal, vk::PipelineStageFlagBits2::eColorAttachmentOutput,
      vk::AccessFlagBits2::eColorAttachmentWrite,
      // The passes that draw read the tables, and so does the compute pass
      // that works out the air in front of the scene (AirInFront).
      vk::PipelineStageFlagBits2::eFragmentShader | vk::PipelineStageFlagBits2::eComputeShader,
      vk::AccessFlagBits2::eShaderSampledRead);
}

} // namespace

AtmosphereConstants atmosphere_constants(const Atmosphere &atmosphere) {
  return {
      .rayleigh_scattering = atmosphere.rayleigh_scattering,
      .rayleigh_height = atmosphere.rayleigh_height,
      .ozone_absorption = atmosphere.ozone_absorption,
      .mie_height = atmosphere.mie_height,
      .ground_radius = atmosphere.ground_radius,
      .top_radius = atmosphere.top_radius,
      .mie_scattering = atmosphere.mie_scattering,
      .mie_absorption = atmosphere.mie_absorption,
      .ozone_centre = atmosphere.ozone_centre,
      .ozone_half_width = atmosphere.ozone_half_width,
      .ground_albedo = atmosphere.ground_albedo,
      .mie_asymmetry = atmosphere.mie_asymmetry,
  };
}

SkyTables::SkyTables(const Device &device, const SkyTablesOptions &options)
    : m_sampler{create_table_sampler(device)}, m_one_table{create_screen_source_layout(device, 1)},
      m_transmittance_pass{device,
                           {.code = options.transmittance_code,
                            .target_format = sky_table_format,
                            // It reads no picture: the air is all it needs.
                            .source_layout = {},
                            .constants_size = sizeof(AtmosphereConstants)}},
      m_transmittance{table_image(device, transmittance_table_extent)},
      m_multiple_scattering_pass{device,
                                 {.code = options.multiple_scattering_code,
                                  .target_format = sky_table_format,
                                  .source_layout = *m_one_table,
                                  .constants_size = sizeof(AtmosphereConstants)}},
      m_multiple_scattering{table_image(device, multiple_scattering_table_extent)},
      m_transmittance_source{device, *m_one_table, m_transmittance.view(), *m_sampler},
      m_two_tables{create_screen_source_layout(device, 2)},
      m_sky_view_pass{device,
                      {.code = options.sky_view_code,
                       .target_format = sky_table_format,
                       .source_layout = *m_two_tables,
                       .constants_size = sizeof(SkyViewConstants)}},
      m_sky_view{table_image(device, sky_view_table_extent)},
      m_moon_view{table_image(device, sky_view_table_extent)},
      m_both_sources{device, *m_two_tables,
                     std::array{m_transmittance.view(), m_multiple_scattering.view()}, *m_sampler} {
}

void SkyTables::draw(const vk::raii::CommandBuffer &commands, const Atmosphere &atmosphere) const {
  check(atmosphere);
  const AtmosphereConstants constants = atmosphere_constants(atmosphere);
  const auto bytes = std::as_bytes(std::span{&constants, 1});
  // The transmittance first: the multiple scattering reads it, and fill
  // leaves it ready for that.
  fill(commands, m_transmittance_pass, m_transmittance, bytes);
  fill(commands, m_multiple_scattering_pass, m_multiple_scattering, bytes, &m_transmittance_source);
}

void SkyTables::draw_view(const vk::raii::CommandBuffer &commands, const Atmosphere &atmosphere,
                          float height, float cos_sun) const {
  check(atmosphere);
  const SkyViewConstants constants{
      .air = atmosphere_constants(atmosphere),
      .radius = atmosphere.ground_radius + height,
      .cos_sun = std::clamp(cos_sun, -1.0F, 1.0F),
  };
  fill(commands, m_sky_view_pass, m_sky_view, std::as_bytes(std::span{&constants, 1}),
       &m_both_sources);
}

vk::raii::DescriptorSetLayout create_sky_layout(const Device &device) {
  try {
    const auto picture = [](std::uint32_t binding) {
      return vk::DescriptorSetLayoutBinding{
          .binding = binding,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eFragment,
      };
    };
    const std::array bindings{
        picture(0),
        picture(1),
        picture(3),
        vk::DescriptorSetLayoutBinding{
            .binding = 2,
            .descriptorType = vk::DescriptorType::eUniformBuffer,
            .descriptorCount = 1,
            .stageFlags = vk::ShaderStageFlagBits::eFragment,
        },
    };
    return vk::raii::DescriptorSetLayout{
        device.handle(), vk::DescriptorSetLayoutCreateInfo{
                             .bindingCount = static_cast<std::uint32_t>(bindings.size()),
                             .pBindings = bindings.data(),
                         }};
  } catch (...) {
    rethrow_as_gfx_error("describing what the sky's pass reads");
  }
}

glm::vec3 sky_light_of(const Sun &sun) {
  // The tables hold the air's light for a sun that sends one unit of light
  // onto a surface facing it. Sun::colour is what a white matt surface makes
  // of the sun's light, which is one part in pi of what arrives, so the light
  // arriving is pi times it (as shaders/lighting.slang has it, lit_by).
  return glm::max(sun.colour, glm::vec3{0.0F}) * std::numbers::pi_v<float>;
}

glm::vec3 moon_sky_light_of(const Sun &sun) {
  if (!sun.moon) {
    return glm::vec3{0.0F};
  }
  return glm::max(sun.moon->colour, glm::vec3{0.0F}) * std::numbers::pi_v<float>;
}

glm::vec3 sky_light_as_drawn(const Sun &sun) {
  return sky_light_of(sun) * sun.style.sky_tint * sun.style.sky_brightness;
}

glm::vec3 moon_sky_light_as_drawn(const Sun &sun) {
  if (!sun.moon) {
    return glm::vec3{0.0F};
  }
  // The glow is a matter of looks, as the style is: the sky drawn has it,
  // and the sky that lights the scene (SkyPicture) does not.
  return moon_sky_light_of(sun) * std::max(sun.moon->sky_glow, 0.0F) * sun.style.sky_tint *
         sun.style.sky_brightness;
}

Sky::Sky(const Device &device, const SkyOptions &options)
    : m_tables{device,
               {.transmittance_code = options.transmittance_code,
                .multiple_scattering_code = options.multiple_scattering_code,
                .sky_view_code = options.sky_view_code}},
      m_layout{create_sky_layout(device)}, m_pass{device,
                                                  {.code = options.sky_code,
                                                   .target_format = options.target_format,
                                                   .source_layout = *m_layout,
                                                   .constants_size = 0}} {
  if (options.slots == 0) {
    throw Error{"The sky needs values for at least one frame in flight."};
  }
  try {
    const vk::raii::Device &handle = device.handle();
    const auto slots = static_cast<std::uint32_t>(options.slots);
    const std::array sizes{
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eUniformBuffer,
                               .descriptorCount = slots},
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eCombinedImageSampler,
                               .descriptorCount = 3 * slots},
    };
    m_pool = vk::raii::DescriptorPool{
        handle, vk::DescriptorPoolCreateInfo{
                    // The sets are freed one by one when the sky is destroyed.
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
        vk::DescriptorImageInfo{.sampler = m_tables.sampler(),
                                .imageView = m_tables.sky_view().view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
        vk::DescriptorImageInfo{.sampler = m_tables.sampler(),
                                .imageView = m_tables.transmittance().view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
        vk::DescriptorImageInfo{.sampler = m_tables.sampler(),
                                .imageView = m_tables.moon_view().view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
    };
    for (std::size_t slot = 0; slot < options.slots; ++slot) {
      const Buffer &values =
          m_values.emplace_back(device, sizeof(SkyValues), vk::BufferUsageFlagBits::eUniformBuffer);
      const vk::DescriptorBufferInfo buffer{
          .buffer = values.handle(), .offset = 0, .range = sizeof(SkyValues)};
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
                                 .dstBinding = 3,
                                 .descriptorCount = 1,
                                 .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                                 .pImageInfo = &pictures[2]},
          vk::WriteDescriptorSet{.dstSet = *m_sets[slot],
                                 .dstBinding = 2,
                                 .descriptorCount = 1,
                                 .descriptorType = vk::DescriptorType::eUniformBuffer,
                                 .pBufferInfo = &buffer},
      };
      handle.updateDescriptorSets(writes, nullptr);
    }
  } catch (...) {
    rethrow_as_gfx_error("making what the sky's pass reads");
  }
}

void Sky::prepare(const vk::raii::CommandBuffer &commands, const Atmosphere &air, glm::vec3 eye,
                  glm::vec3 towards_sun, std::optional<glm::vec3> towards_moon) {
  if (!m_made_for || *m_made_for != air) {
    m_tables.draw(commands, air);
    m_made_for = air;
  }
  // The world's lengths are metres, the air's kilometres. Below the ground
  // is taken as on it.
  const float height = std::max(eye.y, 0.0F) / 1000.0F;
  const std::optional<glm::vec3> towards = one_unit_long(towards_sun);
  if (!towards) {
    throw Error{"The sun needs a direction: its `towards` has no length."};
  }
  m_tables.draw_view(commands, air, height, towards->y);
  // The moon's table is made whether or not there is a moon: the pass reads
  // it either way, and must find it in the layout for reading. Without a
  // moon it is never shown.
  m_tables.draw_moon_view(
      commands, air, height,
      towards_moon ? one_unit_long(*towards_moon).value_or(glm::vec3{0.0F, -1.0F, 0.0F}).y : -1.0F);
}

void SkyTables::draw_moon_view(const vk::raii::CommandBuffer &commands,
                               const Atmosphere &atmosphere, float height, float cos_moon) const {
  check(atmosphere);
  const SkyViewConstants constants{
      .air = atmosphere_constants(atmosphere),
      .radius = atmosphere.ground_radius + height,
      .cos_sun = std::clamp(cos_moon, -1.0F, 1.0F),
  };
  fill(commands, m_sky_view_pass, m_moon_view, std::as_bytes(std::span{&constants, 1}),
       &m_both_sources);
}

void Sky::draw(const vk::raii::CommandBuffer &commands, std::size_t slot,
               const glm::mat4 &view_projection, glm::vec3 eye, const Sun &sun, float time) {
  if (slot >= m_values.size()) {
    throw Error{std::format("The sky has values for {} frames in flight; it was asked for slot {}.",
                            m_values.size(), slot)};
  }
  if (!m_made_for) {
    throw Error{"The sky cannot be drawn before its tables have been prepared."};
  }
  const Atmosphere &air = *m_made_for;
  SkyValues values{
      .from_screen = from_screen_about(view_projection, eye),
      .eye = {eye, air.ground_radius + (std::max(eye.y, 0.0F) / 1000.0F)},
      .towards_sun = {one_unit_long(sun.towards).value_or(glm::vec3{0.0F, 1.0F, 0.0F}),
                      std::cos(sun_angular_radius * std::clamp(sun.style.disc_size, 0.0F, 100.0F))},
      .sky_light = {sky_light_as_drawn(sun), air.ground_radius},
      // The real sun's light arriving, spread over the patch of sky the real
      // sun covers, 2 pi (1 - cos radius) steradians: drawn bigger, it is as
      // bright, not dimmer.
      .disc_light = {sky_light_of(sun) * sun.style.disc_brightness /
                         (2.0F * std::numbers::pi_v<float> * (1.0F - std::cos(sun_angular_radius))),
                     air.top_radius},
  };
  const auto patch = [](float radius) {
    return 2.0F * std::numbers::pi_v<float> * (1.0F - std::cos(radius));
  };
  if (sun.moon) {
    const Moon &moon = *sun.moon;
    values.moon_towards = {
        one_unit_long(moon.towards).value_or(glm::vec3{0.0F, -1.0F, 0.0F}),
        std::cos(moon_angular_radius * std::clamp(moon.disc_size, 0.0F, 100.0F))};
    values.moon_sky = {moon_sky_light_as_drawn(sun), 1.0F};
    values.moon_air = {std::clamp(moon.air_colour, 0.0F, 1.0F), 0.0F, 0.0F, 0.0F};
    // As the sun's: the real moon's light arriving, pi times its colour,
    // over the real moon's patch of sky.
    values.moon_disc = {moon.colour * std::numbers::pi_v<float> * moon.disc_tint *
                            moon.disc_brightness / patch(moon_angular_radius),
                        std::clamp(moon.phase, 0.0F, 1.0F)};
  }
  if (sun.stars) {
    const Stars &stars = *sun.stars;
    const float shown = stars_shown(stars, sky_angles(sun.towards).elevation);
    // About two thousand stars at a density of 1: 64 cells to a side of
    // each of the cube's six faces, a twelfth of them with a star. The
    // chance is held below two thirds, which is about eight times as many.
    constexpr float cells = 64.0F;
    const float chance = std::clamp(0.08F * stars.density, 0.0F, 0.65F);
    values.stars = {std::max(stars.brightness, 0.0F) * shown, cells, chance,
                    std::clamp(stars.twinkle, 0.0F, 1.0F)};
    values.star_tint = {glm::max(stars.tint, glm::vec3{0.0F}), std::max(stars.twinkle_speed, 0.0F)};
  }
  values.time = {time, 0.0F, 0.0F, 0.0F};
  m_values[slot].write(std::as_bytes(std::span{&values, 1}));
  m_pass.draw(commands, *m_sets[slot]);
}

} // namespace airship::gfx
