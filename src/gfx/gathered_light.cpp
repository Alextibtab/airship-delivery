module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

constexpr std::uint32_t number_count = 9;
// The parts the sum is drawn in: 64 to each of the cube's six faces, as
// shaders/gather-light.slang cuts it up.
constexpr std::uint32_t part_count = 6 * 64;
constexpr vk::Extent2D parts_extent{.width = number_count, .height = part_count};
constexpr vk::Extent2D numbers_extent{.width = number_count, .height = 1};
// Four 32-bit floats to a pixel: the nine numbers go to the shader as they
// are, so they are kept as exactly as the shader will read them.
constexpr vk::Format numbers_format = vk::Format::eR32G32B32A32Sfloat;

void change_layout(const vk::raii::CommandBuffer &commands, vk::Image image,
                   const vk::ImageMemoryBarrier2 &change) {
  vk::ImageMemoryBarrier2 barrier = change;
  barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.image = image;
  barrier.subresourceRange = {
      .aspectMask = vk::ImageAspectFlagBits::eColor, .levelCount = 1, .layerCount = 1};
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

// Reads a picture pixel by pixel: the nearest pixel, never a blend of several.
// The parts are 32-bit floats, which not every GPU can blend.
vk::raii::Sampler create_exact_sampler(const Device &device) {
  try {
    return vk::raii::Sampler{device.handle(),
                             vk::SamplerCreateInfo{
                                 .magFilter = vk::Filter::eNearest,
                                 .minFilter = vk::Filter::eNearest,
                                 .mipmapMode = vk::SamplerMipmapMode::eNearest,
                                 .addressModeU = vk::SamplerAddressMode::eClampToEdge,
                                 .addressModeV = vk::SamplerAddressMode::eClampToEdge,
                                 .addressModeW = vk::SamplerAddressMode::eClampToEdge,
                             }};
  } catch (...) {
    rethrow_as_gfx_error("creating the sampler the parts of the matt light are read by");
  }
}

// What a picture is filled for: its size, and who reads it next.
struct Filling {
  vk::Extent2D extent;
  vk::ImageLayout then = vk::ImageLayout::eUndefined;
  vk::PipelineStageFlags2 stage_after;
  vk::AccessFlags2 access_after;
};

// Draws over the whole of `target` with `pass` reading `source`, and leaves
// it as `filling` says.
void fill(const vk::raii::CommandBuffer &commands, const Image &target, const ScreenPass &pass,
          const ScreenSource &source, const Filling &filling) {
  // What the picture held is not wanted. Whatever read it last, a shader or
  // a copy, must be over before it is drawn to again.
  change_layout(commands, target.handle(),
                {.srcStageMask = filling.stage_after,
                 .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                 .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .oldLayout = vk::ImageLayout::eUndefined,
                 .newLayout = vk::ImageLayout::eColorAttachmentOptimal});
  const vk::RenderingAttachmentInfo attachment{
      .imageView = target.view(),
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eDontCare,
      .storeOp = vk::AttachmentStoreOp::eStore,
  };
  const vk::Rect2D whole{.extent = filling.extent};
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = whole,
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &attachment,
  });
  commands.setViewport(0, vk::Viewport{
                              .width = static_cast<float>(filling.extent.width),
                              .height = static_cast<float>(filling.extent.height),
                              .minDepth = 0.0F,
                              .maxDepth = 1.0F,
                          });
  commands.setScissor(0, whole);
  pass.draw(commands, source);
  commands.endRendering();
  change_layout(commands, target.handle(),
                {.srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                 .srcAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .dstStageMask = filling.stage_after,
                 .dstAccessMask = filling.access_after,
                 .oldLayout = vk::ImageLayout::eColorAttachmentOptimal,
                 .newLayout = filling.then});
}

} // namespace

GatheredLight::GatheredLight(const Device &device, std::span<const std::uint32_t> gather_code,
                             std::span<const std::uint32_t> sum_code)
    : m_device{&device}, m_parts{device,
                                 {.extent = parts_extent,
                                  .format = numbers_format,
                                  .usage = vk::ImageUsageFlagBits::eColorAttachment |
                                           vk::ImageUsageFlagBits::eSampled}},
      m_numbers{device,
                {.extent = numbers_extent,
                 .format = numbers_format,
                 .usage = vk::ImageUsageFlagBits::eColorAttachment |
                          vk::ImageUsageFlagBits::eTransferSrc}},
      m_sampler{create_cube_sampler(device)}, m_exact{create_exact_sampler(device)},
      m_source_layout{create_screen_source_layout(device, 1)},
      m_gather{device,
               {.code = gather_code,
                .target_format = numbers_format,
                .source_layout = *m_source_layout}},
      m_sum{device,
            {.code = sum_code, .target_format = numbers_format, .source_layout = *m_source_layout}},
      m_parts_source{device, *m_source_layout, m_parts.view(), *m_exact} {}

ScreenSource GatheredLight::source_from(vk::ImageView picture) const {
  return ScreenSource{*m_device, *m_source_layout, picture, *m_sampler};
}

void GatheredLight::gather(const vk::raii::CommandBuffer &commands,
                           const ScreenSource &source) const {
  // The sum in parts, read next by the second pass's shader.
  fill(commands, m_parts, m_gather, source,
       {.extent = parts_extent,
        .then = vk::ImageLayout::eShaderReadOnlyOptimal,
        .stage_after = vk::PipelineStageFlagBits2::eFragmentShader,
        .access_after = vk::AccessFlagBits2::eShaderSampledRead});
  // The parts added up, copied out next by copy_into.
  fill(commands, m_numbers, m_sum, m_parts_source,
       {.extent = numbers_extent,
        .then = vk::ImageLayout::eTransferSrcOptimal,
        .stage_after = vk::PipelineStageFlagBits2::eCopy,
        .access_after = vk::AccessFlagBits2::eTransferRead});
}

void GatheredLight::copy_into(const vk::raii::CommandBuffer &commands, vk::Buffer buffer,
                              vk::DeviceSize offset) const {
  // A copy out of a picture may only start at a whole number of the
  // picture's pixels into the buffer, and these are four floats each.
  if (offset % sizeof(glm::vec4) != 0) {
    throw Error{std::format("The gathered light is copied to a place a multiple of {} bytes into "
                            "a buffer; {} is not one.",
                            sizeof(glm::vec4), offset)};
  }
  // Nine pixels of four floats are, byte for byte, the nine vec4s a shader's
  // uniform block holds, so the GPU can put them where the shader reads them
  // with a plain copy.
  commands.copyImageToBuffer(
      m_numbers.handle(), vk::ImageLayout::eTransferSrcOptimal, buffer,
      vk::BufferImageCopy{
          .bufferOffset = offset,
          .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
          .imageExtent = {.width = number_count, .height = 1, .depth = 1},
      });
  // A buffer the GPU has written must be handed on before shaders read it:
  // without this the draws that follow could run before the copy has landed.
  const vk::BufferMemoryBarrier2 written{
      .srcStageMask = vk::PipelineStageFlagBits2::eCopy,
      .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
      .dstStageMask =
          vk::PipelineStageFlagBits2::eVertexShader | vk::PipelineStageFlagBits2::eFragmentShader,
      .dstAccessMask = vk::AccessFlagBits2::eUniformRead,
      .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
      .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
      .buffer = buffer,
      .offset = offset,
      .size = byte_count,
  };
  commands.pipelineBarrier2(
      vk::DependencyInfo{.bufferMemoryBarrierCount = 1, .pBufferMemoryBarriers = &written});
}

MattLight matt_light_from(std::span<const std::byte> bytes) {
  if (bytes.size() < GatheredLight::byte_count) {
    throw Error{std::format("The nine numbers of matt light take {} bytes, and there are {}.",
                            GatheredLight::byte_count, bytes.size())};
  }
  std::array<glm::vec4, number_count> numbers{};
  std::memcpy(numbers.data(), bytes.data(), GatheredLight::byte_count);
  MattLight light{};
  for (std::size_t i = 0; i < light.size(); ++i) {
    light[i] = glm::vec3{numbers[i]};
  }
  return light;
}

} // namespace airship::gfx
