export module airship.gfx:solid;

import std;
import glm;
import vulkan;

import :device;
import :memory;
import :mesh;

// The scene in the form a ray is followed through (docs/notes/vulkan.md,
// "Following rays"). It is in two levels, as Vulkan has it:
//
// - A Solid is one mesh's triangles, sorted into boxes inside boxes so that
//   a line is tested against a handful of them and not all. Vulkan's name is
//   a "bottom-level acceleration structure". It is built once, from a mesh,
//   in the mesh's own space.
// - A SolidScene is a list of solids, each with the matrix that places it in
//   the world, sorted the same way. Vulkan's name is "top-level". It is what
//   a shader's ray query is asked of. It is cheap to build, and is built
//   again each frame, so that what moves is where it is now.
//
// Both need a GPU that follows rays (Device::traces_rays), and throw Error
// on one that does not.
//
// Like a Buffer, neither may be destroyed until the GPU has finished with
// every frame that uses it. A solid is used by each frame whose scene lists
// it. Either can be handed to the device's queue instead, which waits for
// those frames (Device::retired).
export namespace airship::gfx {

class Solid {
public:
  // Built from the mesh's two buffers, which must outlive the building and
  // may be destroyed after it: a solid keeps its own copy of the shape. The
  // building is done on the GPU and waited for (run_commands), as a
  // texture's pixels are.
  Solid(const Device &device, const Mesh &mesh);

  // Where the solid is in the GPU's memory, which is how a SolidScene names
  // it.
  [[nodiscard]] vk::DeviceAddress address() const { return m_address; }
  // How many bytes of the GPU's memory it takes.
  [[nodiscard]] std::size_t size() const { return m_kept.size(); }

private:
  Buffer m_kept;
  vk::raii::AccelerationStructureKHR m_structure{nullptr};
  vk::DeviceAddress m_address = 0;
};

// A solid and where it stands.
struct PlacedSolid {
  vk::DeviceAddress solid = 0;
  glm::mat4 placement{1.0F};
};

class SolidScene {
public:
  // With room for `room` solids to begin with, at least one. It grows when
  // more are given.
  explicit SolidScene(const Device &device, std::uint32_t room = 64);

  // Records the commands that build it from these solids, which may be none.
  // Their own building must have been waited for, as Solid's constructor
  // does. After the commands, a fragment shader may ask rays of it, and
  // nothing may until they have run. It is one frame's: the list is written
  // here and now, so it must not be built again while a frame that built it
  // is still being drawn.
  void build(const vk::raii::CommandBuffer &commands, std::span<const PlacedSolid> placed);

  // What a shader is handed. It changes when the scene outgrows its room, so
  // it is to be asked for after each build.
  [[nodiscard]] vk::AccelerationStructureKHR handle() const { return *m_parts.structure; }
  // How many solids the last build put in it.
  [[nodiscard]] std::uint32_t count() const { return m_count; }
  [[nodiscard]] std::uint32_t room() const { return m_room; }

private:
  // The list of solids as Vulkan reads it, the scene built from it, the
  // memory the building works in and the address in it the build is given:
  // all made for a number of solids, and made again for more.
  struct Parts {
    Buffer list;
    Buffer kept;
    Buffer working;
    vk::DeviceAddress working_at = 0;
    vk::raii::AccelerationStructureKHR structure{nullptr};
  };
  [[nodiscard]] static Parts parts_for(const Device &device, std::uint32_t room);

  const Device *m_device;
  std::uint32_t m_room;
  std::uint32_t m_count = 0;
  Parts m_parts;
};

} // namespace airship::gfx
