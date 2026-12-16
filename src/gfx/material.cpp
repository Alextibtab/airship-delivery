module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

// A binding number is how the shader and this code refer to the same thing:
// `[[vk::binding(0, 1)]]` to `[[vk::binding(2, 1)]]` in shaders/mesh.slang.
constexpr std::uint32_t base_colour_binding = 0;
constexpr std::uint32_t metal_rough_binding = 1;
constexpr std::uint32_t normal_binding = 2;
constexpr std::uint32_t picture_count = 3;

// "Combined" because the texture and its sampler travel as one item.
constexpr auto texture_type = vk::DescriptorType::eCombinedImageSampler;

} // namespace

vk::raii::Sampler create_sampler(const Device &device) {
  try {
    // 16 samples along the direction of view is the most any GPU offers and
    // costs little on desktop hardware.
    const float anisotropy =
        std::min(16.0F, device.physical_device().getProperties().limits.maxSamplerAnisotropy);
    return vk::raii::Sampler{device.handle(), vk::SamplerCreateInfo{
                                                  // Bigger than life, smaller than life, and
                                                  // between two mip levels: blend, do not pick.
                                                  .magFilter = vk::Filter::eLinear,
                                                  .minFilter = vk::Filter::eLinear,
                                                  .mipmapMode = vk::SamplerMipmapMode::eLinear,
                                                  .addressModeU = vk::SamplerAddressMode::eRepeat,
                                                  .addressModeV = vk::SamplerAddressMode::eRepeat,
                                                  .addressModeW = vk::SamplerAddressMode::eRepeat,
                                                  .anisotropyEnable = vk::True,
                                                  .maxAnisotropy = anisotropy,
                                                  // Use every mip level the texture has.
                                                  .minLod = 0.0F,
                                                  .maxLod = vk::LodClampNone,
                                              }};
  } catch (...) {
    rethrow_as_gfx_error("creating a sampler");
  }
}

vk::raii::DescriptorSetLayout create_material_layout(const Device &device) {
  try {
    const auto picture_at = [](std::uint32_t binding) {
      return vk::DescriptorSetLayoutBinding{
          .binding = binding,
          .descriptorType = texture_type,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eFragment,
      };
    };
    const std::array<vk::DescriptorSetLayoutBinding, picture_count> pictures{
        picture_at(base_colour_binding), picture_at(metal_rough_binding),
        picture_at(normal_binding)};
    return vk::raii::DescriptorSetLayout{
        device.handle(), vk::DescriptorSetLayoutCreateInfo{.bindingCount = picture_count,
                                                           .pBindings = pictures.data()}};
  } catch (...) {
    rethrow_as_gfx_error("creating the material layout");
  }
}

Material::Material(const Device &device, vk::DescriptorSetLayout layout,
                   const MaterialPictures &pictures, vk::Sampler sampler) {
  try {
    const vk::raii::Device &handle = device.handle();
    const vk::DescriptorPoolSize size{.type = texture_type, .descriptorCount = picture_count};
    m_pool = vk::raii::DescriptorPool{
        handle, vk::DescriptorPoolCreateInfo{
                    // Lets a set be freed on its own, which vk::raii does when
                    // m_set is destroyed.
                    .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                    .maxSets = 1,
                    .poolSizeCount = 1,
                    .pPoolSizes = &size,
                }};
    m_set = std::move(vk::raii::DescriptorSets{
        handle, vk::DescriptorSetAllocateInfo{
                    .descriptorPool = *m_pool,
                    .descriptorSetCount = 1,
                    .pSetLayouts = &layout,
                }}.front());

    // A new set is empty. This points each of its bindings at its picture.
    // The two lists run side by side: a write names the image it is given by
    // address, so the images have to stay put until the call below.
    const std::array<vk::DescriptorImageInfo, picture_count> images{
        vk::DescriptorImageInfo{.sampler = sampler,
                                .imageView = pictures.base_colour.view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
        vk::DescriptorImageInfo{.sampler = sampler,
                                .imageView = pictures.metal_rough.view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
        vk::DescriptorImageInfo{.sampler = sampler,
                                .imageView = pictures.normal.view(),
                                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal},
    };
    const auto write = [&](std::uint32_t binding, const vk::DescriptorImageInfo &image) {
      return vk::WriteDescriptorSet{
          .dstSet = *m_set,
          .dstBinding = binding,
          .descriptorCount = 1,
          .descriptorType = texture_type,
          .pImageInfo = &image,
      };
    };
    handle.updateDescriptorSets(std::array{write(base_colour_binding, images[0]),
                                           write(metal_rough_binding, images[1]),
                                           write(normal_binding, images[2])},
                                nullptr);
  } catch (...) {
    rethrow_as_gfx_error("creating a material");
  }
}

void Material::bind(const vk::raii::CommandBuffer &commands,
                    vk::PipelineLayout pipeline_layout) const {
  // The set's number is the second argument of `[[vk::binding(0, 1)]]`.
  commands.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipeline_layout, material_set,
                              *m_set, nullptr);
}

} // namespace airship::gfx
