module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

constexpr auto cells = static_cast<int>(cloud_cover_cells);

// Two whole numbers and a third to tell one use from another, scrambled into
// a number from 0 up to, but not reaching, 1 (as in shaders/cloud-noise.slang:
// whole-number sums come out the same on every machine).
float random(glm::ivec2 cell, std::uint32_t salt) {
  std::uint32_t h = (static_cast<std::uint32_t>(cell.x) * 0x9E3779B1U) ^
                    (static_cast<std::uint32_t>(cell.y) * 0x85EBCA77U) ^ (salt * 0x27D4EB2FU);
  h ^= h >> 15U;
  h *= 0x2C1B3C6DU;
  h ^= h >> 12U;
  h *= 0x297A2D39U;
  h ^= h >> 15U;
  return static_cast<float>(h >> 8U) * (1.0F / 16777216.0F);
}

// A whole number brought into 0 up to `count`, going round below 0 too.
int wrapped(int value, int count) {
  return ((value % count) + count) % count;
}

// Where a grid `across` cells each way keeps its cell `along`, `down`.
std::size_t place_in(int across, int along, int down) {
  return static_cast<std::size_t>(down) * static_cast<std::size_t>(across) +
         static_cast<std::size_t>(along);
}

// One grid's lumps, worked out once: for each of its cells, where the
// lump's middle is within the cell and how big it is.
struct Lump {
  glm::vec2 middle;
  float radius;
};

struct LumpGrid {
  int across;
  std::vector<Lump> lumps;

  // A grid `across` cells across the whole map with one lump in each cell,
  // somewhere in it, of a radius from `least` to `most` of a cell, most of
  // them small.
  LumpGrid(int cells_across, std::uint32_t salt, float least, float most)
      : across{cells_across},
        lumps(static_cast<std::size_t>(cells_across) * static_cast<std::size_t>(cells_across)) {
    for (int down = 0; down < across; ++down) {
      for (int along = 0; along < across; ++along) {
        const glm::ivec2 which{along, down};
        const float size = random(which, salt + 2);
        lumps[place_in(across, along, down)] = {
            .middle = {random(which, salt), random(which, salt + 1)},
            .radius = glm::mix(least, most, size * size),
        };
      }
    }
  }

  // 1 at a lump's middle falling to 0 at its edge, and the most of any lump
  // that reaches the place. A lump is under a cell across, so only the
  // place's own cell and the eight round it can reach.
  [[nodiscard]] float at(glm::vec2 cell) const {
    const float scale = static_cast<float>(across) / static_cast<float>(cells);
    const float x = cell.x * scale;
    const float y = cell.y * scale;
    const int home_x = static_cast<int>(std::floor(x));
    const int home_y = static_cast<int>(std::floor(y));
    float highest = 0.0F;
    for (int down = home_y - 1; down <= home_y + 1; ++down) {
      for (int along = home_x - 1; along <= home_x + 1; ++along) {
        const Lump &lump = lumps[place_in(across, wrapped(along, across), wrapped(down, across))];
        const float apart_x = static_cast<float>(along) + lump.middle.x - x;
        const float apart_y = static_cast<float>(down) + lump.middle.y - y;
        highest = std::max(highest,
                           1.0F - std::sqrt(apart_x * apart_x + apart_y * apart_y) / lump.radius);
      }
    }
    return highest;
  }
};

// One grid of soft noise, worked out once: a random number at each corner
// of a grid `across` cells across the whole map, smoothly blended between.
struct SoftGrid {
  int across;
  std::vector<float> corners;

  SoftGrid(int cells_across, std::uint32_t salt)
      : across{cells_across},
        corners(static_cast<std::size_t>(cells_across) * static_cast<std::size_t>(cells_across)) {
    for (int down = 0; down < across; ++down) {
      for (int along = 0; along < across; ++along) {
        corners[place_in(across, along, down)] = random({along, down}, salt);
      }
    }
  }

  [[nodiscard]] float corner(int along, int down) const {
    return corners[place_in(across, along, down)];
  }

  [[nodiscard]] float at(glm::vec2 cell) const {
    const float scale = static_cast<float>(across) / static_cast<float>(cells);
    const float x = cell.x * scale;
    const float y = cell.y * scale;
    const float floor_x = std::floor(x);
    const float floor_y = std::floor(y);
    const float within_x = x - floor_x;
    const float within_y = y - floor_y;
    const float blend_x = within_x * within_x * (3.0F - 2.0F * within_x);
    const float blend_y = within_y * within_y * (3.0F - 2.0F * within_y);
    const int low_x = wrapped(static_cast<int>(floor_x), across);
    const int low_y = wrapped(static_cast<int>(floor_y), across);
    const int high_x = (low_x + 1) % across;
    const int high_y = (low_y + 1) % across;
    const float top = std::lerp(corner(low_x, low_y), corner(high_x, low_y), blend_x);
    const float bottom = std::lerp(corner(low_x, high_y), corner(high_x, high_y), blend_x);
    return std::lerp(top, bottom, blend_y);
  }
};

// Everything the pattern is made of. The grids are filled once and looked
// up for each place, which is many times quicker than scrambling numbers
// afresh for each of the map's million pixels.
struct Pattern {
  // Small lumps a cell across at most, and large ones up to two and a half
  // cells across that the small ones cluster on.
  LumpGrid small{cells, 1, 0.33F, 0.95F};
  LumpGrid large{24, 20, 0.45F, 0.95F};
  // Four grids of soft noise laid over each other, 8, 16, 32 and 64 cells
  // across the map, each finer one counting half as much: about a half,
  // more in some stretches of sky eight clouds wide and less in others.
  std::array<SoftGrid, 4> soft{SoftGrid{8, 10}, SoftGrid{16, 11}, SoftGrid{32, 12},
                               SoftGrid{64, 13}};

  [[nodiscard]] float at(glm::vec2 cell) const {
    const float patches = (8.0F * soft[0].at(cell) + 4.0F * soft[1].at(cell) +
                           2.0F * soft[2].at(cell) + soft[3].at(cell)) /
                          15.0F;
    // A lump counts for more inside a patch and for little outside one,
    // which is what gathers the clouds and leaves clear sky between.
    return 0.5F * small.at(cell) + 0.9F * large.at(cell) + 2.2F * (patches - 0.5F);
  }
};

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
    rethrow_as_gfx_error("creating the sampler the map of clouds is read by");
  }
}

// The map as a texture's four bytes a pixel: the number in red, and nothing
// in the others.
Texture create_map(const Device &device) {
  // Made once for the whole program: it is the same every time, and making
  // it takes a moment.
  static const std::vector<std::uint8_t> cover = make_cloud_cover();
  std::vector<std::byte> pixels(cover.size() * 4, std::byte{0});
  for (std::size_t pixel = 0; pixel < cover.size(); ++pixel) {
    pixels[pixel * 4] = static_cast<std::byte>(cover[pixel]);
    pixels[pixel * 4 + 3] = std::byte{255};
  }
  return Texture{device,
                 pixels,
                 {.extent = {.width = cloud_cover_size, .height = cloud_cover_size},
                  .colour_space = ColourSpace::Linear,
                  .mipmaps = false}};
}

// The one pattern, made the first time it is asked for.
const Pattern &pattern() {
  static const Pattern made;
  return made;
}

} // namespace

float cloud_pattern_at(glm::vec2 cell) {
  return pattern().at(cell);
}

std::vector<std::uint8_t> make_cloud_cover() {
  constexpr std::size_t side = cloud_cover_size;
  constexpr float cells_a_pixel =
      static_cast<float>(cloud_cover_cells) / static_cast<float>(cloud_cover_size);
  const Pattern &made = pattern();
  std::vector<float> values(side * side);
  for (std::size_t down = 0; down < side; ++down) {
    for (std::size_t across = 0; across < side; ++across) {
      // The middle of the pixel.
      values[down * side + across] =
          made.at(glm::vec2{static_cast<float>(across) + 0.5F, static_cast<float>(down) + 0.5F} *
                  cells_a_pixel);
    }
  }
  // Each place's rank: how far along it comes when the pixels are put in
  // order of their pattern, from 0 for the least to 255. Counted, not
  // sorted: the patterns are dropped into 65536 bins between the least and
  // the most, and a bin's rank is the share of pixels in the bins below it.
  const auto [least, most] = std::ranges::minmax(values);
  constexpr std::size_t bins = 65536;
  const float bins_a_unit = static_cast<float>(bins - 1) / std::max(most - least, 1e-6F);
  const auto bin_of = [&](float value) {
    return static_cast<std::size_t>((value - least) * bins_a_unit);
  };
  std::vector<std::uint32_t> below(bins + 1, 0);
  for (const float value : values) {
    ++below[bin_of(value) + 1];
  }
  for (std::size_t bin = 1; bin <= bins; ++bin) {
    below[bin] += below[bin - 1];
  }
  std::vector<std::uint8_t> cover(values.size());
  for (std::size_t pixel = 0; pixel < values.size(); ++pixel) {
    cover[pixel] =
        static_cast<std::uint8_t>(std::size_t{below[bin_of(values[pixel])]} * 256 / values.size());
  }
  return cover;
}

CloudCover::CloudCover(const Device &device)
    : m_map{create_map(device)}, m_sampler{create_repeating_sampler(device)} {}

} // namespace airship::gfx
