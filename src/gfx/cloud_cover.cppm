export module airship.gfx:cloud_cover;

import std;
import glm;
import vulkan;
import :device;
import :texture;

export namespace airship::gfx {

// How many pixels the map of where the clouds are is each way, and how many
// clouds' widths it spans before it repeats.
inline constexpr std::uint32_t cloud_cover_size = 1024;
inline constexpr std::uint32_t cloud_cover_cells = 64;

// The map of where the clouds of a layer are (docs/notes/clouds.md, "A sky of
// clouds"), seen from above: one number from 0 to 255 for each pixel, row
// after row, cloud_cover_size each way. It is the same every time.
//
// The number is the place's rank among all the places of the map, not a
// height or a thickness: the highest tenth of the numbers are the tenth of
// the sky most given to cloud, and so on down. A sky that is `cover` cloud
// has cloud wherever the number is over 1 - cover, which makes `cover` the
// share of the sky covered, whatever the pattern is like.
//
// The pattern is round lumps: small ones, one to a cell of a grid 64 cells
// across, clustered on large ones two or three cells across, and all of
// them gathered into patches with clear sky between by a softer noise. The map's last cell runs
// into its first, so that it can be laid end to end over the whole sky; with clouds 5 km across it
// repeats every 320 km.
[[nodiscard]] std::vector<std::uint8_t> make_cloud_cover();

// The pattern before it is ranked, at a place counted in cells: about 0 in
// clear sky and over 1 in the middle of a large lump inside a patch. What
// make_cloud_cover ranks, kept apart so that it can be tested.
[[nodiscard]] float cloud_pattern_at(glm::vec2 cell);

// The map on the GPU, with a sampler that blends between its pixels and,
// past an edge, goes on from the other side. Making it waits for the GPU.
//
// The device must outlive it, and the GPU must have finished any work that
// uses it before it is destroyed.
class CloudCover {
public:
  explicit CloudCover(const Device &device);

  [[nodiscard]] vk::ImageView view() const { return m_map.view(); }
  [[nodiscard]] vk::Sampler sampler() const { return *m_sampler; }

private:
  Texture m_map;
  vk::raii::Sampler m_sampler;
};

} // namespace airship::gfx
