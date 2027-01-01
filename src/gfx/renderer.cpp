module airship.gfx;

import std;
import glm;
import vulkan;
import airship.core;

namespace airship::gfx {

namespace {

float srgb_to_linear(std::uint8_t value) {
  const float encoded = static_cast<float>(value) / 255.0F;
  // The standard sRGB decoding curve: a short straight section near black, then
  // a power curve.
  return encoded <= 0.04045F ? encoded / 12.92F : std::pow((encoded + 0.055F) / 1.055F, 2.4F);
}

struct LayoutChange {
  vk::ImageLayout from;
  vk::ImageLayout to;
  // What the image was last used for, and what it is used for next. The GPU
  // waits for the first to finish before changing the layout.
  vk::AccessFlags2 access_before;
  vk::AccessFlags2 access_after;
  // The step of drawing that used the image last, and the one that uses it
  // next. The defaults are for a colour image being drawn to. A depth image is
  // tested and written around the fragment shader instead, and a picture a
  // shader reads is used in the fragment shader itself.
  vk::PipelineStageFlags2 stage_before = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
  vk::PipelineStageFlags2 stage_after = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
  // Which part of each pixel is meant.
  vk::ImageAspectFlags aspect = vk::ImageAspectFlagBits::eColor;
};

// An image's layout is how its memory is arranged for a particular use. It has to
// be changed explicitly before the image is used differently, with a "barrier".
// A barrier also makes the next use wait for the last one, and can be used for
// that alone by giving the same layout twice.
void change_layout(const vk::raii::CommandBuffer &commands, vk::Image image,
                   const LayoutChange &change) {
  const vk::ImageMemoryBarrier2 barrier{
      .srcStageMask = change.stage_before,
      .srcAccessMask = change.access_before,
      .dstStageMask = change.stage_after,
      .dstAccessMask = change.access_after,
      .oldLayout = change.from,
      .newLayout = change.to,
      .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
      .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
      .image = image,
      .subresourceRange = {.aspectMask = change.aspect, .levelCount = 1, .layerCount = 1},
  };
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

// How many pixels a side the picture of the sky that lights the scene is. A
// mirror shows it, so it wants to be as sharp as the sky's own tables are
// across the same angle, and no sharper: the tables have 192 pixels round
// half the sky, which is a little over one to a degree, and a cube's face
// covers 90 degrees.
constexpr std::uint32_t sky_light_size = 128;
// How far the table of the air in front of the scene reaches, in metres:
// as far as a level line of sight takes to climb out of a round planet's
// air. The sea runs level to the horizon, and the furthest of it is seen
// along such a line, through all the air there is; with the table reaching
// that far, it is given the brightness of all that air and ends the colour
// of the sky above it. A table that stopped at 200 km left the far sea a
// tenth short of the sky's colour at sunset, when the air that is still lit
// is the air far off and high up. Slices this thick cost nothing close by:
// the table only says how bright the air is, which hardly changes there,
// and how much air there is is not the table's to say (air_lets_through).
constexpr float air_reach = 1'000'000.0F;

// One opaque white pixel: the texture of anything that has none.
constexpr std::array white_pixel{std::byte{255}, std::byte{255}, std::byte{255}, std::byte{255}};

// The pipelines that draw the scene's meshes, to the scene's own image: one
// for each Look, in the enum's order. They differ only in their shaders.
std::array<Pipeline, look_count> scene_pipelines(const Device &device,
                                                 const std::filesystem::path &shader_directory,
                                                 vk::DescriptorSetLayout frame_layout,
                                                 vk::DescriptorSetLayout material_layout) {
  // On a GPU that follows rays, the shader that can ask them
  // (TRACED_SOURCES in shaders/CMakeLists.txt). It still reads the sun's
  // maps in a frame that says to.
  const std::vector<std::uint32_t> mesh =
      load_spirv(shader_directory / (device.traces_rays() ? "mesh-traced.spv" : "mesh.spv"));
  const std::vector<std::uint32_t> effects = load_spirv(shader_directory / "effects.spv");
  const std::vector<std::uint32_t> ground =
      load_spirv(shader_directory / (device.traces_rays() ? "ground-traced.spv" : "ground.spv"));
  // Only the shaders that light surfaces apply pictures of bumps, and so
  // only they read tangents.
  const auto pipeline = [&](std::span<const std::uint32_t> code, const char *fragment_entry,
                            Corners reads, bool front_only = false) {
    return Pipeline{device, PipelineOptions{.code = code,
                                            .fragment_entry = fragment_entry,
                                            .reads = reads,
                                            .front_only = front_only,
                                            .target_format = scene_colour_format,
                                            .frame_layout = frame_layout,
                                            .material_layout = material_layout}};
  };
  // In Look's order.
  return {pipeline(mesh, "fragment_main", Corners::Whole),
          pipeline(effects, "rings_main", Corners::WithoutTangents),
          pipeline(effects, "plasma_main", Corners::WithoutTangents),
          pipeline(mesh, "fragment_main", Corners::Whole, true),
          pipeline(ground, "fragment_main", Corners::WithoutTangents)};
}

} // namespace

Colour Colour::from_srgb(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
  return {.red = srgb_to_linear(red), .green = srgb_to_linear(green), .blue = srgb_to_linear(blue)};
}

DisplayConstants DisplayConstants::from(const Display &display) {
  return {
      // A stop is a doubling, so so many stops is two to that power.
      .exposure = std::exp2(display.exposure_stops),
      .tone_map = std::to_underlying(display.tone_map),
  };
}

Renderer::Renderer(const Device &device, core::Extent size,
                   const std::filesystem::path &shader_directory)
    : m_device{&device}, m_swapchain{device, size}, m_size{size},
      m_frame_layout{create_frame_layout(device)}, m_sky{device, Surroundings{}},
      m_sampler{create_sampler(device)}, m_material_layout{create_material_layout(device)},
      m_white_texture{device, white_pixel, {.extent = {.width = 1, .height = 1}, .mipmaps = false}},
      m_plain{device,
              *m_material_layout,
              {.base_colour = m_white_texture,
               .metal_rough = m_white_texture,
               .normal = m_white_texture},
              *m_sampler},
      m_pipelines{scene_pipelines(device, shader_directory, *m_frame_layout, *m_material_layout)},
      // The compiled shader is only needed while the pipeline is built.
      m_sun_map{device,
                {.code = load_spirv(shader_directory / "shadow.spv"),
                 .frame_layout = *m_frame_layout,
                 .material_layout = *m_material_layout}},
      m_atmosphere{
          device,
          {.transmittance_code = load_spirv(shader_directory / "transmittance.spv"),
           .multiple_scattering_code = load_spirv(shader_directory / "multiple-scattering.spv"),
           .sky_view_code = load_spirv(shader_directory / "sky-view.spv"),
           .sky_code = load_spirv(shader_directory / "sky.spv"),
           .target_format = scene_colour_format,
           .slots = frames_in_flight}},
      m_sky_picture{device,
                    m_atmosphere.tables(),
                    {.code = load_spirv(shader_directory / "sky-cube.spv"),
                     .size = sky_light_size,
                     .slots = frames_in_flight}},
      m_sky_reflections{device,
                        {.blur_code = load_spirv(shader_directory / "blur-cube.spv"),
                         .size = sky_light_size,
                         .levels = SkyLight::plain_levels}},
      m_sky_to_blur{m_sky_reflections.source_from(m_sky_picture.picture().view())},
      m_sky_matt{device, load_spirv(shader_directory / "gather-light.spv"),
                 load_spirv(shader_directory / "sum-light.spv")},
      m_sky_to_gather{m_sky_matt.source_from(m_sky_picture.picture().view())},
      m_air_in_front{
          device,
          m_atmosphere.tables(),
          {.code = load_spirv(shader_directory / "air-in-front.spv"), .slots = frames_in_flight}},
      m_no_air{device}, m_no_bed{device, SeaBedSource{}},
      m_clouds{device,
               {.code = load_spirv(shader_directory / "clouds.spv"),
                .noise_code = load_spirv(shader_directory / "cloud-noise.spv"),
                .upsample_code = load_spirv(shader_directory / "cloud-upsample.spv"),
                .target_format = scene_colour_format,
                .frame_layout = *m_frame_layout}},
      m_cloud_shade{device,
                    m_clouds,
                    {.code = load_spirv(shader_directory / "cloud-shade.spv"),
                     .frame_layout = *m_frame_layout}},
      m_fine_cloud_shade{device,
                         m_clouds,
                         {.code = load_spirv(shader_directory / "cloud-shade.spv"),
                          .frame_layout = *m_frame_layout,
                          .across = cloud_shade_fine_across}},
      m_sea{device,
            {.code = load_spirv(shader_directory /
                                (device.traces_rays() ? "sea-traced.spv" : "sea.spv")),
             .target_format = scene_colour_format,
             .frame_layout = *m_frame_layout,
             .material_layout = *m_material_layout}},
      m_display_code{load_spirv(shader_directory / "display.spv")},
      m_history_code{load_spirv(shader_directory / "history.spv")},
      m_moved_code{load_spirv(shader_directory / "moved.spv")},
      m_screen_sampler{create_screen_sampler(device)},
      m_screen_source_layout{create_screen_source_layout(device)},
      m_timer{device, frames_in_flight} {
  try {
    const vk::raii::Device &handle = device.handle();
    m_pool = vk::raii::CommandPool{
        handle, vk::CommandPoolCreateInfo{
                    // Lets each command buffer be reset and recorded again, every
                    // time its slot's turn comes round.
                    .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
                    .queueFamilyIndex = device.queue_family(),
                }};
    vk::raii::CommandBuffers buffers{
        handle, vk::CommandBufferAllocateInfo{
                    .commandPool = *m_pool,
                    .level = vk::CommandBufferLevel::ePrimary,
                    .commandBufferCount = static_cast<std::uint32_t>(frames_in_flight),
                }};
    m_slots.reserve(frames_in_flight);
    for (vk::raii::CommandBuffer &buffer : buffers) {
      std::vector<FrameUniforms> from_the_sun;
      from_the_sun.reserve(m_sun_map.maps());
      for (std::uint32_t map = 0; map < m_sun_map.maps(); ++map) {
        from_the_sun.emplace_back(device, *m_frame_layout, m_sky, m_sun_map.source(),
                                  m_no_air.source(), m_cloud_shade.source(m_fine_cloud_shade),
                                  &m_no_bed);
      }
      m_slots.push_back(FrameSlot{
          .commands = std::move(buffer),
          .image_available = vk::raii::Semaphore{handle, vk::SemaphoreCreateInfo{}},
          // Created signalled, so the wait for "the frame that used this slot
          // last" passes the first time, when there was none.
          .done = vk::raii::Fence{handle,
                                  vk::FenceCreateInfo{.flags = vk::FenceCreateFlagBits::eSignaled}},
          .uniforms =
              FrameUniforms{device, *m_frame_layout, m_sky, m_sun_map.source(), m_no_air.source(),
                            m_cloud_shade.source(m_fine_cloud_shade), &m_no_bed},
          .from_the_sun = std::move(from_the_sun),
          .solids = device.traces_rays() ? std::optional<SolidScene>{std::in_place, device}
                                         : std::nullopt,
          .solids_shown = nullptr,
      });
    }
  } catch (...) {
    rethrow_as_gfx_error("creating the renderer");
  }
}

Renderer::~Renderer() {
  try {
    m_device->handle().waitIdle();
  } catch (...) { // NOLINT(bugprone-empty-catch)
    // Only fails if the GPU itself has failed, and a destructor must not throw.
  }
  // Nothing is in flight any more, so what was waiting can go. It goes now and
  // not with the device, because scenes that were drawn by this renderer were
  // made with its sampler and its plain material, which are about to go too.
  m_device->retired().flush();
}

ModelSurroundings Renderer::surroundings() const {
  return {.material_layout = *m_material_layout,
          .sampler = *m_sampler,
          .white = &m_white_texture,
          .plain = &m_plain};
}

void Renderer::resize(core::Extent size) {
  m_size = size;
  m_rebuild = true;
}

void Renderer::start_afresh() {
  if (m_target && m_target->smoothed) {
    m_target->smoothed->history.forget();
  }
}

bool Renderer::draw_frame(Colour clear, const View &view, const Sun &sun, const Display &display,
                          Scene &scene, const DrawOverlay &overlay) {
  if (m_stuck) {
    throw Error{"The renderer cannot draw again: a frame that failed could not be put back."};
  }
  try {
    // Settings the history pass would refuse are refused here, before the
    // frame is begun: once the window's image has been taken, a frame that
    // is not finished leaves things the next frame waits for. And with
    // smooth edges off the history forgets, whether or not there is anything
    // to draw to, so that switching on again does not mix in a picture from
    // long before.
    if (display.smoothing.has_value()) {
      check_mix(display.smoothing->fresh_share, display.smoothing->spread);
      static_cast<void>(jitter_offset(0, display.smoothing->cycle));
    } else {
      start_afresh();
    }
    // Also retried every frame while there are no images: a window that was
    // minimised does not always report a size change when it comes back.
    if (m_rebuild || !m_swapchain.drawable()) {
      m_swapchain.recreate(m_size);
      m_rebuild = false;
    }
    if (!m_swapchain.drawable()) {
      let_everything_finish();
      return false;
    }

    // The slot's command buffer and values are about to be written again, so
    // the frame that used them last must have been drawn. That is not the
    // frame before this one, which used the other slot and may still be in
    // flight, but the one before that. Frames are drawn in the order they were
    // submitted, so every earlier frame has finished as well.
    FrameSlot &slot = m_slots[m_next_slot];
    const vk::raii::Device &device = m_device->handle();
    static_cast<void>(
        device.waitForFences(*slot.done, vk::True, std::numeric_limits<std::uint64_t>::max()));
    // The frame that used this slot last is done, so its times are in. They
    // are taken once: if no image can be had and this frame goes no further,
    // the next try comes back to the same slot and the same times.
    if (m_times_to_take.at(m_next_slot)) {
      m_times_to_take.at(m_next_slot) = false;
      if (const std::optional<PassTimes> times =
              m_timer.read(static_cast<std::uint32_t>(m_next_slot))) {
        m_gpu_times = times;
        ++m_gpu_times_count;
      }
    }
    // So every frame has finished except the one submitted last, which used
    // the other slot. Whatever was retired before that one was submitted can
    // be destroyed now.
    m_device->retired().frames_finished(frames_in_flight - 1);

    // A pipeline only works with images of the format it was built for. The
    // pass to the window draws to the swapchain's images, so this builds it
    // for the first frame, and again if a rebuilt swapchain came back with
    // another format. A frame in flight may still be drawing with the old one,
    // so it is retired and not destroyed here.
    if (!m_to_window || m_to_window->target_format() != m_swapchain.format()) {
      if (m_to_window) {
        m_device->retired().retire(std::move(*m_to_window));
      }
      m_to_window.emplace(*m_device, ScreenPassOptions{.code = m_display_code,
                                                       .target_format = m_swapchain.format(),
                                                       .source_layout = *m_screen_source_layout,
                                                       .constants_size = sizeof(DisplayConstants)});
    }
    // The slot's own buffer of frame values. The frame that read it last has
    // finished (the wait above), so it is safe to overwrite, whatever the
    // frame still in flight is doing with the other slot's.
    // New surroundings need their light worked out again. The old sky may
    // still be in use by the frame in flight, so it is retired, and each slot
    // is pointed at the new one when its own turn comes, here, where the
    // frame that used it last has finished.
    if (sun.surroundings != m_surroundings) {
      SkyLight sky{*m_device, sun.surroundings};
      m_device->retired().retire(std::move(m_sky));
      m_sky = std::move(sky);
      m_surroundings = sun.surroundings;
      ++m_sky_number;
    }
    // Under a sky, the scene's own values point at the sky's light instead,
    // which is one cube for as long as the renderer lives and is filled
    // afresh by each frame. The passes that draw the sun's maps read no
    // surroundings, and keep pointing at the stand-in, which is always there.
    const bool by_sky = sun.air.has_value();
    if (slot.sky_shown != m_sky_number) {
      for (FrameUniforms &values : slot.from_the_sun) {
        values.show(m_sky);
      }
    }
    if (by_sky && !slot.lit_by_sky) {
      slot.uniforms.show(m_sky_reflections.reflections().view(), m_sky_reflections.sampler());
    } else if (!by_sky && (slot.lit_by_sky || slot.sky_shown != m_sky_number)) {
      slot.uniforms.show(m_sky);
    }
    // The same for the air in front of the scene: the table this frame
    // fills, or without air the table of none.
    if (by_sky != slot.lit_by_sky) {
      slot.uniforms.show_air(by_sky ? m_air_in_front.source() : m_no_air.source());
    }
    slot.lit_by_sky = by_sky;
    slot.sky_shown = m_sky_number;
    // The sun as it lights the scene: through the air, if it has some. The
    // sky is drawn with the sun as given, above the air.
    Sun lit = sun_on_scene(sun, view.eye);
    // The moon, if there is one, is a second light. Only one light has
    // shadows, and it is the brighter of the two on the scene: the sun by
    // day, the moon by night. The other is added without.
    const Moonlight moon = moon_on_scene(sun, view.eye);
    Moonlight second = moon;
    const auto brightness = [](glm::vec3 colour) {
      return glm::dot(colour, glm::vec3{0.2126F, 0.7152F, 0.0722F});
    };
    if (brightness(moon.colour) > brightness(lit.colour)) {
      second = {.towards = one_unit_long(lit.towards).value_or(glm::vec3{0.0F, 1.0F, 0.0F}),
                .colour = lit.colour};
      lit.towards = moon.towards;
      lit.colour = moon.colour;
    }
    // Under a sky the nine numbers of matt light are not known here: the GPU
    // works them out and copies them over these noughts before the scene is
    // drawn (draw_frame's commands, "Light from the sky").
    FrameConstants constants = FrameConstants::from(
        view, lit,
        by_sky ? SkyNumbers{.matt = {}, .levels = m_sky_reflections.reflections().mip_levels()}
               : m_sky.numbers());
    // The ground under the sea is the scene's, and each frame's values are
    // pointed at it afresh: the scene may not be the one this slot last
    // drew. A scene with none has the renderer's empty one.
    if (const SeaBed *bed = scene.sea_bed()) {
      slot.uniforms.show_bed(*bed);
      constants.show_sea_bed(bed->patches());
      slot.bed_shown = true;
    } else if (slot.bed_shown) {
      slot.uniforms.show_bed(m_no_bed);
      slot.bed_shown = false;
    }
    constants.towards_second = glm::vec4{second.towards, 0.0F};
    constants.second_colour = glm::vec4{second.colour, 0.0F};
    constants.air_in_front.x = air_reach;
    // Where the camera was, for the pass that draws how far each moving thing
    // moved: as the caller gave it, like `back` below. Before the first frame
    // it is where it is.
    constants.view_before = m_view_before.value_or(view.view_projection);
    // With smooth edges, two things change from frame to frame for the mixing
    // of frames to average: the disc the shadow filter reads round each place
    // turns (shaders/lighting.slang, lit_share_turning), and the walk through a
    // cloud starts a different part of a step in (shaders/clouds.slang). The
    // cloud's does whether or not there are shadows. The count goes round
    // every 64, which the noise both take it through cannot tell from
    // counting on, and keeps the float exact.
    if (display.smoothing.has_value()) {
      constants.time.y = static_cast<float>(m_frames_drawn % 64);
      constants.time.z = 1.0F;
    }
    // The sun's map is fitted to the part of the view that shadows cover,
    // and drawn with the same values but for the matrix, which is the sun's.
    // The scene's own values are told where the map is, to read it by.
    std::size_t maps_drawn = 0;
    // The clouds' shade has a fine picture near the camera, which the
    // frame's values do not know of until they are told.
    constants.cloud_drift.z = 1.0F / cloud_shade_fine_across;
    // Or no map at all: where the GPU follows rays and the view asks for
    // it, each place asks for itself whether anything stands between it and
    // the sun, of the scene's solids that this frame builds (record).
    if (view.shadows.has_value() && view.shadows->by_rays && m_device->traces_rays()) {
      constants.shadow_rays.x = 1.0F;
    } else if (view.shadows.has_value()) {
      std::vector<Cascade> maps = cascades(view, *view.shadows, lit.towards, m_sun_map.pixels());
      // With smooth edges, each map is moved a fraction of its own pixel each
      // frame, as the picture is moved a fraction of its pixel. A shadow's
      // edge then steps across the map's pixels at a different place each
      // frame, and the frames' average is the edge between the steps
      // (docs/notes/anti-aliasing.md, "What it will and will not do for
      // shadows"). The fractions are the picture's turned round, base 3
      // across and base 2 down, so that the two do not move in step. The map
      // is drawn and read with the same moved matrix, so nothing is put out
      // of place: only which part of the world each of its pixels holds.
      if (display.smoothing.has_value()) {
        const glm::vec2 spot = jitter_offset(m_frames_drawn, display.smoothing->cycle);
        for (Cascade &cascade : maps) {
          cascade.sun.world_to_map = jittered(cascade.sun.world_to_map, {spot.y, spot.x},
                                              {m_sun_map.pixels(), m_sun_map.pixels()});
        }
      }
      constants = shadowed(constants, sight_line(view), maps, m_sun_map.pixels());
      for (std::size_t map = 0; map < maps.size(); ++map) {
        FrameConstants for_the_map = constants;
        for_the_map.view_projection = maps[map].sun.world_to_map;
        slot.from_the_sun[map].write(for_the_map);
      }
      maps_drawn = maps.size();
    }
    // For smooth edges the whole picture is drawn a fraction of a pixel
    // aside, a different fraction each frame (jitter.cppm). Only the scene's
    // own matrix is moved, after the sun's maps were fitted to the view as it
    // is: they must not shift with it.
    const vk::Extent2D extent = m_swapchain.extent();
    // Which copy of each thing this frame draws, and which things not at
    // all: by the view as it is, before it is moved aside, so that the
    // choice does not flicker with the fraction of a pixel.
    scene.choose(view.view_projection, view.eye, static_cast<float>(extent.height));
    if (display.smoothing.has_value()) {
      constants.view_projection = jittered(constants.view_projection,
                                           jitter_offset(m_frames_drawn, display.smoothing->cycle),
                                           {extent.width, extent.height});
    }
    // The way back from the screen follows the matrix as it now is, moved
    // aside or not: a pass that finds each pixel's line of sight with it, or
    // the place a pixel's depth stands for, must agree with what was drawn.
    constants.from_screen = from_screen_about(constants.view_projection, view.eye);
    slot.uniforms.write(constants);

    // What the scene is drawn to has to be the size of the window's images. As
    // with the pass, the old one is retired. Both frames in flight share it,
    // which is safe because the GPU draws them one after the other and each
    // starts by clearing it.
    if (!m_target || m_target->colour.extent() != extent) {
      if (m_target) {
        m_device->retired().retire(std::move(*m_target));
        m_target.reset();
      }
      Image colour{*m_device, ImageOptions{
                                  .extent = extent,
                                  .format = scene_colour_format,
                                  // Drawn to in the first pass and read by a
                                  // shader in the second.
                                  .usage = vk::ImageUsageFlagBits::eColorAttachment |
                                           vk::ImageUsageFlagBits::eSampled,
                              }};
      Image depth{*m_device, ImageOptions{
                                 .extent = extent,
                                 .format = depth_format,
                                 // Drawn against by the scene, and read
                                 // by the clouds' pass, and by the
                                 // history pass when edges are smoothed.
                                 .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment |
                                          vk::ImageUsageFlagBits::eSampled,
                                 .aspect = vk::ImageAspectFlagBits::eDepth,
                             }};
      ScreenSource source{*m_device, *m_screen_source_layout, colour.view(), *m_screen_sampler};
      CloudSource cloud_source{*m_device, m_clouds, depth.view(), *m_screen_sampler};
      Image clouds_apart{
          *m_device,
          ImageOptions{
              // Half the size each way, rounded up so that an
              // odd size still has a pixel for its last row.
              .extent = {.width = (extent.width + 1) / 2, .height = (extent.height + 1) / 2},
              .format = scene_colour_format,
              // Drawn to by the clouds' pass and read by the
              // pass that lays them over the scene.
              .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled,
          }};
      CloudsApartSource clouds_apart_source{*m_device, m_clouds, clouds_apart.view(), depth.view(),
                                            *m_screen_sampler};
      m_target.emplace(std::move(colour), std::move(depth), std::move(source),
                       std::move(cloud_source), std::move(clouds_apart),
                       std::move(clouds_apart_source));
    }
    // The history is made when smooth edges are first asked for, and goes
    // when the target does. Switched off, it is kept (and was told to forget,
    // above).
    if (display.smoothing.has_value() && !m_target->smoothed) {
      Movement movement{*m_device,
                        {.code = m_moved_code,
                         .depths = &m_target->depth,
                         .frame_layout = *m_frame_layout,
                         .material_layout = *m_material_layout}};
      History history{*m_device,
                      {.code = m_history_code,
                       .fresh = m_target->colour.view(),
                       .depth = m_target->depth.view(),
                       .moved = movement.picture().view(),
                       .extent = extent,
                       .format = scene_colour_format,
                       .sampler = *m_screen_sampler}};
      std::array shown{
          ScreenSource{*m_device, *m_screen_source_layout, history.picture(0).view(),
                       *m_screen_sampler},
          ScreenSource{*m_device, *m_screen_source_layout, history.picture(1).view(),
                       *m_screen_sampler},
      };
      m_target->smoothed.emplace(std::move(movement), std::move(history), std::move(shown));
    }

    // A frame that is to be kept as a picture is kept in a capture of the
    // window's size and format: the last one used if it fits, or else one
    // made beside it, which takes its place further down, once this frame
    // has been drawn into it.
    if (m_capture_wanted && !can_capture(m_swapchain.format())) {
      m_capture_wanted = false;
    }
    const auto if_fits = [&](std::optional<Capture> &capture) -> Capture * {
      return capture && capture->extent() == extent && capture->format() == m_swapchain.format()
                 ? &*capture
                 : nullptr;
    };
    Capture *kept_in = nullptr;
    if (m_capture_wanted) {
      kept_in = if_fits(m_capture);
      if (kept_in == nullptr) {
        kept_in = if_fits(m_capture_next);
      }
      if (kept_in == nullptr) {
        // One made for a size the window has since left, in a frame that
        // then could not be drawn. Retired and not destroyed here, in case
        // that frame got as far as the GPU.
        if (m_capture_next) {
          m_device->retired().retire(std::move(*m_capture_next));
        }
        kept_in = &m_capture_next.emplace(*m_device, extent, m_swapchain.format());
      }
    }

    const auto index = m_swapchain.acquire(*slot.image_available);
    if (!index) {
      m_rebuild = index.error() == AcquireFailure::OutOfDate;
      let_everything_finish();
      return false;
    }
    device.resetFences(*slot.done);

    const Swapchain::Image &window = m_swapchain.image(*index);
    // Where each place in this frame was in the last one drawn, for the
    // history pass. Both views are as the caller gave them: the fraction of
    // a pixel each frame is moved by is the thing being averaged away, and
    // must not be followed.
    const glm::mat4 back =
        m_view_before ? back_to(*m_view_before, view.view_projection) : glm::mat4{1.0F};
    // How much of the clouds' shade to draw. The light asked about is the one
    // the scene's values hold, which casts the shade: by night that is the
    // moon. Asked only now that nothing is left that would skip this frame,
    // since the strip it names has to be drawn. (If the frame fails after
    // all, the watch is begun again where the failure is caught, below.)
    const std::array shade_parts{m_shade_watch.next(lit, view.eye, view.time),
                                 m_fine_shade_watch.next(lit, view.eye, view.time)};
    try {
      record(slot, window, *m_target, *m_to_window, clear, view, sun, shade_parts, display, back,
             scene, maps_drawn, overlay, kept_in);
    } catch (...) {
      // The sky's tables may have been recorded and will not be drawn.
      m_atmosphere.forget();
      give_back(slot);
      throw;
    }

    // Submit: start once the image is available, signal `drawn` when the commands
    // have run, and signal the fence so the next frame to use this slot knows
    // this one is done.
    const vk::SemaphoreSubmitInfo wait{
        .semaphore = *slot.image_available,
        .stageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
    };
    const vk::CommandBufferSubmitInfo commands{.commandBuffer = *slot.commands};
    // The stage mask says which work the signal waits for. Left out, it would
    // be "none", and the image could be shown before the commands had finished.
    const vk::SemaphoreSubmitInfo signal{
        .semaphore = *window.drawn,
        .stageMask = vk::PipelineStageFlagBits2::eAllCommands,
    };
    try {
      m_device->queue().submit2(
          vk::SubmitInfo2{
              .waitSemaphoreInfoCount = 1,
              .pWaitSemaphoreInfos = &wait,
              .commandBufferInfoCount = 1,
              .pCommandBufferInfos = &commands,
              .signalSemaphoreInfoCount = 1,
              .pSignalSemaphoreInfos = &signal,
          },
          *slot.done);
    } catch (...) {
      // Not handed over, so the slot's fence, reset above, will never be
      // signalled. Putting it back would mean handing over more work, which
      // just failed; the renderer says it cannot draw again instead.
      m_stuck = true;
      throw;
    }
    // The frame is in flight from here on, whatever happens to its
    // presentation, so the next one takes the other slot, and anything retired
    // from now on has to outlast this frame.
    m_timer.submitted(static_cast<std::uint32_t>(m_next_slot));
    m_times_to_take.at(m_next_slot) = true;
    m_next_slot = (m_next_slot + 1) % m_slots.size();
    m_device->retired().frame_submitted();
    ++m_frames_drawn;
    m_view_before = view.view_projection;
    // And where everything in the scene is now is where it was, for the next
    // frame that draws it.
    scene.frame_drawn();
    if (kept_in != nullptr) {
      // The picture is read from memory the GPU is still writing until this
      // frame is done, so, for this frame only, wait for it. The fence is the
      // one the next frame to use the slot would wait for anyway.
      static_cast<void>(
          device.waitForFences(*slot.done, vk::True, std::numeric_limits<std::uint64_t>::max()));
      m_captured = kept_in->pixels();
      m_capture_wanted = false;
      if (m_capture_next && kept_in == &*m_capture_next) {
        // The frame was kept in a new capture, which the next can use too.
        // (Asked, since one can be left over from a frame that could not be
        // drawn, with nothing in it, while this frame was kept in the old.)
        // The old one is not on show (that would be m_capture_shown), and
        // every frame that drew to it has finished: the wait above was for
        // the latest of them all. So it can be destroyed here.
        m_capture = std::exchange(m_capture_next, std::nullopt);
      }
    }

    if (!m_swapchain.present(*index)) {
      m_rebuild = true;
    }
    return true;
  } catch (...) {
    // Whatever went wrong, the frame may have been recorded and not run, and
    // then the history points at a picture that was never drawn
    // (History::mix). Starting it again costs a few frames of smoothing.
    start_afresh();
    // The clouds' shade may not have been drawn either, so the next frame
    // draws all of it.
    m_shade_watch = {};
    m_fine_shade_watch = ShadeWatch{cloud_shade_fine_across};
    rethrow_as_gfx_error("drawing a frame");
  }
}

std::optional<vk::ImageView> Renderer::set_capture_aside() {
  if (!m_capture) {
    return std::nullopt;
  }
  if (m_capture_shown) {
    // The frame drawn last may have it in its overlay and still be in flight,
    // so it is retired: destroyed once that frame has finished.
    m_device->retired().retire(std::move(*m_capture_shown));
  }
  const Capture &shown = m_capture_shown.emplace(std::move(*m_capture));
  m_capture.reset();
  return shown.view();
}

void Renderer::give_back(const FrameSlot &slot) noexcept {
  // Three things were taken for the frame before it was recorded, and a frame
  // that is never handed to the GPU must put each back, or the next frame to
  // use this slot is stuck:
  //
  // - The slot's fence was reset, to be signalled when the frame's work is
  //   done. The next frame in this slot waits for it, and would wait for ever.
  // - The window's image was taken (acquired), and is given back only by
  //   presenting it or by doing away with the swapchain.
  // - The acquire will signal `image_available`, and a semaphore that is
  //   signalled and never waited for cannot be handed to the next acquire.
  //
  // So an empty batch of work is handed to the GPU, waiting for that
  // semaphore and signalling the fence when done, and the swapchain is
  // rebuilt at the start of the next frame (draw_frame), which gives the
  // image back. If even that cannot be handed over, the renderer is marked
  // as unable to draw (m_stuck), and what went wrong first is what is
  // reported.
  try {
    const vk::SemaphoreSubmitInfo wait{
        .semaphore = *slot.image_available,
        .stageMask = vk::PipelineStageFlagBits2::eAllCommands,
    };
    m_device->queue().submit2(
        vk::SubmitInfo2{.waitSemaphoreInfoCount = 1, .pWaitSemaphoreInfos = &wait}, *slot.done);
  } catch (...) {
    // The first error is the one reported. The slot's fence will never be
    // signalled now (the GPU may only have run out of memory, and not be
    // lost), so the next frame in this slot would wait for ever.
    m_stuck = true;
  }
  m_rebuild = true;
}

void Renderer::let_everything_finish() {
  std::array<vk::Fence, frames_in_flight> done;
  std::ranges::transform(m_slots, done.begin(), [](const FrameSlot &slot) { return *slot.done; });
  static_cast<void>(
      m_device->handle().waitForFences(done, vk::True, std::numeric_limits<std::uint64_t>::max()));
  m_device->retired().frames_finished(0);
}

void Renderer::record(FrameSlot &slot, const Swapchain::Image &window, SceneTarget &target,
                      const ScreenPass &to_window, Colour clear, const View &view, const Sun &sun,
                      std::array<std::optional<std::uint32_t>, 2> shade_parts,
                      const Display &display, const glm::mat4 &back, const Scene &scene,
                      std::size_t maps, const DrawOverlay &overlay, Capture *capture) {
  const vk::raii::CommandBuffer &commands = slot.commands;
  commands.reset();
  commands.begin(
      vk::CommandBufferBeginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
  // Each pass is timed on the GPU (PassTimer): a time before the first, and
  // one after each, whether the frame has that pass or not.
  const auto row = static_cast<std::uint32_t>(&slot - m_slots.data());
  m_timer.begin(commands, row);

  // Before anything else, on a GPU that follows rays, the scene in the form
  // they are followed through: every part's solid where the part stands in
  // this frame (docs/notes/vulkan.md, "Following rays"). Building is a
  // command of its own kind and cannot be given inside a pass, so it is
  // here, and its time is counted with the shadows'.
  if (slot.solids) {
    slot.solids->build(commands, scene.placed_solids());
    if (slot.solids->handle() != slot.solids_shown) {
      slot.uniforms.show_solids(slot.solids->handle());
      slot.solids_shown = slot.solids->handle();
    }
  }
  // Then the sun's map: a pass of its own, to an image of its own size. It
  // sets its own viewport, so the window's is set after it.
  if (maps > 0) {
    m_sun_map.draw(commands, std::span{slot.from_the_sun}.first(maps), scene);
  }
  m_timer.end(commands, row, Pass::Shadows);
  // Then the clouds' shade, which the scene's shaders read: drawn every
  // frame, clouds or none, so that the picture is always one a shader may
  // read. With none it is only cleared. It sets its own viewport too. The
  // wide picture, then the fine one of the ground near the camera.
  m_cloud_shade.draw(commands, slot.uniforms, sun.clouds, sun.cloud, shade_parts[0]);
  m_fine_cloud_shade.draw(commands, slot.uniforms, sun.clouds, sun.cloud, shade_parts[1]);
  m_timer.end(commands, row, Pass::CloudShade);
  // Then the sky's tables, which set the viewport to their own sizes too.
  if (sun.air) {
    m_atmosphere.prepare(commands, *sun.air, view.eye, sun.towards,
                         sun.moon ? std::optional{sun.moon->towards} : std::nullopt);
  }

  // The viewport maps the shader's -1 to 1 coordinates onto the image, and the
  // scissor cuts off anything outside it. Both are set here and not in the
  // pipelines, so they simply follow the window's size. Both passes draw to
  // images of that size, so setting them once serves both.
  const vk::Extent2D extent = m_swapchain.extent();
  commands.setViewport(0, vk::Viewport{
                              .width = static_cast<float>(extent.width),
                              .height = static_cast<float>(extent.height),
                              .minDepth = 0.0F,
                              .maxDepth = 1.0F,
                          });
  commands.setScissor(0, vk::Rect2D{.extent = extent});

  // The first pass: the scene, to its own image.
  //
  // "Undefined" as the old layout says the previous contents may be thrown
  // away. The image was last used by the frame before, whose second pass read
  // it in a fragment shader, and this makes sure that has finished.
  change_layout(commands, target.colour.handle(),
                {.from = vk::ImageLayout::eUndefined,
                 .to = vk::ImageLayout::eColorAttachmentOptimal,
                 .access_before = vk::AccessFlagBits2::eShaderSampledRead,
                 .access_after = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .stage_before = vk::PipelineStageFlagBits2::eFragmentShader});
  // The depth image is started afresh every frame, so its old contents may be
  // thrown away too. What used it last is the frame before: its scene's pass
  // and, with smooth edges, its history pass, which read the depths in a
  // fragment shader. That frame may still be running (only the frame two
  // back is waited for), and a barrier orders this frame after work handed
  // to the queue earlier as well, so both uses are named: the depths must not
  // be cleared while they are being read.
  const auto depth_stages = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                            vk::PipelineStageFlagBits2::eLateFragmentTests;
  change_layout(commands, target.depth.handle(),
                {.from = vk::ImageLayout::eUndefined,
                 .to = vk::ImageLayout::eDepthAttachmentOptimal,
                 .access_before = vk::AccessFlagBits2::eDepthStencilAttachmentWrite |
                                  vk::AccessFlagBits2::eShaderSampledRead,
                 .access_after = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
                 .stage_before = depth_stages | vk::PipelineStageFlagBits2::eFragmentShader,
                 .stage_after = depth_stages,
                 .aspect = vk::ImageAspectFlagBits::eDepth});

  // With air, the sky is drawn first, over the whole picture, in a round of
  // rendering of its own with no depths. The scene is then drawn over it,
  // and its rendering keeps what is there instead of clearing it. The
  // barrier between them makes the sky's writes visible to the scene's, which
  // read the picture as they load it and blend nothing but write over it.
  if (sun.air) {
    const vk::RenderingAttachmentInfo sky_attachment{
        .imageView = target.colour.view(),
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eDontCare,
        .storeOp = vk::AttachmentStoreOp::eStore,
    };
    commands.beginRendering(vk::RenderingInfo{
        .renderArea = {.extent = extent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &sky_attachment,
    });
    m_atmosphere.draw(commands, row, view.view_projection, view.eye, sun, view.time);
    commands.endRendering();
    change_layout(commands, target.colour.handle(),
                  {.from = vk::ImageLayout::eColorAttachmentOptimal,
                   .to = vk::ImageLayout::eColorAttachmentOptimal,
                   .access_before = vk::AccessFlagBits2::eColorAttachmentWrite,
                   .access_after = vk::AccessFlagBits2::eColorAttachmentRead |
                                   vk::AccessFlagBits2::eColorAttachmentWrite});
  }
  m_timer.end(commands, row, Pass::Sky);

  // Then the sky's light on the scene: the sky all round the camera, drawn
  // into a cube; the cube blurred, level by level, for what shiny surfaces
  // reflect; and the nine numbers matt surfaces are lit by, worked out from
  // it and copied into this frame's values, where the scene's shader reads
  // them. Each pass draws to a picture of its own size, so the window's
  // viewport and scissor are set again after them.
  if (sun.air) {
    m_sky_picture.draw(commands, row, *sun.air, view.eye, sun);
    m_sky_reflections.blur(commands, m_sky_to_blur);
    m_sky_matt.gather(commands, m_sky_to_gather);
    m_sky_matt.copy_into(commands, slot.uniforms.buffer(), FrameUniforms::matt_light_offset());
    commands.setViewport(0, vk::Viewport{
                                .width = static_cast<float>(extent.width),
                                .height = static_cast<float>(extent.height),
                                .minDepth = 0.0F,
                                .maxDepth = 1.0F,
                            });
    commands.setScissor(0, vk::Rect2D{.extent = extent});
  }
  m_timer.end(commands, row, Pass::SkyLight);

  // And the air in front of the scene, worked out by a compute pass into the
  // table the scene's shader reads what it draws through.
  if (sun.air) {
    m_air_in_front.fill(
        commands, row, *sun.air,
        {.view_projection = view.view_projection, .eye = view.eye, .reach = air_reach}, sun);
  }
  m_timer.end(commands, row, Pass::AirInFront);

  // Clearing is not a command of its own: it is what happens to the image when
  // rendering to it begins (the "load operation").
  const vk::RenderingAttachmentInfo colour_attachment{
      .imageView = target.colour.view(),
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = sun.air ? vk::AttachmentLoadOp::eLoad : vk::AttachmentLoadOp::eClear,
      .storeOp = vk::AttachmentStoreOp::eStore,
      .clearValue =
          vk::ClearValue{vk::ClearColorValue{clear.red, clear.green, clear.blue, clear.alpha}},
  };
  // Depth starts at 0, which with reversed depth means "infinitely far away":
  // anything drawn is nearer. The depths are only needed while the scene is
  // being drawn, so they are not kept afterwards, unless something reads
  // them: the clouds' pass, to stop at what was drawn in front, and with
  // smooth edges the history pass, to find where each pixel was a frame ago.
  const bool smoothed = display.smoothing.has_value() && target.smoothed.has_value();
  const bool clouded = sun.cloud.has_value() || sun.clouds.has_value();
  const vk::RenderingAttachmentInfo depth_attachment{
      .imageView = target.depth.view(),
      .imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eClear,
      .storeOp =
          smoothed || clouded ? vk::AttachmentStoreOp::eStore : vk::AttachmentStoreOp::eDontCare,
      .clearValue = vk::ClearValue{vk::ClearDepthStencilValue{.depth = 0.0F}},
  };
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = {.extent = extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &colour_attachment,
      .pDepthAttachment = &depth_attachment,
  });
  const Pipeline &lit = m_pipelines[static_cast<std::size_t>(Look::Lit)];
  lit.bind(commands);
  // Bound once: it stays in place while the materials change after it, and
  // while the pipeline does, since all of them were built against the same
  // description of it.
  slot.uniforms.bind(commands, lit.layout());
  // Each model in the scene pushes a matrix and a colour for each of its
  // parts, and binds each part's material, and its pipeline if that is not
  // the one already bound.
  scene.draw(commands, m_pipelines);
  // The time is marked here, inside the pass, so that the sea's is its own.
  m_timer.end(commands, row, Pass::Scene);
  // The sea last, so that it is worked out only where nothing was drawn in
  // front of it. Its pipeline was built against the same layouts as the
  // scene's, and it is tested against the same depths and written to them.
  if (sun.sea) {
    m_sea.draw(commands, slot.uniforms, *sun.sea, std::ranges::any_of(view.sea_waves, is_a_wave),
               extent.height);
  }
  commands.endRendering();
  m_timer.end(commands, row, Pass::Sea);
  // For smooth edges, the things that moved by themselves are drawn again
  // over the depths, writing how far they moved (gfx::Movement). With the
  // same frame values, so that their depths agree with the scene's.
  if (smoothed) {
    target.smoothed->movement.draw(commands, slot.uniforms, scene);
  }
  m_timer.end(commands, row, Pass::Movement);

  // The depths are put in the layout a shader reads them in: they were last
  // tested by the pass that drew how far things moved, and written by the
  // scene's. The clouds' pass reads them, and so does the history pass.
  if (smoothed || clouded) {
    change_layout(commands, target.depth.handle(),
                  {.from = vk::ImageLayout::eDepthAttachmentOptimal,
                   .to = vk::ImageLayout::eShaderReadOnlyOptimal,
                   .access_before = vk::AccessFlagBits2::eDepthStencilAttachmentWrite |
                                    vk::AccessFlagBits2::eDepthStencilAttachmentRead,
                   .access_after = vk::AccessFlagBits2::eShaderSampledRead,
                   .stage_before = depth_stages,
                   .stage_after = vk::PipelineStageFlagBits2::eFragmentShader,
                   .aspect = vk::ImageAspectFlagBits::eDepth});
  }
  // The clouds are drawn over the scene's picture: to the same image, kept
  // as it is ("load") and with no depth image, since the pass reads the
  // depths as a picture and an image cannot be both at once. The barrier
  // before it is the one the sky has after it: this pass reads the picture as
  // it loads it, and again as it blends into it, so what the scene wrote must
  // be finished and visible first. Nothing in between draws to the picture.
  //
  // At half size they are first drawn apart, into a picture of their own
  // that begins each frame as "no cloud": no light, and all of what is
  // behind getting through. Nothing of last frame's is kept, so it is taken
  // from whatever layout it was in ("undefined") and cleared.
  const bool clouds_apart = clouded && display.cloud_detail == CloudDetail::Half;
  if (clouds_apart) {
    const vk::Extent2D small = target.clouds_apart.extent();
    change_layout(commands, target.clouds_apart.handle(),
                  {.from = vk::ImageLayout::eUndefined,
                   .to = vk::ImageLayout::eColorAttachmentOptimal,
                   // Last read by the pass that laid it over the frame
                   // before.
                   .access_before = vk::AccessFlagBits2::eShaderSampledRead,
                   .access_after = vk::AccessFlagBits2::eColorAttachmentRead |
                                   vk::AccessFlagBits2::eColorAttachmentWrite,
                   .stage_before = vk::PipelineStageFlagBits2::eFragmentShader});
    const vk::RenderingAttachmentInfo no_cloud{
        .imageView = target.clouds_apart.view(),
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eClear,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .clearValue = vk::ClearValue{vk::ClearColorValue{0.0F, 0.0F, 0.0F, 1.0F}},
    };
    commands.beginRendering(vk::RenderingInfo{
        .renderArea = {.extent = small},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &no_cloud,
    });
    commands.setViewport(0, vk::Viewport{.width = static_cast<float>(small.width),
                                         .height = static_cast<float>(small.height),
                                         .minDepth = 0.0F,
                                         .maxDepth = 1.0F});
    commands.setScissor(0, vk::Rect2D{.extent = small});
    if (sun.clouds) {
      m_clouds.draw(commands, slot.uniforms, target.cloud_source, *sun.clouds, CloudsOnto::Apart);
    }
    if (sun.cloud) {
      m_clouds.draw(commands, slot.uniforms, target.cloud_source, *sun.cloud, CloudsOnto::Apart);
    }
    commands.endRendering();
    // Back to the whole picture for the passes that follow.
    commands.setViewport(0, vk::Viewport{.width = static_cast<float>(extent.width),
                                         .height = static_cast<float>(extent.height),
                                         .minDepth = 0.0F,
                                         .maxDepth = 1.0F});
    commands.setScissor(0, vk::Rect2D{.extent = extent});
    change_layout(commands, target.clouds_apart.handle(),
                  {.from = vk::ImageLayout::eColorAttachmentOptimal,
                   .to = vk::ImageLayout::eShaderReadOnlyOptimal,
                   .access_before = vk::AccessFlagBits2::eColorAttachmentWrite,
                   .access_after = vk::AccessFlagBits2::eShaderSampledRead,
                   .stage_after = vk::PipelineStageFlagBits2::eFragmentShader});
  }
  if (clouded) {
    change_layout(commands, target.colour.handle(),
                  {.from = vk::ImageLayout::eColorAttachmentOptimal,
                   .to = vk::ImageLayout::eColorAttachmentOptimal,
                   .access_before = vk::AccessFlagBits2::eColorAttachmentWrite,
                   .access_after = vk::AccessFlagBits2::eColorAttachmentRead |
                                   vk::AccessFlagBits2::eColorAttachmentWrite});
    const vk::RenderingAttachmentInfo under_clouds{
        .imageView = target.colour.view(),
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eLoad,
        .storeOp = vk::AttachmentStoreOp::eStore,
    };
    commands.beginRendering(vk::RenderingInfo{
        .renderArea = {.extent = extent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &under_clouds,
    });
    // A layer first and one cloud over it: each is a veil over what is
    // there already, and neither knows of the other, so where the two
    // overlap the single cloud is simply drawn in front.
    if (clouds_apart) {
      m_clouds.lay_over(commands, target.clouds_apart_source);
    } else {
      if (sun.clouds) {
        m_clouds.draw(commands, slot.uniforms, target.cloud_source, *sun.clouds);
      }
      if (sun.cloud) {
        m_clouds.draw(commands, slot.uniforms, target.cloud_source, *sun.cloud);
      }
    }
    commands.endRendering();
  }
  m_timer.end(commands, row, Pass::Clouds);

  // The second pass: the scene's picture, to the window's image.
  //
  // An image cannot be drawn to and read by a shader in the same layout, so
  // the scene's is changed from the one to the other. The barrier also puts
  // the two passes in order: the scene's colours must be completely written
  // before the second pass reads them.
  change_layout(commands, target.colour.handle(),
                {.from = vk::ImageLayout::eColorAttachmentOptimal,
                 .to = vk::ImageLayout::eShaderReadOnlyOptimal,
                 .access_before = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .access_after = vk::AccessFlagBits2::eShaderSampledRead,
                 .stage_after = vk::PipelineStageFlagBits2::eFragmentShader});
  // Between the two, for smooth edges, a pass of its own mixes the scene's
  // picture into the frames before it, and the result is what goes to the
  // window. The scene's picture is in the layout that pass reads it in, as
  // are the picture of how far things moved and, since before the clouds,
  // the depths.
  const ScreenSource *shown = &target.source;
  if (smoothed) {
    const std::size_t mixed = target.smoothed->history.mix(commands, display.smoothing->fresh_share,
                                                           display.smoothing->spread, back);
    shown = &target.smoothed->shown.at(mixed);
  }
  m_timer.end(commands, row, Pass::History);
  change_layout(commands, window.image,
                {.from = vk::ImageLayout::eUndefined,
                 .to = vk::ImageLayout::eColorAttachmentOptimal,
                 .access_before = {},
                 .access_after = vk::AccessFlagBits2::eColorAttachmentWrite});
  // Nothing is cleared: the pass writes every pixel, so what the image held
  // does not matter ("don't care").
  const vk::RenderingAttachmentInfo window_attachment{
      .imageView = *window.view,
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eDontCare,
      .storeOp = vk::AttachmentStoreOp::eStore,
  };
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = {.extent = extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &window_attachment,
  });
  const DisplayConstants constants = DisplayConstants::from(display);
  to_window.draw(commands, *shown, std::as_bytes(std::span{&constants, 1}));
  // The overlay is drawn last, on top of the finished picture, in the same
  // round of rendering: like the pass before it, it draws to the window's
  // image alone and knows nothing about depth.
  if (overlay) {
    overlay(*commands, m_swapchain.format());
  }
  commands.endRendering();
  m_timer.end(commands, row, Pass::Window);

  // A frame that is kept is brought to the window's colours a second time,
  // into the capture's image, with no overlay over it. After the last pass
  // that is timed, so that keeping a frame does not show up as one of them
  // taking longer.
  if (capture != nullptr) {
    capture->record(commands, {0.0F, 0.0F, 0.0F, 1.0F}, [&] {
      to_window.draw(commands, *shown, std::as_bytes(std::span{&constants, 1}));
    });
  }

  change_layout(commands, window.image,
                {.from = vk::ImageLayout::eColorAttachmentOptimal,
                 .to = vk::ImageLayout::ePresentSrcKHR,
                 .access_before = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .access_after = {}});
  commands.end();
}

} // namespace airship::gfx
