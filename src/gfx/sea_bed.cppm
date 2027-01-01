// The ground under and beside the sea, as a picture the sea's shader reads
// to know how deep the water is at a place: foam where it is shallow, and
// the sand seen through it (docs/notes/sea.md, "The shore").
export module airship.gfx:sea_bed;

import std;
import glm;
import vulkan;
import :device;
import :memory;

export namespace airship::gfx {

// The most patches of ground a sea is told of: as many places as the frame's
// values have for them (FrameConstants::sea_bed_patches).
inline constexpr std::size_t most_sea_bed_patches = 16;

// How many pixels the picture is across when it holds any patch, and the
// most it may be down. A patch may have no more points a side than the
// first.
inline constexpr std::uint32_t sea_bed_across = 2048;
inline constexpr std::uint32_t sea_bed_most_down = 4096;

// The height the picture holds where there is no ground, in metres: deeper
// than any sea here is drawn as shallow.
inline constexpr float no_sea_bed = -1000.0F;

// The ground a scene has near its sea (SceneSource::sea_bed).
struct SeaBedSource {
  // One square of ground: a grid of heights, as terrain::HeightField keeps
  // them, stood somewhere in the world.
  struct Patch {
    // How many points the grid has a side, and how far apart they are, in
    // metres.
    std::uint32_t side = 0;
    float spacing = 1.0F;
    // The height of the ground at each point, in metres, in the world and
    // not above the sea: a row at a time, each from west to east, the
    // northmost row first. `side` times `side` of them.
    std::vector<float> heights{};
    // Where in the world the square's middle is, east and south in metres,
    // and how far it is turned about the way up, in radians: as an item
    // placed by moving it there and then turning it with glm::rotate.
    glm::vec2 at{0.0F};
    float turned = 0.0F;
  };
  std::vector<Patch> patches{};
};

// A patch as the sea's shader is told of it: three groups of four numbers
// (FrameConstants::sea_bed_patches).
struct SeaBedPatch {
  // How far across the patch a place in the world is, from 0 at its west
  // edge to 1 at its east: the first number times the place's east, plus
  // the second times its south, plus the third. The fourth is padding.
  glm::vec4 across{0.0F};
  // The same from its north edge to its south.
  glm::vec4 down{0.0F};
  // Where in the picture the patch's first point is, as a share of the
  // picture, and how much of the picture the patch covers from its first
  // point to its last.
  glm::vec4 in_picture{0.0F};
};

// Where each patch goes in the picture, and how large the picture is.
struct SeaBedLayout {
  std::vector<glm::uvec2> corners;
  vk::Extent2D extent;
};

// Lays squares of these sides out in the picture, in rows ("shelves"): each
// beside the one before until the row is full, then a new row under the
// tallest of that one. A pixel is left empty between neighbours, so that a
// blend of four pixels at one's edge takes nothing from the next. No squares
// is a picture of one pixel. Throws Error for a square too wide, or for
// squares that do not fit.
[[nodiscard]] SeaBedLayout lay_out_sea_bed(std::span<const std::uint32_t> sides);

// What the shader is told of a patch whose first point is at `corner` of a
// picture of this size.
[[nodiscard]] SeaBedPatch sea_bed_patch(const SeaBedSource::Patch &patch, glm::uvec2 corner,
                                        vk::Extent2D picture);

// Where in the picture, as a share of it, the ground under a place in the
// world is, east and south in metres; or nothing, if the place is not over
// this patch. The shader does the same sum (ground_under in sea.slang).
[[nodiscard]] std::optional<glm::vec2> in_sea_bed(const SeaBedPatch &patch, glm::vec2 place);

// The picture on the GPU: one number a pixel, the ground's height in metres
// as a 16-bit float (R16_SFLOAT), which every Vulkan GPU can blend between
// pixels of. A half float is good to a thousandth part, so to a centimetre
// at ten metres. Heights are kept within a kilometre of nothing.
//
// The device must outlive it, and the GPU must have finished any work that
// reads it before it is destroyed.
class SeaBed {
public:
  // Throws Error for more than most_sea_bed_patches, or a patch with fewer
  // than two points a side, a spacing that is not more than nothing, or the
  // wrong number of heights.
  SeaBed(const Device &device, const SeaBedSource &source);

  [[nodiscard]] vk::ImageView picture() const { return m_picture.view(); }
  // Blends between pixels, and stops at the picture's edge.
  [[nodiscard]] vk::Sampler sampler() const { return *m_sampler; }
  [[nodiscard]] vk::Extent2D extent() const { return m_picture.extent(); }
  [[nodiscard]] std::span<const SeaBedPatch> patches() const { return m_patches; }

  // The heights back from the GPU, a row at a time. For tests.
  [[nodiscard]] std::vector<float> read_back() const;

private:
  const Device *m_device;
  Image m_picture;
  vk::raii::Sampler m_sampler{nullptr};
  std::vector<SeaBedPatch> m_patches;
};

} // namespace airship::gfx
