module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

Scene::Scene(const Device &device, const SceneSource &source, const ModelSurroundings &surroundings)
    : m_device{&device} {
  // If a model cannot be made, the ones before it are destroyed without the
  // wait in the destructor. That is safe: nothing has drawn them yet.
  m_items.reserve(source.items.size());
  for (const SceneSource::Item &item : source.items) {
    m_items.push_back(
        {.model = Model{device, item.model, surroundings}, .placement = item.placement});
  }
}

Scene::~Scene() {
  try {
    m_device->handle().waitIdle();
  } catch (...) { // NOLINT(bugprone-empty-catch)
    // Only fails if the GPU itself has failed, and a destructor must not throw.
  }
}

std::size_t Scene::part_count() const {
  std::size_t count = 0;
  for (const Item &item : m_items) {
    count += item.model.part_count();
  }
  return count;
}

void Scene::draw(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline) const {
  for (const Item &item : m_items) {
    item.model.draw(commands, pipeline, item.placement);
  }
}

} // namespace airship::gfx
