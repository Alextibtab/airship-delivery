module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

// `[[vk::binding(0, 0)]]` in shaders/mesh.slang: binding 0 of the frame's set.
constexpr std::uint32_t constants_binding = 0;
// `[[vk::binding(1, 0)]]` in shaders/mesh-inputs.slang: the picture of the
// surroundings, a cube map with its sampler.
constexpr std::uint32_t surroundings_binding = 1;
// `[[vk::binding(2, 0)]]` there: the sun's map, with its sampler.
constexpr std::uint32_t shadow_binding = 2;
// The air in front of the scene (`air_in_front` in the shaders).
constexpr std::uint32_t air_binding = 3;
// The clouds' shade (`cloud_shade` in the shaders).
constexpr std::uint32_t shade_binding = 4;

} // namespace

// The same direction, one unit long; or nothing, if it has no length to speak
// of (all zeros) or is not made of real numbers.
//
// The length is worked out with doubles. Squaring a very long or a very short
// float gives infinity or zero, and a direction that is merely long or short
// would be turned away as if it had no length.
std::optional<glm::vec3> one_unit_long(glm::vec3 direction) {
  const auto x = static_cast<double>(direction.x);
  const auto y = static_cast<double>(direction.y);
  const auto z = static_cast<double>(direction.z);
  const double length = std::sqrt(x * x + y * y + z * z);
  // Written this way round so that "not a number" fails it too.
  if (!(length > 0.0) || !std::isfinite(length)) {
    return std::nullopt;
  }
  return glm::vec3{static_cast<float>(x / length), static_cast<float>(y / length),
                   static_cast<float>(z / length)};
}

glm::vec3 direction_towards(SkyAngles angles) {
  // The elevation splits the unit length between "up" and "along the ground",
  // and the bearing splits the ground part between east (+X) and north (-Z).
  const float along_ground = std::cos(angles.elevation);
  return {
      along_ground * std::sin(angles.bearing),
      std::sin(angles.elevation),
      -along_ground * std::cos(angles.bearing),
  };
}

Sun sun_on_scene(const Sun &sun, glm::vec3 eye) {
  if (!sun.air) {
    return sun;
  }
  Sun lit = sun;
  // The world's lengths are metres and the air's kilometres. The same height
  // the sky is drawn from (gfx::Sky).
  const float height = std::max(eye.y, 0.0F) / 1000.0F;
  const std::optional<glm::vec3> towards = one_unit_long(sun.towards);
  if (!towards) {
    throw Error{"The sun needs a direction: its `towards` has no length."};
  }
  const glm::vec3 through = transmittance_to_top(*sun.air, height, towards->y);
  const float amount = std::clamp(sun.style.air_on_sunlight, 0.0F, 1.0F);
  lit.colour = sun.colour * glm::mix(glm::vec3{1.0F}, through, amount);
  const SkyAngles angles = sky_angles(sun.towards);
  if (sun.style.lowest_light > 0.0F && angles.elevation < sun.style.lowest_light) {
    lit.towards =
        direction_towards({.bearing = angles.bearing, .elevation = sun.style.lowest_light});
  }
  return lit;
}

// How bright a colour looks: the share each of red, green and blue has in it
// (Rec. 709's). The same numbers as LUMA in shaders/sky.slang.
constexpr glm::vec3 how_bright{0.2126F, 0.7152F, 0.0722F};

Moonlight moon_on_scene(const Sun &sun, glm::vec3 eye) {
  if (!sun.air || !sun.moon) {
    return {};
  }
  const Moon &moon = *sun.moon;
  const std::optional<glm::vec3> unit = one_unit_long(moon.towards);
  if (!unit) {
    throw Error{"The moon needs a direction: its `towards` has no length."};
  }
  const glm::vec3 towards = *unit;
  const float height = std::max(eye.y, 0.0F) / 1000.0F;
  const glm::vec3 through = transmittance_to_top(*sun.air, height, towards.y);
  // How much the air dims it, colour by colour, or all colours alike by how
  // bright what gets through looks (Moon::air_colour).
  const glm::vec3 seen = glm::mix(glm::vec3{glm::dot(through, how_bright)}, through,
                                  std::clamp(moon.air_colour, 0.0F, 1.0F));
  const float amount = std::clamp(moon.air_on_moonlight, 0.0F, 1.0F);
  return {.towards = towards, .colour = moon.colour * glm::mix(glm::vec3{1.0F}, seen, amount)};
}

float stars_shown(const Stars &stars, float elevation) {
  if (!(stars.gone_above > stars.full_below)) {
    return elevation < stars.gone_above ? 1.0F : 0.0F;
  }
  const float t = std::clamp((stars.gone_above - elevation) / (stars.gone_above - stars.full_below),
                             0.0F, 1.0F);
  return t * t * (3.0F - (2.0F * t));
}

glm::vec2 drift_of(const CloudLayer &layer) {
  if (!std::isfinite(layer.towards) || !std::isfinite(layer.speed)) {
    return glm::vec2{0.0F};
  }
  // The way a bearing points: north is -Z, east +X.
  return std::max(layer.speed, 0.0F) * glm::vec2{std::sin(layer.towards), -std::cos(layer.towards)};
}

ShadePlace shade_place(const Sun &sun, glm::vec3 eye, float seconds) {
  // The ground the picture covers is what is around the camera. Which pixel
  // a place is kept in does not depend on this (a pixel is a fixed piece of
  // ground), so the middle follows the camera exactly and no shadow's edge
  // moves when it does.
  const float pixel = cloud_shade_across / static_cast<float>(cloud_shade_size);
  const glm::vec2 over{eye.x, eye.z};
  const glm::vec2 middle = std::isfinite(over.x) && std::isfinite(over.y) ? over : glm::vec2{0.0F};
  // Beyond the picture's edges the share of the sun that gets through is the
  // share of the sky that is not cloud: a thick cloud lets next to none of
  // the sun through, so that is about what the whole picture comes to.
  float beyond = 1.0F;
  float base = std::numeric_limits<float>::max();
  float top = std::numeric_limits<float>::lowest();
  // How far the wind has carried the layer. Only how far along a tile of
  // the picture that is matters, so whole tiles are taken off: after an
  // hour of an 8 m/s wind the whole distance, as a float, would be good to
  // a few millimetres, and after a week to a metre. It is worked out in
  // doubles for the same reason. One cloud alone stays where it is put.
  glm::vec2 carried{0.0F};
  if (sun.clouds && std::isfinite(sun.clouds->base) && std::isfinite(sun.clouds->height) &&
      std::isfinite(sun.clouds->cover)) {
    if (std::isfinite(seconds)) {
      const glm::dvec2 gone = glm::dvec2{drift_of(*sun.clouds)} * static_cast<double>(seconds);
      const auto across = double{cloud_shade_across};
      carried = glm::vec2{gone - across * glm::floor(gone / across)};
    }
    beyond = 1.0F - std::clamp(sun.clouds->cover, 0.0F, 1.0F);
    base = std::min(base, sun.clouds->base);
    top = std::max(top, sun.clouds->base + std::max(sun.clouds->height, 1.0F));
  }
  if (sun.cloud && std::isfinite(sun.cloud->centre.y) && std::isfinite(sun.cloud->size.y)) {
    const float half = 0.5F * std::max(sun.cloud->size.y, 2.0F);
    base = std::min(base, sun.cloud->centre.y - half);
    top = std::max(top, sun.cloud->centre.y + half);
  }
  if (top <= base) {
    // No clouds: FrameConstants' own "higher than anything".
    const FrameConstants none;
    return {.shade = {middle, 1.0F / cloud_shade_across, 1.0F},
            .heights = {none.cloud_heights.x, none.cloud_heights.y, pixel, 0.0F},
            .drift = glm::vec4{0.0F}};
  }
  // The picture holds only the cloud that is above the ground (the walk in
  // shaders/cloud-shade.slang starts there), so for clouds put partly under
  // the ground that is where their base is taken to be: a place on the
  // ground is under all of what the picture counts, not part of the way up
  // through it. Clouds wholly under the ground keep a base just below their
  // top, so that everything above it is still above them.
  base = std::min(std::max(base, 0.0F), top - 1.0F);
  return {.shade = {middle, 1.0F / cloud_shade_across, beyond},
          .heights = {base, top, pixel, 0.0F},
          .drift = {carried, 0.0F, 0.0F}};
}

std::optional<std::uint32_t> ShadeWatch::next(const Sun &sun, glm::vec3 eye, float seconds) {
  const ShadePlace place = shade_place(sun, eye, seconds);
  const glm::vec2 middle{place.shade.x, place.shade.y};
  const glm::vec2 carried{place.drift.x, place.drift.y};
  // How far along the ground a line to the sun goes for each metre it
  // climbs, as sun_lean in shaders/frame-inputs.slang has it.
  const glm::vec3 towards = one_unit_long(sun.towards).value_or(glm::vec3{0.0F, 1.0F, 0.0F});
  const glm::vec2 lean =
      glm::vec2{towards.x, towards.z} / std::max(towards.y, lowest_sun_for_shade);
  // One strip's share of a round of them: an eighth, with eight strips.
  const float a_strip = 1.0F / static_cast<float>(cloud_shade_parts);
  // A shadow lies as far from under its cloud as the lean times the cloud's
  // height. If that moved by more than a strip's share of a pixel since the
  // last frame, the strips of one round would be a pixel apart by its end.
  const float top = sun.clouds || sun.cloud ? place.heights.y : 0.0F;
  const bool sun_races = glm::distance(lean, m_lean) * top > a_strip * place.heights.z;
  // Past a strip's share of the picture's width in one frame the camera has not
  // flown but been put somewhere else. It is how far the camera has moved
  // over the clouds that counts, since the picture goes with them: a clock
  // put forward an hour leaves the camera under another part of the sky.
  // The drift has whole widths of the picture taken off it, so the shorter
  // way round between two of them is the one meant.
  glm::vec2 drifted = carried - m_carried;
  drifted -= cloud_shade_across * glm::round(drifted / cloud_shade_across);
  const bool camera_jumped =
      glm::distance(middle - m_middle, drifted) > cloud_shade_across * a_strip;
  // Clouds that have come, gone or been made different: another sky from the
  // debug panel, say. Their drifting is not a change, since it is the time
  // that moves them and not their numbers.
  const bool other_clouds = sun.clouds != m_layer || sun.cloud != m_cloud;
  const bool whole = !m_begun || other_clouds || sun_races || camera_jumped;
  m_begun = true;
  m_layer = sun.clouds;
  m_cloud = sun.cloud;
  m_lean = lean;
  m_middle = middle;
  m_carried = carried;
  if (whole) {
    m_part = 0;
    return std::nullopt;
  }
  const std::uint32_t part = m_part;
  m_part = (m_part + 1) % cloud_shade_parts;
  return part;
}

SkyAngles sky_angles(glm::vec3 direction) {
  if (!one_unit_long(direction).has_value()) {
    throw Error{"A direction with no length has no angles."};
  }
  // Straight up or down, nothing is left along the ground to take a bearing
  // from.
  float bearing = 0.0F;
  if (direction.x != 0.0F || direction.z != 0.0F) {
    // atan2 gives the angle of a point from its two coordinates, here "how
    // far east" and "how far north", from minus half a turn to plus half a
    // turn.
    bearing = std::atan2(direction.x, -direction.z);
    if (bearing < 0.0F) {
      bearing += glm::two_pi<float>();
    }
  }
  // The height is the angle between "how far up" and "how far along the
  // ground" (hypot gives the length of the ground part). The textbook way,
  // the arcsine of the height of the direction made one unit long, loses its
  // grip near straight up: there the unit height rounds to exactly 1 and what
  // was left along the ground is gone. Doubles keep a very long or very short
  // direction from overflowing or vanishing on the way.
  const double along_ground =
      std::hypot(static_cast<double>(direction.x), static_cast<double>(direction.z));
  const double elevation = std::atan2(static_cast<double>(direction.y), along_ground);
  return {.bearing = bearing, .elevation = static_cast<float>(elevation)};
}

glm::mat4 from_screen_about(const glm::mat4 &view_projection, glm::vec3 eye) {
  // The matrix takes a place in the world to the screen. Its last column is
  // where the world's middle lands, and holds the camera's place, large and
  // already rounded. A matrix for places measured from the camera has there
  // where the camera itself lands instead, which is small: for a camera's
  // matrix, nothing but the near plane's distance. `glm::dmat4` and
  // `glm::dvec4` are GLM's types with 64-bit numbers, sixteen digits where
  // `glm::mat4` has seven, so that taking the two large numbers from each
  // other here loses nothing that was still there.
  glm::dmat4 about_eye{view_projection};
  about_eye[3] = about_eye * glm::dvec4{eye, 1.0};
  return glm::mat4{glm::inverse(about_eye)};
}

FrameConstants FrameConstants::from(const View &view, const Sun &sun, const SkyNumbers &sky) {
  const std::optional<glm::vec3> towards = one_unit_long(sun.towards);
  if (!towards) {
    throw Error{"The sun needs a direction: its `towards` has no length."};
  }
  // Written so that a number that is not one fails it too.
  if (!(view.bump_strength >= 0.0F) || !std::isfinite(view.bump_strength)) {
    throw Error{"How strongly bumps are applied must be a number, and not below nothing."};
  }
  std::array<glm::vec4, 9> matt_light{};
  for (std::size_t i = 0; i < matt_light.size(); ++i) {
    matt_light[i] = glm::vec4{sky.matt[i], 0.0F};
  }
  const std::size_t lights = std::min(view.lights.size(), most_point_lights);
  std::array<glm::vec4, most_point_lights> light_places{};
  std::array<glm::vec4, most_point_lights> light_colours{};
  for (std::size_t i = 0; i < lights; ++i) {
    const PointLight &light = view.lights[i];
    // Held to sizes and reaches the shader can divide by.
    light_places.at(i) = glm::vec4{light.place, std::max(light.reach, 1e-3F)};
    light_colours.at(i) =
        glm::vec4{glm::max(light.colour, glm::vec3{0.0F}), std::max(light.size, 1e-3F)};
  }
  const ShadePlace shade = shade_place(sun, view.eye, view.time);
  return {
      .view_projection = view.view_projection,
      .towards_sun = glm::vec4{*towards, 0.0F},
      .sun_colour = glm::vec4{sun.colour, 0.0F},
      .eye = glm::vec4{view.eye, 0.0F},
      .time = glm::vec4{view.time, 0.0F, 0.0F, view.colour_stretches ? 1.0F : 0.0F},
      .matt_light = matt_light,
      .roughest_level =
          glm::vec4{static_cast<float>(std::max(sky.levels, 1U) - 1U), 0.0F, 0.0F, 0.0F},
      .bump_strength = glm::vec4{view.bump_strength, 0.0F, 0.0F, 0.0F},
      .view_before = view.view_projection,
      .light_count = glm::vec4{static_cast<float>(lights), 0.0F, 0.0F, 0.0F},
      .light_places = light_places,
      .light_colours = light_colours,
      .surroundings_tint = glm::vec4{glm::max(sun.surroundings_tint, glm::vec3{0.0F}), 0.0F},
      .air_in_front = glm::vec4{1.0F, std::max(sun.style.air_distance, 0.0F), 0.0F, 0.0F},
      .from_screen = from_screen_about(view.view_projection, view.eye),
      .cloud_shade = shade.shade,
      .cloud_heights = shade.heights,
      .cloud_drift = shade.drift,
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
    const vk::DescriptorSetLayoutBinding surroundings{
        .binding = surroundings_binding,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    const vk::DescriptorSetLayoutBinding shadows{
        .binding = shadow_binding,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    const vk::DescriptorSetLayoutBinding air{
        .binding = air_binding,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    const vk::DescriptorSetLayoutBinding shade{
        .binding = shade_binding,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    const std::array bindings{constants, surroundings, shadows, air, shade};
    return vk::raii::DescriptorSetLayout{
        device.handle(), vk::DescriptorSetLayoutCreateInfo{
                             .bindingCount = static_cast<std::uint32_t>(bindings.size()),
                             .pBindings = bindings.data(),
                         }};
  } catch (...) {
    rethrow_as_gfx_error("creating the frame layout");
  }
}

FrameUniforms::FrameUniforms(const Device &device, vk::DescriptorSetLayout layout,
                             const SkyLight &sky, ShadowSource shadows, AirSource air,
                             ShadeSource shade)
    : m_device{&device},
      // Read by shaders, and copied into by the GPU when the sky lights
      // the scene (buffer()).
      m_buffer{device, sizeof(FrameConstants),
               vk::BufferUsageFlagBits::eUniformBuffer | vk::BufferUsageFlagBits::eTransferDst} {
  try {
    // A shader must never read memory nobody has written.
    write(FrameConstants{});

    const vk::raii::Device &handle = device.handle();
    // One of each kind of thing the set points at.
    const std::array sizes{
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eUniformBuffer, .descriptorCount = 1},
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eCombinedImageSampler,
                               .descriptorCount = 4},
    };
    m_pool = vk::raii::DescriptorPool{
        handle, vk::DescriptorPoolCreateInfo{
                    // Lets a set be freed on its own, which vk::raii does when
                    // m_set is destroyed.
                    .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                    .maxSets = 1,
                    .poolSizeCount = static_cast<std::uint32_t>(sizes.size()),
                    .pPoolSizes = sizes.data(),
                }};
    m_set = std::move(vk::raii::DescriptorSets{
        handle, vk::DescriptorSetAllocateInfo{
                    .descriptorPool = *m_pool,
                    .descriptorSetCount = 1,
                    .pSetLayouts = &layout,
                }}.front());

    // Point the set's first binding at the whole buffer. This is done once: the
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
    show(sky);
    // The sun's map is one image for as long as the renderer lives, so this
    // too is done once.
    const vk::DescriptorImageInfo map{
        .sampler = shadows.sampler,
        .imageView = shadows.depths,
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
    };
    handle.updateDescriptorSets(
        vk::WriteDescriptorSet{
            .dstSet = *m_set,
            .dstBinding = shadow_binding,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eCombinedImageSampler,
            .pImageInfo = &map,
        },
        nullptr);
    show_air(air);
    // The clouds' shade is one picture for as long as the renderer lives,
    // as the sun's map is.
    const vk::DescriptorImageInfo shaded{
        .sampler = shade.sampler,
        .imageView = shade.picture,
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
    };
    handle.updateDescriptorSets(
        vk::WriteDescriptorSet{
            .dstSet = *m_set,
            .dstBinding = shade_binding,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eCombinedImageSampler,
            .pImageInfo = &shaded,
        },
        nullptr);
  } catch (...) {
    rethrow_as_gfx_error("creating the frame's uniform buffer");
  }
}

void FrameUniforms::show(const SkyLight &sky) {
  show(sky.reflections().view(), sky.sampler());
}

void FrameUniforms::show(vk::ImageView surroundings, vk::Sampler sampler) {
  const vk::DescriptorImageInfo image{
      .sampler = sampler,
      .imageView = surroundings,
      .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
  };
  m_device->handle().updateDescriptorSets(
      vk::WriteDescriptorSet{
          .dstSet = *m_set,
          .dstBinding = surroundings_binding,
          .descriptorCount = 1,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .pImageInfo = &image,
      },
      nullptr);
}

void FrameUniforms::show_air(AirSource air) {
  const vk::DescriptorImageInfo image{
      .sampler = air.sampler,
      .imageView = air.table,
      .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
  };
  m_device->handle().updateDescriptorSets(
      vk::WriteDescriptorSet{
          .dstSet = *m_set,
          .dstBinding = air_binding,
          .descriptorCount = 1,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .pImageInfo = &image,
      },
      nullptr);
}

std::size_t FrameUniforms::matt_light_offset() {
  // How far into the values the nine numbers are: where they are, less where
  // the values start. (`offsetof` would say the same, but it is a macro, and
  // `import std;` brings no macros.)
  const FrameConstants constants{};
  return static_cast<std::size_t>(std::as_bytes(std::span{&constants.matt_light, 1}).data() -
                                  std::as_bytes(std::span{&constants, 1}).data());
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
