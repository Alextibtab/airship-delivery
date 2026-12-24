module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

// Checked before anything is created on the GPU. A bad index would otherwise
// make the GPU read past the end of the vertex buffer.
void check_mesh(std::span<const Vertex> vertices, std::span<const std::uint32_t> indices) {
  if (vertices.empty() || indices.empty()) {
    throw Error{"A mesh needs at least one triangle."};
  }
  // A draw is told how many indices to use as a 32-bit number. Without this, a
  // count too big for one would be cut down to its low 32 bits without a word.
  if (indices.size() > std::numeric_limits<std::uint32_t>::max()) {
    throw Error{std::format("A mesh can have at most {} indices, but there are {}.",
                            std::numeric_limits<std::uint32_t>::max(), indices.size())};
  }
  if (indices.size() % 3 != 0) {
    throw Error{std::format("A mesh's indices come in threes, one triangle each, but there are {}.",
                            indices.size())};
  }
  const auto largest = std::ranges::max(indices);
  if (largest >= vertices.size()) {
    throw Error{std::format("A mesh index refers to vertex {}, but there are only {} vertices.",
                            largest, vertices.size())};
  }
}

Buffer filled_buffer(const Device &device, std::span<const std::byte> data,
                     vk::BufferUsageFlags usage) {
  Buffer buffer{device, data.size(), usage};
  buffer.write(data);
  return buffer;
}

// How many bytes into a Vertex one of its fields starts. The usual tool for this,
// offsetof, is a macro, and `import std;` cannot provide macros, so the distance
// is measured on a sample vertex instead. `Field Vertex::*` is a pointer to a
// member: it names a field (&Vertex::colour) without belonging to any one vertex.
template <typename Field>
std::uint32_t offset_in_vertex(Field Vertex::*field) {
  const Vertex sample{};
  // The two addresses are compared as plain numbers. Subtracting the pointers
  // themselves is only defined for two elements of one array.
  const auto start = std::bit_cast<std::uintptr_t>(&sample);
  const auto member = std::bit_cast<std::uintptr_t>(&(sample.*field));
  return static_cast<std::uint32_t>(member - start);
}

// The vertex buffer is the first member a Mesh creates, so the check goes here,
// ahead of it.
// What a mesh's buffers are for besides drawing, on a GPU that follows rays:
// a Solid is built from them, which reads them by their addresses on the GPU.
// A GPU that does not follow rays does not know these two uses.
vk::BufferUsageFlags for_solids(const Device &device) {
  return device.traces_rays()
             ? vk::BufferUsageFlagBits::eShaderDeviceAddress |
                   vk::BufferUsageFlagBits::eAccelerationStructureBuildInputReadOnlyKHR
             : vk::BufferUsageFlags{};
}

Buffer vertex_buffer(const Device &device, std::span<const Vertex> vertices,
                     std::span<const std::uint32_t> indices) {
  check_mesh(vertices, indices);
  return filled_buffer(device, std::as_bytes(vertices),
                       vk::BufferUsageFlagBits::eVertexBuffer | for_solids(device));
}

} // namespace

vk::VertexInputBindingDescription vertex_binding() {
  return {
      .binding = 0,
      .stride = sizeof(Vertex),
      // Move on to the next vertex for each vertex drawn (as opposed to once
      // per instance, for drawing many copies of a mesh).
      .inputRate = vk::VertexInputRate::eVertex,
  };
}

std::array<vk::VertexInputAttributeDescription, 5> vertex_attributes() {
  // The format names are borrowed from colours: R32G32B32Sfloat is simply
  // "three 32-bit floats".
  return {{
      {.location = 0,
       .binding = 0,
       .format = vk::Format::eR32G32B32Sfloat,
       .offset = offset_in_vertex(&Vertex::position)},
      {.location = 1,
       .binding = 0,
       .format = vk::Format::eR32G32B32Sfloat,
       .offset = offset_in_vertex(&Vertex::colour)},
      {.location = 2,
       .binding = 0,
       .format = vk::Format::eR32G32Sfloat,
       .offset = offset_in_vertex(&Vertex::uv)},
      {.location = 3,
       .binding = 0,
       .format = vk::Format::eR32G32B32Sfloat,
       .offset = offset_in_vertex(&Vertex::normal)},
      {.location = 4,
       .binding = 0,
       .format = vk::Format::eR32G32B32A32Sfloat,
       .offset = offset_in_vertex(&Vertex::tangent)},
  }};
}

Mesh::Mesh(const Device &device, std::span<const Vertex> vertices,
           std::span<const std::uint32_t> indices)
    : m_vertices{vertex_buffer(device, vertices, indices)},
      m_indices{filled_buffer(device, std::as_bytes(indices),
                              vk::BufferUsageFlagBits::eIndexBuffer | for_solids(device))},
      m_index_count{static_cast<std::uint32_t>(indices.size())},
      m_vertex_count{static_cast<std::uint32_t>(vertices.size())} {}

void Mesh::draw(const vk::raii::CommandBuffer &commands) const {
  commands.bindVertexBuffers(0, m_vertices.handle(), vk::DeviceSize{0});
  commands.bindIndexBuffer(m_indices.handle(), 0, vk::IndexType::eUint32);
  // All the indices, one instance, starting from the first index and vertex.
  commands.drawIndexed(m_index_count, 1, 0, 0, 0);
}

} // namespace airship::gfx
