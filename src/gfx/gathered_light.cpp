module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

constexpr std::uint32_t number_count = 9;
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

} // namespace

GatheredLight::GatheredLight(const Device &device, std::span<const std::uint32_t> gather_code)
    : m_device{&device}, m_numbers{device,
                                   {.extent = {.width = number_count, .height = 1},
                                    .format = numbers_format,
                                    .usage = vk::ImageUsageFlagBits::eColorAttachment |
                                             vk::ImageUsageFlagBits::eTransferSrc}},
      m_sampler{create_cube_sampler(device)},
      m_source_layout{create_screen_source_layout(device, 1)},
      m_pass{device,
             {.code = gather_code,
              .target_format = numbers_format,
              .source_layout = *m_source_layout,
              .constants_size = sizeof(GatherConstants)}} {}

ScreenSource GatheredLight::source_from(vk::ImageView picture) const {
  return ScreenSource{*m_device, *m_source_layout, picture, *m_sampler};
}

void GatheredLight::gather(const vk::raii::CommandBuffer &commands, const ScreenSource &source,
                           std::uint32_t size) const {
  if (size == 0) {
    throw Error{"A picture of the surroundings with no pixels has no light to gather."};
  }
  // What the picture held is not wanted. It was last copied out of, by
  // copy_into, and that must be over before it is drawn to again.
  change_layout(commands, m_numbers.handle(),
                {.srcStageMask = vk::PipelineStageFlagBits2::eCopy,
                 .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                 .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .oldLayout = vk::ImageLayout::eUndefined,
                 .newLayout = vk::ImageLayout::eColorAttachmentOptimal});
  const vk::RenderingAttachmentInfo attachment{
      .imageView = m_numbers.view(),
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eDontCare,
      .storeOp = vk::AttachmentStoreOp::eStore,
  };
  const vk::Rect2D whole{.extent = {.width = number_count, .height = 1}};
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = whole,
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &attachment,
  });
  commands.setViewport(0, vk::Viewport{
                              .width = static_cast<float>(number_count),
                              .height = 1.0F,
                              .minDepth = 0.0F,
                              .maxDepth = 1.0F,
                          });
  commands.setScissor(0, whole);
  const GatherConstants constants{.size = size};
  m_pass.draw(commands, source, std::as_bytes(std::span{&constants, 1}));
  commands.endRendering();
  change_layout(commands, m_numbers.handle(),
                {.srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                 .srcAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .dstStageMask = vk::PipelineStageFlagBits2::eCopy,
                 .dstAccessMask = vk::AccessFlagBits2::eTransferRead,
                 .oldLayout = vk::ImageLayout::eColorAttachmentOptimal,
                 .newLayout = vk::ImageLayout::eTransferSrcOptimal});
}

void GatheredLight::copy_into(const vk::raii::CommandBuffer &commands, vk::Buffer buffer,
                              vk::DeviceSize offset) const {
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
