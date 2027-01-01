module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

Bounds bounds_of(const ModelSource &model) {
  glm::vec3 least{std::numeric_limits<float>::max()};
  glm::vec3 most{std::numeric_limits<float>::lowest()};
  const auto each_corner = [&](const auto &use) {
    for (const ModelSource::Part &part : model.parts) {
      if (part.mesh >= model.meshes.size()) {
        continue;
      }
      for (const Vertex &vertex : model.meshes[part.mesh].vertices) {
        use(glm::vec3{part.transform *
                      glm::vec4{vertex.position[0], vertex.position[1], vertex.position[2], 1.0F}});
      }
    }
  };
  each_corner([&](glm::vec3 corner) {
    least = glm::min(least, corner);
    most = glm::max(most, corner);
  });
  if (least.x > most.x) {
    return {};
  }
  Bounds bounds{.middle = 0.5F * (least + most)};
  each_corner([&](glm::vec3 corner) {
    bounds.radius = std::max(bounds.radius, glm::distance(corner, bounds.middle));
  });
  return bounds;
}

Bounds placed(const Bounds &bounds, const glm::mat4 &placement) {
  const float largest =
      std::max({glm::length(glm::vec3{placement[0]}), glm::length(glm::vec3{placement[1]}),
                glm::length(glm::vec3{placement[2]})});
  return {.middle = glm::vec3{placement * glm::vec4{bounds.middle, 1.0F}},
          .radius = largest * bounds.radius};
}

bool in_view(const glm::mat4 &view_projection, const Bounds &bounds) {
  // A place is in the picture when its clip-space x and y both lie between
  // -w and w. Each of those four conditions is "a row of the matrix, added
  // to or taken from its last row, times the place, is not less than
  // nothing": a plane. A ball is outside one when its middle is further
  // behind the plane than its radius, which needs the plane's own length
  // divided out. glm keeps a matrix a column at a time, so a row is picked
  // out of all four columns.
  const auto row = [&](int which) {
    return glm::vec4{view_projection[0][which], view_projection[1][which],
                     view_projection[2][which], view_projection[3][which]};
  };
  const glm::vec4 last = row(3);
  for (const glm::vec4 side : {last + row(0), last - row(0), last + row(1), last - row(1)}) {
    const float length = glm::length(glm::vec3{side});
    if (length > 0.0F &&
        glm::dot(glm::vec3{side}, bounds.middle) + side.w < -bounds.radius * length) {
      return false;
    }
  }
  return true;
}

float pixels_a_metre(const glm::mat4 &view_projection, glm::vec3 eye, const Bounds &bounds,
                     float pixels_high) {
  const float away = glm::distance(eye, bounds.middle) - bounds.radius;
  if (!(away > 0.0F)) {
    return std::numeric_limits<float>::infinity();
  }
  // A metre across the view, `away` metres off, covers this share of half
  // the picture's height: the length of the matrix's second row, which is
  // one over the tangent of half the angle the picture sees, over the
  // distance.
  const float across =
      glm::length(glm::vec3{view_projection[0][1], view_projection[1][1], view_projection[2][1]});
  return 0.5F * pixels_high * across / away;
}

std::size_t copy_to_draw(std::span<const float> grains, float pixels_a_metre) {
  std::size_t copy = 0;
  for (std::size_t coarser = 0; coarser < grains.size(); ++coarser) {
    if (grains[coarser] * pixels_a_metre <= coarse_grain_pixels) {
      copy = coarser + 1;
    }
  }
  return copy;
}

Scene::Scene(const Device &device, const SceneSource &source, const ModelSurroundings &surroundings)
    : m_device{&device} {
  // If a model cannot be made, the ones before it are destroyed at once and
  // not by way of the queue. That is safe: nothing has drawn them yet.
  m_items.reserve(source.items.size());
  for (const SceneSource::Item &item : source.items) {
    Item &made = m_items.emplace_back();
    made.copies.reserve(1 + item.coarser.size());
    made.copies.emplace_back(device, item.model, surroundings);
    for (const SceneSource::Item::Coarser &coarser : item.coarser) {
      made.copies.emplace_back(device, coarser.model, surroundings);
      made.grains.push_back(coarser.grain);
    }
    // The copies are the same thing, so the model's own ball holds them.
    made.bounds = bounds_of(item.model);
    // Nothing has been drawn yet, so nothing has moved: everything was
    // where it starts.
    made.placement = item.placement;
    made.before = item.placement;
  }
  if (!source.sea_bed.patches.empty()) {
    m_bed.emplace(device, source.sea_bed);
  }
}

Scene::~Scene() {
  // A frame in flight may still be drawing the models or reading the ground
  // under the sea, so they are not destroyed here. They are handed to the
  // device's queue, which destroys them once those frames have been drawn,
  // and nothing has to wait.
  if (m_items.empty() && !m_bed) {
    return;
  }
  struct Gone {
    std::vector<Item> items;
    std::optional<SeaBed> bed;
  };
  try {
    m_device->retired().retire(Gone{.items = std::move(m_items), .bed = std::move(m_bed)});
  } catch (...) {
    // No memory for a place in the queue. Wait for the GPU instead, after
    // which they can be destroyed where they are.
    try {
      m_device->handle().waitIdle();
    } catch (...) { // NOLINT(bugprone-empty-catch)
      // Only fails if the GPU itself has failed, and a destructor must not throw.
    }
  }
}

std::size_t Scene::part_count() const {
  std::size_t count = 0;
  for (const Item &item : m_items) {
    count += item.copies.front().part_count();
  }
  return count;
}

void Scene::choose(const glm::mat4 &view_projection, glm::vec3 eye, float pixels_high) {
  for (Item &item : m_items) {
    const Bounds bounds = placed(item.bounds, item.placement);
    item.in_view = in_view(view_projection, bounds);
    item.copy =
        copy_to_draw(item.grains, pixels_a_metre(view_projection, eye, bounds, pixels_high));
  }
}

std::size_t Scene::copy_drawn(std::size_t item) const {
  if (item >= m_items.size()) {
    throw Error{std::format("A scene of {} items has no item {}.", m_items.size(), item)};
  }
  return m_items[item].copy;
}

bool Scene::drawn(std::size_t item) const {
  if (item >= m_items.size()) {
    throw Error{std::format("A scene of {} items has no item {}.", m_items.size(), item)};
  }
  return m_items[item].in_view;
}

const glm::mat4 &Scene::placement(std::size_t item) const {
  if (item >= m_items.size()) {
    throw Error{std::format("A scene of {} items has no item {}.", m_items.size(), item)};
  }
  return m_items[item].placement;
}

void Scene::place(std::size_t item, const glm::mat4 &placement) {
  if (item >= m_items.size()) {
    throw Error{std::format("A scene of {} items has no item {}.", m_items.size(), item)};
  }
  m_items[item].placement = placement;
}

const glm::mat4 &Scene::placement_before(std::size_t item) const {
  if (item >= m_items.size()) {
    throw Error{std::format("A scene of {} items has no item {}.", m_items.size(), item)};
  }
  return m_items[item].before;
}

bool Scene::moved(std::size_t item) const {
  return placement(item) != placement_before(item);
}

void Scene::frame_drawn() {
  for (Item &item : m_items) {
    item.before = item.placement;
  }
}

void Scene::draw(const vk::raii::CommandBuffer &commands,
                 std::span<const Pipeline, look_count> pipelines) const {
  Look bound = Look::Lit;
  for (const Item &item : m_items) {
    if (item.in_view) {
      item.model().draw(commands, pipelines, bound, item.placement);
    }
  }
}

void Scene::draw_shapes(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline) const {
  for (const Item &item : m_items) {
    item.model().draw_shapes(commands, pipeline, item.placement);
  }
}

std::vector<PlacedSolid> Scene::placed_solids() const {
  std::vector<PlacedSolid> placed;
  if (m_device->traces_rays()) {
    placed.reserve(part_count());
  }
  for (const Item &item : m_items) {
    item.model().place_solids(item.placement, placed);
  }
  return placed;
}

void Scene::draw_moved(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline) const {
  for (const Item &item : m_items) {
    if (item.in_view && item.placement != item.before) {
      item.model().draw_moved(commands, pipeline, item.placement, item.before);
    }
  }
}

} // namespace airship::gfx
