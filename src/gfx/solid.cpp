module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

void needs_rays(const Device &device) {
  if (!device.traces_rays()) {
    throw Error{"This GPU does not follow rays, so nothing can be built for following them."};
  }
}

vk::DeviceAddress address_of(const Device &device, const Buffer &buffer) {
  return device.handle().getBufferAddress(vk::BufferDeviceAddressInfo{.buffer = buffer.handle()});
}

// The memory a build works in, and the address in it that the build is
// given. A GPU may want that address to be a multiple of some number of
// bytes, which a buffer's own address need not be, so the buffer is made
// that much too large and the address moved up to the next multiple.
struct Working {
  Buffer buffer;
  vk::DeviceAddress at;
};

Working working_memory(const Device &device, vk::DeviceSize size) {
  const auto limits = device.physical_device()
                          .getProperties2<vk::PhysicalDeviceProperties2,
                                          vk::PhysicalDeviceAccelerationStructurePropertiesKHR>()
                          .get<vk::PhysicalDeviceAccelerationStructurePropertiesKHR>();
  const vk::DeviceSize multiple =
      std::max<vk::DeviceSize>(limits.minAccelerationStructureScratchOffsetAlignment, 1);
  Buffer buffer{device, size + multiple,
                vk::BufferUsageFlagBits::eStorageBuffer |
                    vk::BufferUsageFlagBits::eShaderDeviceAddress,
                BufferMemory::GpuOnly};
  const vk::DeviceAddress start = address_of(device, buffer);
  return {.buffer = std::move(buffer), .at = (start + multiple - 1) / multiple * multiple};
}

// What every build's result is kept in.
Buffer kept_memory(const Device &device, vk::DeviceSize size) {
  return Buffer{device, size,
                vk::BufferUsageFlagBits::eAccelerationStructureStorageKHR |
                    vk::BufferUsageFlagBits::eShaderDeviceAddress,
                BufferMemory::GpuOnly};
}

// A mesh's triangles as a build is told of them: where the corners and the
// indices are, by address, and how to read them. Only a corner's position
// is read, which is the first thing in a Vertex.
vk::AccelerationStructureGeometryKHR triangles_of(const Device &device, const Mesh &mesh) {
  return {
      .geometryType = vk::GeometryTypeKHR::eTriangles,
      .geometry =
          vk::AccelerationStructureGeometryTrianglesDataKHR{
              .vertexFormat = vk::Format::eR32G32B32Sfloat,
              .vertexData = address_of(device, mesh.vertices()),
              .vertexStride = sizeof(Vertex),
              .maxVertex = mesh.vertex_count() - 1,
              .indexType = vk::IndexType::eUint32,
              .indexData = address_of(device, mesh.indices()),
          },
      // Nothing is see-through: a ray stops at the first triangle it meets
      // without a shader being asked.
      .flags = vk::GeometryFlagBitsKHR::eOpaque,
  };
}

// The same, for a list of placed solids at an address.
vk::AccelerationStructureGeometryKHR solids_at(vk::DeviceAddress list) {
  return {
      .geometryType = vk::GeometryTypeKHR::eInstances,
      .geometry = vk::AccelerationStructureGeometryInstancesDataKHR{.data = list},
      .flags = vk::GeometryFlagBitsKHR::eOpaque,
  };
}

// How a build of one mesh's triangles is asked for: slower to build and
// quicker to follow rays through, since it is built once.
vk::AccelerationStructureBuildGeometryInfoKHR
solid_build(const vk::AccelerationStructureGeometryKHR &triangles) {
  return {
      .type = vk::AccelerationStructureTypeKHR::eBottomLevel,
      .flags = vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastTrace,
      .mode = vk::BuildAccelerationStructureModeKHR::eBuild,
      .geometryCount = 1,
      .pGeometries = &triangles,
  };
}

// And of a scene's list: quicker to build and slower to follow rays
// through, since it is built every frame and is a short list.
vk::AccelerationStructureBuildGeometryInfoKHR
scene_build(const vk::AccelerationStructureGeometryKHR &solids) {
  return {
      .type = vk::AccelerationStructureTypeKHR::eTopLevel,
      .flags = vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastBuild,
      .mode = vk::BuildAccelerationStructureModeKHR::eBuild,
      .geometryCount = 1,
      .pGeometries = &solids,
  };
}

// One placed solid as Vulkan reads it: the top three rows of the matrix (the
// fourth is always 0 0 0 1), row by row where glm keeps columns, and the
// solid's address.
vk::AccelerationStructureInstanceKHR as_vulkan_reads(const PlacedSolid &placed) {
  // The braces matter: without them the fields not set below (a number of
  // the caller's own for each solid, and which shaders a hit would run)
  // would hold whatever was in memory.
  vk::AccelerationStructureInstanceKHR instance{};
  for (std::uint32_t row = 0; row < 3; ++row) {
    for (std::uint32_t column = 0; column < 4; ++column) {
      instance.transform.matrix[row][column] =
          placed.placement[static_cast<int>(column)][static_cast<int>(row)];
    }
  }
  // A ray may leave some solids out by a mask of eight bits; none is left
  // out here. Triangles are met from either side, whichever way they wind.
  instance.setMask(0xFF);
  instance.setFlags(vk::GeometryInstanceFlagBitsKHR::eTriangleFacingCullDisable);
  instance.setAccelerationStructureReference(placed.solid);
  return instance;
}

// How much memory a mesh's solid is kept in, which is asked of the GPU
// before anything is made.
Buffer memory_for_solid(const Device &device, const Mesh &mesh) {
  needs_rays(device);
  try {
    const vk::AccelerationStructureGeometryKHR triangles = triangles_of(device, mesh);
    const auto sizes = device.handle().getAccelerationStructureBuildSizesKHR(
        vk::AccelerationStructureBuildTypeKHR::eDevice, solid_build(triangles),
        mesh.index_count() / 3);
    return kept_memory(device, sizes.accelerationStructureSize);
  } catch (const Error &) {
    throw;
  } catch (...) {
    rethrow_as_gfx_error("making room for a mesh's solid");
  }
}

} // namespace

Solid::Solid(const Device &device, const Mesh &mesh) : m_kept{memory_for_solid(device, mesh)} {
  try {
    const vk::AccelerationStructureGeometryKHR triangles = triangles_of(device, mesh);
    vk::AccelerationStructureBuildGeometryInfoKHR build = solid_build(triangles);
    const std::uint32_t count = mesh.index_count() / 3;
    const auto sizes = device.handle().getAccelerationStructureBuildSizesKHR(
        vk::AccelerationStructureBuildTypeKHR::eDevice, build, count);
    m_structure = vk::raii::AccelerationStructureKHR{
        device.handle(), vk::AccelerationStructureCreateInfoKHR{
                             .buffer = m_kept.handle(),
                             .size = sizes.accelerationStructureSize,
                             .type = vk::AccelerationStructureTypeKHR::eBottomLevel,
                         }};
    const Working working = working_memory(device, sizes.buildScratchSize);
    build.dstAccelerationStructure = *m_structure;
    build.scratchData = working.at;
    const vk::AccelerationStructureBuildRangeInfoKHR all{.primitiveCount = count};
    run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
      commands.buildAccelerationStructuresKHR(build, &all);
    });
    m_address = device.handle().getAccelerationStructureAddressKHR(
        vk::AccelerationStructureDeviceAddressInfoKHR{.accelerationStructure = *m_structure});
  } catch (const Error &) {
    throw;
  } catch (...) {
    rethrow_as_gfx_error("building a mesh's solid");
  }
}

SolidScene::SolidScene(const Device &device, std::uint32_t room)
    : m_device{&device}, m_room{std::max(room, std::uint32_t{1})},
      m_parts{parts_for(device, m_room)} {}

SolidScene::Parts SolidScene::parts_for(const Device &device, std::uint32_t room) {
  needs_rays(device);
  try {
    Buffer list{device, room * sizeof(vk::AccelerationStructureInstanceKHR),
                vk::BufferUsageFlagBits::eShaderDeviceAddress |
                    vk::BufferUsageFlagBits::eAccelerationStructureBuildInputReadOnlyKHR};
    const vk::AccelerationStructureGeometryKHR solids = solids_at(address_of(device, list));
    const auto sizes = device.handle().getAccelerationStructureBuildSizesKHR(
        vk::AccelerationStructureBuildTypeKHR::eDevice, scene_build(solids), room);
    Buffer kept = kept_memory(device, sizes.accelerationStructureSize);
    vk::raii::AccelerationStructureKHR structure{
        device.handle(), vk::AccelerationStructureCreateInfoKHR{
                             .buffer = kept.handle(),
                             .size = sizes.accelerationStructureSize,
                             .type = vk::AccelerationStructureTypeKHR::eTopLevel,
                         }};
    Working working = working_memory(device, sizes.buildScratchSize);
    return {.list = std::move(list),
            .kept = std::move(kept),
            .working = std::move(working.buffer),
            .working_at = working.at,
            .structure = std::move(structure)};
  } catch (const Error &) {
    throw;
  } catch (...) {
    rethrow_as_gfx_error("making room for the scene's solids");
  }
}

void SolidScene::build(const vk::raii::CommandBuffer &commands,
                       std::span<const PlacedSolid> placed) {
  if (placed.size() > std::numeric_limits<std::uint32_t>::max() / 2) {
    throw Error{std::format("A scene cannot have {} solids.", placed.size())};
  }
  const auto count = static_cast<std::uint32_t>(placed.size());
  if (count > m_room) {
    // Made anew with twice the room, or as much as is asked for. What is
    // replaced may still be in a frame that is being drawn, so it is kept
    // until that frame is done (DeletionQueue).
    const std::uint32_t room = std::max(count, m_room * 2);
    Parts larger = parts_for(*m_device, room);
    m_device->retired().retire(std::move(m_parts.structure));
    m_device->retired().retire(std::move(m_parts.list));
    m_device->retired().retire(std::move(m_parts.kept));
    m_device->retired().retire(std::move(m_parts.working));
    m_parts = std::move(larger);
    m_room = room;
  }
  std::vector<vk::AccelerationStructureInstanceKHR> list;
  list.reserve(count);
  for (const PlacedSolid &each : placed) {
    list.push_back(as_vulkan_reads(each));
  }
  if (!list.empty()) {
    m_parts.list.write(std::as_bytes(std::span{list}));
  }
  const vk::AccelerationStructureGeometryKHR solids =
      solids_at(address_of(*m_device, m_parts.list));
  vk::AccelerationStructureBuildGeometryInfoKHR build = scene_build(solids);
  build.dstAccelerationStructure = *m_parts.structure;
  build.scratchData = m_parts.working_at;
  const vk::AccelerationStructureBuildRangeInfoKHR all{.primitiveCount = count};
  // Waits either side of the build (docs/notes/vulkan.md, "Passes"): before
  // it, for the last frame's fragment shaders to have finished asking rays
  // of what is about to be built over; after it, so that this frame's do not
  // start until it is built.
  const auto wait = [&](const vk::MemoryBarrier2 &barrier) {
    commands.pipelineBarrier2(
        vk::DependencyInfo{.memoryBarrierCount = 1, .pMemoryBarriers = &barrier});
  };
  wait({.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
        .srcAccessMask = vk::AccessFlagBits2::eAccelerationStructureReadKHR,
        .dstStageMask = vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR,
        .dstAccessMask = vk::AccessFlagBits2::eAccelerationStructureWriteKHR});
  commands.buildAccelerationStructuresKHR(build, &all);
  wait({.srcStageMask = vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR,
        .srcAccessMask = vk::AccessFlagBits2::eAccelerationStructureWriteKHR,
        .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
        .dstAccessMask = vk::AccessFlagBits2::eAccelerationStructureReadKHR});
  m_count = count;
}

} // namespace airship::gfx
