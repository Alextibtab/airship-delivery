export module airship.gfx:renderer;

import std;
import glm;
import vulkan;
import airship.core;
import :air_in_front;
import :clouds;
import :capture;
import :device;
import :environment;
import :frame;
import :gathered_light;
import :history;
import :light_cube;
import :material;
import :memory;
import :mesh;
import :model;
import :movement;
import :pipeline;
import :scene;
import :screen;
import :sea;
import :shadow;
import :sky;
import :sky_light;
import :sky_picture;
import :sun_map;
import :swapchain;
import :texture;
import :timing;

export namespace airship::gfx {

// A colour in linear light: 0 is black and 1 is a screen's brightest white,
// though light itself may be brighter. Lighting maths only works on linear
// values, so that is what the renderer uses throughout.
struct Colour {
  float red{};
  float green{};
  float blue{};
  float alpha = 1.0F;

  // Converts from the 0 to 255 sRGB values that colour pickers and image files
  // use. sRGB is not linear: 128 is about 22% as bright as 255, not half.
  [[nodiscard]] static Colour from_srgb(std::uint8_t red, std::uint8_t green, std::uint8_t blue);
};

// How light of any brightness is brought into the range a screen can show,
// from 0 to 1, as the picture goes to the window. shaders/display.slang has
// the curves and docs/notes/tone-mapping.md compares them. The numbers are
// the shader's TONE_MAP constants.
enum class ToneMap : std::uint32_t {
  // No curve: whatever is brighter than 1 is cut off at 1.
  Clamp = 0,
  // x / (1 + x). The simplest curve; dim and flat.
  Reinhard = 1,
  // A fit to the film industry's ACES curve: contrast, and a filmic look.
  Aces = 2,
  // The Khronos group's "PBR Neutral": colours dimmer than about 0.8 arrive
  // as they are.
  Neutral = 3,
};

// Smooth edges, by temporal anti-aliasing (docs/notes/anti-aliasing.md): each
// frame is drawn from a different spot inside the pixel and mixed into the
// frames before it.
struct Smoothing {
  // How many frames go by before the spots come round again (jitter_offset).
  // Eight is Bevy's figure. From 1 to longest_jitter_cycle.
  std::uint32_t cycle = 8;
  // How much of what is shown is the newest frame, and how far the frames
  // before may be from its neighbourhood before they are pulled in
  // (HistoryConstants has both at length).
  //
  // The spread is 4 and not the 1 Bevy uses. Shadows' edges are what decide
  // it: the steps of a shadow map's pixels can be a hundred screen pixels
  // apart close up, where every frame's 3 by 3 neighbourhood looks flat, and
  // held to 1 deviation each frame's own steps came through the mix. At 4
  // they are averaged away (docs/notes/anti-aliasing.md, "What it will and
  // will not do for shadows"). Things that move are followed, so the looser
  // hold does not leave them trailing; the panel's slider is there to check.
  float fresh_share = 0.1F;
  float spread = 4.0F;
};

// How big the clouds are drawn.
enum class CloudDetail : std::uint32_t {
  // At the picture's own size, straight over it.
  Full,
  // At half its size each way, in a picture of their own that is then laid
  // over it: a quarter of the walks, which is where the clouds' cost is.
  Half,
};

// How the finished picture of the scene is brought to the window.
struct Display {
  // A camera's exposure, in stops: each stop up doubles the light and each
  // stop down halves it. 0 leaves it as it is.
  float exposure_stops = 0.0F;
  ToneMap tone_map = ToneMap::Clamp;
  // Smooth edges, or nothing for the picture as each frame draws it. The mix
  // follows the camera. For now it does not follow things that move by
  // themselves: those trail behind themselves.
  std::optional<Smoothing> smoothing = std::nullopt;
  // How big the clouds are drawn (docs/notes/clouds.md, "At half size").
  CloudDetail cloud_detail = CloudDetail::Half;
  // How much noise is added to the picture just before it is rounded to the
  // window's 8 bits a colour, in steps of those 8 bits either way: 1 is what
  // hides the edges between one step and the next, and 0 adds none
  // (docs/notes/tone-mapping.md, "Rounding to the window's 8 bits").
  float rounding_noise = 1.0F;
};

// A Display as the shader of the pass to the window reads it: push constants,
// which must match DisplayConstants in shaders/display.slang.
struct DisplayConstants {
  // What the scene's light is multiplied by.
  float exposure = 1.0F;
  // A ToneMap's number.
  std::uint32_t tone_map = 0;
  // The noise before rounding, in steps of the image's 8 bits.
  float rounding_noise = 0.0F;
  // The frame's number, which the noise's pattern is made from.
  std::uint32_t frame = 0;
  // 1 if the image drawn to keeps colours in the sRGB encoding, 0 if not.
  std::uint32_t encoded = 0;

  // `frame` is the number of the frame being drawn, and `encoded` whether
  // the image the pass draws to is an sRGB one: the noise is added to the
  // number that gets rounded, which there is the encoded one.
  [[nodiscard]] static DisplayConstants from(const Display &display, std::uint32_t frame = 0,
                                             bool encoded = false);
};

// Whether an image of this format keeps its colours in the sRGB encoding,
// which the GPU then applies to what a shader returns: what `encoded` above is
// to be told. It knows the two usual sRGB formats of a window's images.
[[nodiscard]] constexpr bool encodes_srgb(vk::Format format) {
  return format == vk::Format::eB8G8R8A8Srgb || format == vk::Format::eR8G8B8A8Srgb;
}

// Something that adds its own drawing on top of a frame, such as the debug UI.
// It is called while the frame is being recorded and is given the command buffer
// to record into. Rendering to the window's image has already begun.
//
// It is also told the pixel format of that image, every time, because the format
// is not fixed: there is none until the window first has an area, and a rebuilt
// swapchain may come back with a different one. A pipeline is built for one
// format, so the overlay must check this before it draws.
//
// It must not change the scene being drawn (Scene::place). By the time it is
// called the scene's shadows and the scene itself have been recorded as they
// were, and when the frame is handed over the scene is told that where things
// are is where that frame showed them (Scene::frame_drawn). Moved in between,
// a thing would be remembered somewhere it was never drawn.
//
// If it throws, the frame is abandoned and the exception leaves draw_frame.
// The renderer can draw the next frame as usual, as long as putting back
// what the frame took succeeds (Renderer::draw_frame says more).
using DrawOverlay = std::function<void(vk::CommandBuffer commands, vk::Format target_format)>;

// How many frames may be "in flight": recorded by the CPU and handed to the
// GPU, which has not finished drawing them yet. With one, the CPU would wait
// for each frame to be drawn before starting on the next, and each of the two
// would sit idle while the other worked. With two, the CPU records a frame
// while the GPU draws the one before.
//
// The price is that whatever the CPU writes afresh each frame has to exist
// this many times over, so that writing the next frame's does not disturb what
// the GPU is still reading for the last. More than two would add delay between
// input and picture for little gain.
inline constexpr std::size_t frames_in_flight = 2;

// Draws frames to the window: the scene it is handed, on a plain background,
// seen through a camera and lit by one sun. It does not decide what is in the
// scene.
//
// A frame is drawn in two passes. The scene is drawn to an image the renderer
// owns, and that image is then brought to the window's, where the overlay is
// drawn on top (docs/notes/vulkan.md, "Passes").
class Renderer {
public:
  // The device must have been created with a surface, and must outlive this.
  // The compiled shaders are read from shader_directory.
  Renderer(const Device &device, core::Extent size, const std::filesystem::path &shader_directory);
  // Waits for the GPU to finish before the Vulkan objects are destroyed.
  ~Renderer();

  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;

  // Tells the renderer the window's new size in pixels. The swapchain is rebuilt
  // at the start of the next frame.
  void resize(core::Extent size);

  // Tells the renderer that what it draws next has nothing to do with what it
  // drew before: another scene, or a camera that has jumped. With smooth
  // edges on, the next frame is then shown alone and not mixed into the
  // frames before it. Without, it does nothing.
  void start_afresh();

  // How long the last frame whose times are known took on the GPU, pass by
  // pass (PassTimer). A frame's times are known a couple of frames after it
  // was drawn, when its slot comes round again. Nothing before then, or on a
  // GPU that cannot time its work.
  [[nodiscard]] const std::optional<PassTimes> &gpu_times() const { return m_gpu_times; }
  // How many frames' times have come in so far: it goes up by one each time
  // gpu_times is a new frame's, and not while no frame is drawn (a
  // minimised window, say). For keeping a history without repeats.
  [[nodiscard]] std::uint64_t gpu_times_count() const { return m_gpu_times_count; }

  // Draws and presents one frame, waiting for the display's refresh. Returns
  // false if nothing could be drawn: the window has no area or is hidden, or the
  // swapchain has to be rebuilt first. The caller should then wait a little itself.
  //
  // `view` is where the scene is seen from, `sun` lights everything drawn, and `display` says how
  // the result is brought to the screen. `scene` is what is drawn; it must have been made with this
  // renderer's surroundings, and one with nothing in it is allowed.
  //
  // A view that asks for shadows (View::shadows) has the sun's map drawn for
  // it first. Throws Error if such a view is not a camera's.
  //
  // A frame that throws while it is being recorded (from `overlay`, say) is
  // not drawn, and leaves the renderer able to draw the next one: what it had
  // taken is put back (give_back). With smooth edges on, the next is shown
  // alone, as after start_afresh. If even putting it back fails, or the
  // frame fails when it is handed to the GPU, the error is passed on as it
  // is and the renderer cannot draw again: a later draw_frame throws Error at
  // once rather than waiting for ever. A failure to show a frame that was
  // handed over is passed on too, and nothing is promised after it: the
  // window's image may still be taken (Swapchain::present), so a caller that
  // catches it should not count on drawing on.
  //
  // `clear` is part of the scene's picture: light like any other, so it may be
  // brighter than 1, and it goes through `display` with everything else.
  //
  // A frame that is drawn is noted on the scene (Scene::frame_drawn), which
  // is why the scene is not const: it keeps where each thing was in the last
  // frame, for following things that move.
  bool draw_frame(Colour clear, const View &view, const Sun &sun, const Display &display,
                  Scene &scene, const DrawOverlay &overlay = {});

  // Keeps the next frame that is drawn as a picture as well (Capture): what
  // goes to the window, without the overlay. Drawing that frame then waits
  // for the GPU to finish it, which an ordinary frame does not, so this is
  // for a picture now and then and for writing out a run of frames, not for
  // every frame of a game being played. Where the window's format is one
  // that cannot be kept (can_capture), the request is dropped the next time
  // a frame is asked for, and is not left waiting for a window that could.
  void capture_next_frame() { m_capture_wanted = true; }
  // The picture of the last frame that was kept, handed over once: nothing
  // until a frame asked for has been drawn, and nothing again after.
  [[nodiscard]] std::optional<Pixels> take_capture() {
    return std::exchange(m_captured, std::nullopt);
  }
  // The same picture on the GPU, for a shader to read: for showing it in the
  // debug panel. The image it is in is set aside, so frames kept later go to
  // another and this one does not change. Nothing if no frame has been kept
  // since the last call, and then what was set aside before stays.
  //
  // One picture is set aside at a time. The view handed out before is good
  // for the frames already drawn and for no later one, so an overlay must be
  // given the new view before the next frame.
  [[nodiscard]] std::optional<vk::ImageView> set_capture_aside();

  // What a Scene needs from the renderer that will draw it: how its materials
  // are laid out, how its textures are read, and the material of anything with
  // no picture on it. They belong to this renderer, so a scene made with them
  // must be destroyed before it.
  [[nodiscard]] ModelSurroundings surroundings() const;
  // The sun's maps as grey pictures, for the debug panel (SunMap::pictures).
  [[nodiscard]] std::span<const vk::ImageView> sun_map_pictures() const {
    return m_sun_map.pictures();
  }

private:
  // What one frame in flight has to itself. The renderer has frames_in_flight
  // of these and takes turns with them: a frame may only use a slot once the
  // frame that used it last has been drawn.
  struct FrameSlot {
    // Commands are recorded into a buffer and submitted to the GPU as a batch.
    vk::raii::CommandBuffer commands;
    // A semaphore orders work on the GPU: this one holds the drawing back
    // until the window's image is ready to be drawn to.
    vk::raii::Semaphore image_available;
    // A fence lets the CPU wait for the GPU: this one says the frame's
    // commands have all run, so the slot may be used again.
    vk::raii::Fence done;
    // What every draw of the frame shares: the camera's matrix and the sun.
    FrameUniforms uniforms;
    // The same for the passes that draw the sun's maps, one for each map
    // there may be: in each, the camera's matrix is the sun's for that map.
    std::vector<FrameUniforms> from_the_sun;
    // Which working-out of the sky's light these point at (m_sky_number).
    std::uint64_t sky_shown = 0;
    // Whether `uniforms` points at the sky's own light (m_sky_reflections)
    // instead, as it does while the sun has air.
    bool lit_by_sky = false;
  };

  // Puts back what a frame took before it was recorded, when recording it
  // failed and it will not be handed to the GPU: its fence, the window's
  // image and the semaphore the image was taken with.
  void give_back(const FrameSlot &slot) noexcept;

  // For a frame that cannot be drawn: the window has no images, or none could
  // be had in time. That can last, as with a minimised or hidden window, while
  // the game goes on and may replace its scene many times. With no frame being
  // submitted, the device's queue of retired objects would never be told that
  // anything had finished, and they would pile up. So this waits for the
  // frames still in flight, which takes no time once they have been drawn, and
  // tells the queue that none is left.
  void let_everything_finish();

  // What the scene is drawn to. All of it is the size of the window's images
  // and is made again, together, when that changes.
  struct SceneTarget {
    // The scene's colours, in scene_colour_format.
    Image colour;
    // One depth per pixel: how far away the nearest thing drawn there so far
    // is.
    Image depth;
    // How the pass that brings the picture to the window reads `colour`.
    ScreenSource source;
    // How the clouds' pass reads `depth`.
    CloudSource cloud_source;
    // The clouds drawn apart, at half the size each way, in the colours'
    // format, and how laying them over the colours reads it and `depth`.
    Image clouds_apart;
    CloudsApartSource clouds_apart_source;
    // How far each moving thing moved, the mix of the frames so far, and how
    // the pass to the window reads each of the mix's two pictures. Made the
    // first time smooth edges are asked for: it is three more pictures the
    // size of the window.
    struct Smoothed {
      Movement movement;
      History history;
      std::array<ScreenSource, 2> shown;
    };
    std::optional<Smoothed> smoothed = std::nullopt;
  };

  // The scene's target and the pass to the window are handed over, not read
  // from the members: draw_frame has just made sure both exist, and a
  // reference says so where an optional member would have to be taken on
  // trust.
  //
  // `maps` is how many of the sun's maps are drawn first, from the first
  // that many of the slot's `from_the_sun`.
  //
  // `shade_part` is which strip of the clouds' shade is drawn, or nothing for
  // all of it (ShadeWatch).
  //
  // `back` takes a place in this frame to where it was in the last one, for
  // the history pass (HistoryConstants).
  //
  // `capture`, if there is one, is what the frame is kept in as well.
  void record(const FrameSlot &slot, const Swapchain::Image &window, SceneTarget &target,
              const ScreenPass &to_window, Colour clear, const View &view, const Sun &sun,
              std::optional<std::uint32_t> shade_part, const Display &display,
              const glm::mat4 &back, const Scene &scene, std::size_t maps,
              const DrawOverlay &overlay, Capture *capture);

  const Device *m_device;
  Swapchain m_swapchain;
  core::Extent m_size;
  bool m_rebuild = false;
  // Set when a frame slot was left waiting on a fence nothing will signal: a
  // frame that failed could not be put back (give_back). The renderer cannot
  // draw again, and says so rather than wait.
  bool m_stuck = false;

  // Command buffers are allocated from a pool, which owns their memory.
  vk::raii::CommandPool m_pool{nullptr};

  // How the values every draw of a frame shares are laid out. Each slot has
  // its own copy of the values.
  vk::raii::DescriptorSetLayout m_frame_layout;
  // The light from the surroundings as the shader needs it, the surroundings
  // it was worked out from, and how many times it has been worked out. It is
  // done again only when a frame's surroundings differ from the last one's.
  SkyLight m_sky;
  Surroundings m_surroundings;
  std::uint64_t m_sky_number = 0;
  // Declared after the pool, the layout and the sky, which the slots are made
  // from and must be destroyed before.
  std::vector<FrameSlot> m_slots;
  // The slot the next frame will use.
  std::size_t m_next_slot = 0;
  // Every draw reads its material's pictures, because there is one pipeline.
  // A mesh that lacks one is given a single white pixel in its place, which
  // changes nothing when multiplied in. These are what surroundings() hands
  // out.
  vk::raii::Sampler m_sampler;
  vk::raii::DescriptorSetLayout m_material_layout;
  Texture m_white_texture;
  Material m_plain;
  // Draw the scene's meshes: one pipeline for each Look, in the enum's order.
  // They draw to the scene's own image, whose format never changes, so they
  // are built once. Declared after the two layouts they are built against.
  std::array<Pipeline, look_count> m_pipelines;
  // The sun's picture of the scene, drawn before the scene itself in any
  // frame whose view asks for shadows. Nothing reads it yet.
  SunMap m_sun_map;
  // The sky drawn from the air, for a frame whose sun has some (Sun::air).
  Sky m_atmosphere;
  // The sky's light on the scene, for the same frames (docs/notes/sky.md,
  // "The sky lights the scene"): a picture of the sky all round the camera,
  // drawn each frame; that picture blurred by roughness, which is what
  // shiny surfaces reflect; and the nine numbers matt surfaces are lit by,
  // which the GPU copies into the frame's values. Each of the last two reads
  // the picture through a source of its own. Declared in this order: each is
  // made from the ones before.
  SkyPicture m_sky_picture;
  LightCube m_sky_reflections;
  ScreenSource m_sky_to_blur;
  GatheredLight m_sky_matt;
  ScreenSource m_sky_to_gather;
  // The air in front of the scene, filled each frame under a sky, and the
  // table of no air that the scene's shaders read where there is none.
  AirInFront m_air_in_front;
  PlainAir m_no_air;
  // The clouds, drawn over the scene's picture.
  Clouds m_clouds;
  // Their shade on what is below them, which the scene's shaders read, and
  // what says how much of it to draw each frame.
  CloudShade m_cloud_shade;
  ShadeWatch m_shade_watch;
  // The sea, drawn in the scene's pass after the scene.
  SeaSurface m_sea;
  // Empty until the first frame, and replaced when the window's size changes.
  std::optional<SceneTarget> m_target;

  // The pass that brings the scene's picture to the window. Its shader code is
  // kept, because the pass is built for one image format and has to be built
  // again if the swapchain's format changes.
  std::vector<std::uint32_t> m_display_code;
  // The same for the pass that mixes each frame into the ones before.
  std::vector<std::uint32_t> m_history_code;
  // And for the pass that draws how far each moving thing moved.
  std::vector<std::uint32_t> m_moved_code;
  // How many frames have been handed to the GPU, which picks the spot in the
  // pixel that the next is drawn from.
  std::uint64_t m_frames_drawn = 0;
  // The view and projection that the last of them was drawn with, as the
  // caller gave it, before any moving for smooth edges. None before the
  // first frame.
  std::optional<glm::mat4> m_view_before;
  vk::raii::Sampler m_screen_sampler;
  vk::raii::DescriptorSetLayout m_screen_source_layout;
  // Times each pass on the GPU, one row for each frame slot.
  PassTimer m_timer;
  std::optional<PassTimes> m_gpu_times;
  std::uint64_t m_gpu_times_count = 0;
  // For each slot, whether the frame handed over in it has times not yet
  // taken into m_gpu_times.
  std::array<bool, frames_in_flight> m_times_to_take{};
  // For keeping a frame as a picture: whether the next is to be kept. (Here,
  // beside the other small members, and not with the rest further down, so
  // that the class has no gaps in it.)
  bool m_capture_wanted = false;
  std::optional<ScreenPass> m_to_window;
  // What the last frame kept is in, and the next will be if it fits.
  std::optional<Capture> m_capture;
  // When the window is no longer the size or format of that one, or there is
  // none, the next frame is kept in this, made to fit, and it takes
  // m_capture's place once a frame has been drawn into it.
  std::optional<Capture> m_capture_next;
  // The one that was set aside to be shown (set_capture_aside).
  std::optional<Capture> m_capture_shown;
  // The last picture kept, until it is taken.
  std::optional<Pixels> m_captured;
};

} // namespace airship::gfx
