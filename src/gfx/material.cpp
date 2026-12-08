module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

// The binding number is how the shader and this code refer to the same thing:
// `[[vk::binding(0, 1)]]` in shaders/mesh.slang.
constexpr std::uint32_t texture_binding = 0;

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
    const vk::DescriptorSetLayoutBinding texture{
        .binding = texture_binding,
        .descriptorType = texture_type,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    return vk::raii::DescriptorSetLayout{
        device.handle(),
        vk::DescriptorSetLayoutCreateInfo{.bindingCount = 1, .pBindings = &texture}};
  } catch (...) {
    rethrow_as_gfx_error("creating the material layout");
  }
}

Material::Material(const Device &device, vk::DescriptorSetLayout layout, const Texture &texture,
                   vk::Sampler sampler) {
  try {
    const vk::raii::Device &handle = device.handle();
    const vk::DescriptorPoolSize size{.type = texture_type, .descriptorCount = 1};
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

    // A new set is empty. This points its one binding at the texture.
    const vk::DescriptorImageInfo image{
        .sampler = sampler,
        .imageView = texture.view(),
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
    };
    handle.updateDescriptorSets(
        vk::WriteDescriptorSet{
            .dstSet = *m_set,
            .dstBinding = texture_binding,
            .descriptorCount = 1,
            .descriptorType = texture_type,
            .pImageInfo = &image,
        },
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
