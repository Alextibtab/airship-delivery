export module airship.gfx:clouds;

import std;
import glm;
import vulkan;
import :cloud_cover;
import :cloud_noise;
import :device;
import :frame;
import :memory;
import :screen;
import :texture;

export namespace airship::gfx {

// What the cloud's shader is sent with each draw (shaders/cloud-shape.slang's
// CloudConstants: same fields, same order).
struct CloudConstants {
  // The middle of the cloud's box; w: the share of light lost in a metre.
  glm::vec4 centre;
  // Half the box's size; w: how much the edges are eaten away.
  glm::vec4 half_size;
  // x: which cloud; y: how many steps the walk takes; z: what the light
  // scattered many times is multiplied by; w: 0 for one cloud, 1 for a
  // layer.
  glm::vec4 shape;
  // For a layer. x: the share of the sky that is cloud; y: how far across a
  // small cloud is; z, w: how fast the clouds drift east and south.
  glm::vec4 layer{0.0F};
  // For a layer's walk. x: the least a step is, as a share of how far it has
  // come; y: how far from the camera the layer is drawn, in metres. For the
  // clouds' shade alone, which fills them in (CloudShade::draw). z: how many
  // metres of ground the picture being drawn is across; w: how many metres
  // a pixel of it is.
  glm::vec4 walk{0.0F};

  // A cloud's numbers as the shader wants them, each held to what it can
  // draw: a box of some size, nothing below nothing. Throws Error if any of
  // them is not a number or is infinite.
  [[nodiscard]] static CloudConstants from(const Cloud &cloud);
  // A layer's: its base and height as the box's bottom and top, a cover
  // from 0 to 1, clouds of some size. Throws Error as one cloud's does.
  [[nodiscard]] static CloudConstants from(const CloudLayer &layer);
};

class Clouds;

// What a draw of the clouds reads besides the frame's values: the depths of
// what the scene drew, the noise, and the map of where a layer's clouds are. One is made for each
// picture of depths, so again when the window changes size.
//
// The clouds it was made by and the depths must outlive it, and the GPU must
// have finished any work that uses it before it is destroyed.
class CloudSource {
public:
  // `depths` must be in the layout for being read by a shader whenever the
  // clouds are drawn with this. `sampler` is how they are read: the shader
  // takes one pixel's depth as it is, so any will do.
  CloudSource(const Device &device, const Clouds &clouds, vk::ImageView depths,
              vk::Sampler sampler);

  [[nodiscard]] vk::DescriptorSet set() const { return *m_set; }

private:
  vk::raii::DescriptorPool m_pool{nullptr};
  vk::raii::DescriptorSet m_set{nullptr};
};

struct CloudsOptions {
  // Compiled shaders/clouds.slang, shaders/cloud-noise.slang and
  // shaders/cloud-upsample.slang (see load_spirv).
  std::span<const std::uint32_t> code;
  std::span<const std::uint32_t> noise_code;
  std::span<const std::uint32_t> upsample_code;
  // The format of the picture the clouds are drawn over. It must be one that
  // can be blended into, which every format the scene is drawn in is.
  vk::Format target_format = vk::Format::eUndefined;
  // From create_frame_layout. Must outlive the clouds.
  vk::DescriptorSetLayout frame_layout{};
};

// What laying clouds drawn apart over the scene's picture reads: the picture
// they were drawn into, and the scene's depths. One is made for each pair, so
// again when the window changes size.
//
// The clouds it was made by and both pictures must outlive it, and the GPU
// must have finished any work that uses it before it is destroyed.
class CloudsApartSource {
public:
  // Both must be in the layout for being read by a shader whenever
  // Clouds::lay_over is drawn with this. `sampler` is how they are read: the
  // shader takes pixels as they are, so any will do.
  CloudsApartSource(const Device &device, const Clouds &clouds, vk::ImageView apart,
                    vk::ImageView depths, vk::Sampler sampler);

  [[nodiscard]] vk::DescriptorSet set() const { return *m_set; }

private:
  vk::raii::DescriptorPool m_pool{nullptr};
  vk::raii::DescriptorSet m_set{nullptr};
};

// Where a draw of the clouds goes.
enum class CloudsOnto : std::uint8_t {
  // Straight over the scene's picture, which is being drawn to.
  Picture,
  // Into a picture of their own that is being drawn to, of the scene's
  // format and any size, cleared beforehand to no light and an alpha of 1
  // ("no cloud"). Clouds::lay_over then puts it over the scene's picture.
  // Drawn at half the scene's size each way this is a quarter of the walks,
  // which is where the clouds' cost is (docs/notes/clouds.md, "At half
  // size").
  Apart,
};

// Draws a cloud over the scene's picture (docs/notes/clouds.md): a
// full-screen pass that walks through the cloud along each pixel's line of
// sight, and lays what it finds over the picture like a veil
// (ScreenBlend::Veil).
//
// Constructing it fills the noise, which waits for the GPU. The device must
// outlive it.
class Clouds {
public:
  // How many steps the walk through the cloud takes at most, and for a layer
  // the least a step is, as a share of how far it has come. A layer's
  // `step_rate` multiplies the first and divides the second.
  static constexpr int steps = 160;
  static constexpr float layer_step = 0.012F;

  Clouds(const Device &device, const CloudsOptions &options);

  // The smallest a layer's clouds can be asked to be, in metres across.
  static constexpr float least_cloud_size = 100.0F;

  [[nodiscard]] const CloudNoise &noise() const { return m_noise; }
  [[nodiscard]] const CloudCover &cover() const { return m_cover; }
  // What a CloudSource is made against.
  [[nodiscard]] vk::DescriptorSetLayout source_layout() const { return *m_source_layout; }
  // The noise and the map of clouds alone, which say what shape the clouds
  // are: what the pass that draws their shade reads (CloudShade).
  [[nodiscard]] vk::DescriptorSetLayout shape_layout() const { return *m_shape_layout; }
  // What a CloudsApartSource is made against.
  [[nodiscard]] vk::DescriptorSetLayout apart_layout() const { return *m_apart_layout; }

  // Draws `cloud` over the picture being drawn to, which must be the one
  // whose depths `source` reads, with no depth image of its own in the pass.
  // The viewport and the scissor must have been set, and `frame` written
  // with this frame's values.
  //
  // With CloudsOnto::Apart the picture being drawn to is one of the clouds'
  // own, of any size: the depths `source` reads are still the scene's, and
  // each pixel takes the depth of the place it stands for.
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
            const CloudSource &source, const Cloud &cloud,
            CloudsOnto onto = CloudsOnto::Picture) const;
  // The same for a layer of clouds over the whole sky.
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
            const CloudSource &source, const CloudLayer &layer,
            CloudsOnto onto = CloudsOnto::Picture) const;

  // Lays clouds drawn apart over the scene's picture, which is being drawn
  // to with no depth image and with the viewport and the scissor set to all
  // of it. Each of the scene's pixels takes its clouds from the pixels of
  // the smaller picture that were walked to about its own depth, so that a
  // hill in front of a cloud keeps a clean edge.
  void lay_over(const vk::raii::CommandBuffer &commands, const CloudsApartSource &source) const;

private:
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
            const CloudSource &source, const CloudConstants &constants, CloudsOnto onto) const;

  CloudNoise m_noise;
  CloudCover m_cover;
  vk::raii::DescriptorSetLayout m_source_layout;
  vk::raii::DescriptorSetLayout m_apart_layout;
  vk::raii::DescriptorSetLayout m_shape_layout;
  ScreenPass m_pass;
  // The same shader, laid onto a picture that is itself a veil.
  ScreenPass m_apart_pass;
  ScreenPass m_lay_over;
};

// The clouds' shade given as one number: the same share of the sun gets
// through everywhere. With nothing said it is all of it, which is what the
// scene's shaders are pointed at where no clouds' shade is drawn, so that
// they need no second way of working. Given a share, it is a shade whose
// every pixel is known, for tests.
//
// The device must outlive it, and the GPU must have finished any work that
// uses it before it is destroyed.
class PlainShade {
public:
  // `through` is held to 0 to 1. Throws Error if it is not a number, or the
  // picture cannot be made.
  explicit PlainShade(const Device &device, float through = 1.0F);

  [[nodiscard]] ShadeSource source() const {
    return {.picture = m_picture.view(), .sampler = *m_sampler};
  }
  [[nodiscard]] const Texture &picture() const { return m_picture; }

private:
  Texture m_picture;
  vk::raii::Sampler m_sampler;
};

struct CloudShadeOptions {
  // Compiled shaders/cloud-shade.slang (see load_spirv).
  std::span<const std::uint32_t> code;
  // From create_frame_layout. Must outlive the shade.
  vk::DescriptorSetLayout frame_layout{};
  // How many metres of ground the picture is across: the wide picture's, or
  // cloud_shade_fine_across for the fine one. Throws Error from the
  // constructor if it is not above nothing.
  float across = cloud_shade_across;
};

// The clouds' shade (docs/notes/clouds.md, "Their shadows"): a picture, seen
// from straight above, of how much of the sun's light gets through the
// clouds to what is below, from 0 to 1. Some or all of it is drawn afresh
// each frame, and the shaders that light the scene read it (`cloud_shade` in
// shaders/frame-inputs.slang).
//
// A pixel is a place on the ground, at a height of nothing, and holds what
// gets through along the line from there to the sun. Everything else on
// that line, below the clouds, is shaded the same, so the one picture
// serves the sea, the hills and an airship above them. Where the picture
// lies and how much ground it covers is in the frame's values
// (shade_place): cloud_shade_across metres around the camera, each pixel
// a fixed piece of the clouds' pattern, which the wind carries over the
// ground. A second one of these is the fine picture, the same over
// cloud_shade_fine_across metres.
//
// The clouds and the device must outlive it, and the GPU must have finished
// any work that uses it before it is destroyed.
class CloudShade {
public:
  // One number a pixel, from 0 to 1 in 255 steps.
  static constexpr vk::Format format = vk::Format::eR8Unorm;

  CloudShade(const Device &device, const Clouds &clouds, const CloudShadeOptions &options);

  // This picture alone, as the wide one. `with_fine` puts another's beside
  // it as the fine one.
  [[nodiscard]] ShadeSource source() const {
    return {.picture = m_picture.view(), .sampler = *m_sampler};
  }
  [[nodiscard]] ShadeSource source(const CloudShade &with_fine) const {
    return {.picture = m_picture.view(), .sampler = *m_sampler, .fine = with_fine.m_picture.view()};
  }
  [[nodiscard]] const Image &picture() const { return m_picture; }

  // Draws the shade of `layer` and of `cloud`, whichever there are, as
  // rendering of its own: what is drawn starts at 1 everywhere and each
  // multiplies what is there, so with neither it is the shade of a clear
  // sky. It sets the viewport and the scissor for itself, and leaves the
  // picture in the layout for being read by a shader. `frame` must have been
  // written with this frame's values, which say where the sun is and where
  // the picture lies. Throws Error as CloudConstants::from does.
  //
  // With `part`, only that one of cloud_shade_parts level strips is drawn
  // afresh and the rest of the picture is kept as it was, which it must
  // have been drawn whole at least once to be (ShadeWatch says which to ask
  // for). Throws Error if there is no such strip.
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
            const std::optional<CloudLayer> &layer, const std::optional<Cloud> &cloud,
            std::optional<std::uint32_t> part = std::nullopt) const;

private:
  float m_across;
  Image m_picture;
  vk::raii::Sampler m_sampler;
  vk::raii::DescriptorPool m_pool{nullptr};
  vk::raii::DescriptorSet m_set{nullptr};
  ScreenPass m_pass;
};

} // namespace airship::gfx
