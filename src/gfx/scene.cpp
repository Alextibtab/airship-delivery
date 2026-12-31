module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

Scene::Scene(const Device &device, const SceneSource &source, const ModelSurroundings &surroundings)
    : m_device{&device} {
  // If a model cannot be made, the ones before it are destroyed at once and
  // not by way of the queue. That is safe: nothing has drawn them yet.
  m_items.reserve(source.items.size());
  for (const SceneSource::Item &item : source.items) {
    m_items.push_back(
        // Nothing has been drawn yet, so nothing has moved: everything was
        // where it starts.
        {.model = Model{device, item.model, surroundings},
         .placement = item.placement,
         .before = item.placement});
  }
}

Scene::~Scene() {
  // A frame in flight may still be drawing the models, so they are not
  // destroyed here. They are handed to the device's queue, which destroys them
  // once those frames have been drawn, and nothing has to wait.
  if (m_items.empty()) {
    return;
  }
  try {
    m_device->retired().retire(std::move(m_items));
  } catch (...) {
    // No memory for a place in the queue. Wait for the GPU instead, after
    // which the models can be destroyed where they are.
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
    count += item.model.part_count();
  }
  return count;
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
    item.model.draw(commands, pipelines, bound, item.placement);
  }
}

void Scene::draw_shapes(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline) const {
  for (const Item &item : m_items) {
    item.model.draw_shapes(commands, pipeline, item.placement);
  }
}

std::vector<PlacedSolid> Scene::placed_solids() const {
  std::vector<PlacedSolid> placed;
  if (m_device->traces_rays()) {
    placed.reserve(part_count());
  }
  for (const Item &item : m_items) {
    item.model.place_solids(item.placement, placed);
  }
  return placed;
}

void Scene::draw_moved(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline) const {
  for (const Item &item : m_items) {
    if (item.placement != item.before) {
      item.model.draw_moved(commands, pipeline, item.placement, item.before);
    }
  }
}

} // namespace airship::gfx
