module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

// The shaders that read the push constants. The same must be said when the
// pipeline's layout is made and whenever constants are pushed.
constexpr vk::ShaderStageFlags draw_constant_stages =
    vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;

} // namespace

Pipeline::Pipeline(const Device &device, const PipelineOptions &options)
    : m_target_format{options.target_format}, m_movement{options.movement},
      m_front_only{options.front_only} {
  try {
    const vk::raii::Device &handle = device.handle();
    const vk::raii::ShaderModule shader = create_shader_module(device, options.code);
    // The layout says how many bytes of push constants there are and which
    // shader stages read them: the vertex shader the matrix and the colour,
    // the fragment shader what the surface is made of.
    const vk::PushConstantRange constants{
        .stageFlags = draw_constant_stages,
        .offset = 0,
        .size = static_cast<std::uint32_t>(options.movement ? sizeof(MovedConstants)
                                                            : sizeof(DrawConstants)),
    };
    // It also lists the kinds of descriptor set the shaders read, in the order
    // of their numbers: frame_set, then material_set.
    const std::array sets{options.frame_layout, options.material_layout};
    m_layout = vk::raii::PipelineLayout{handle, vk::PipelineLayoutCreateInfo{
                                                    .setLayoutCount = 2,
                                                    .pSetLayouts = sets.data(),
                                                    .pushConstantRangeCount = 1,
                                                    .pPushConstantRanges = &constants,
                                                }};

    // One compiled file holds both shaders; each stage names its entry point.
    // A pipeline that draws only depths uses the first and stops there: with
    // no fragment shader, a pixel's depth is still worked out and tested and
    // kept, which is all a shadow map wants.
    const std::uint32_t stage_count = options.depth_only ? 1 : 2;
    const std::array stages{
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eVertex,
            .module = *shader,
            .pName = options.vertex_entry,
        },
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eFragment,
            .module = *shader,
            .pName = options.fragment_entry,
        },
    };
    // What the vertex buffer holds, so the GPU can hand each vertex's fields to
    // the vertex shader's inputs.
    const auto binding = vertex_binding();
    const auto attributes = vertex_attributes();
    // The place is the first of them and the tangent the last, so a shader
    // that reads less is offered that many from the front.
    const std::size_t offered = options.reads == Corners::Whole             ? attributes.size()
                                : options.reads == Corners::WithoutTangents ? attributes.size() - 1
                                : options.reads == Corners::PlacesOnly      ? 1
                                                                            : 0;
    // A shader that reads nothing of a corner is drawn with no vertex buffer
    // at all, and is told of none.
    const vk::PipelineVertexInputStateCreateInfo vertex_input{
        .vertexBindingDescriptionCount = offered == 0 ? 0U : 1U,
        .pVertexBindingDescriptions = &binding,
        .vertexAttributeDescriptionCount = static_cast<std::uint32_t>(offered),
        .pVertexAttributeDescriptions = attributes.data(),
    };
    // Every three vertices make one triangle.
    const vk::PipelineInputAssemblyStateCreateInfo input_assembly{
        .topology = vk::PrimitiveTopology::eTriangleList,
    };
    // One viewport and one scissor rectangle, whose values are given while
    // drawing (see dynamic_state below).
    const vk::PipelineViewportStateCreateInfo viewport{.viewportCount = 1, .scissorCount = 1};
    // Fill triangles, and draw them whichever way they face. Skipping the ones
    // facing away ("culling") comes with real 3D models.
    const vk::PipelineRasterizationStateCreateInfo rasterization{
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = options.front_only ? vk::CullModeFlagBits::eBack : vk::CullModeFlagBits::eNone,
        .frontFace = vk::FrontFace::eCounterClockwise,
        // "Away from the eye" is towards a smaller depth, since depth is
        // reversed: hence the minus.
        .depthBiasEnable = options.slope_bias != 0.0F || options.movement ? vk::True : vk::False,
        // Towards the eye, for the pass that draws how far things moved, is
        // towards a greater depth: no minus.
        .depthBiasConstantFactor = options.movement ? moved_depth_allowance : 0.0F,
        .depthBiasSlopeFactor = -options.slope_bias,
        .lineWidth = 1.0F,
    };
    // One sample per pixel, which is to say no multisample anti-aliasing.
    const vk::PipelineMultisampleStateCreateInfo multisample{
        .rasterizationSamples = vk::SampleCountFlagBits::e1,
    };
    // The depth test: keep a pixel only if it is nearer than whatever has been
    // drawn there already, and record its depth for the pixels that follow.
    // "Nearer" is a greater depth, because depth is reversed
    // (docs/notes/maths.md).
    //
    // The pass that draws how far things moved comes after the scene, whose
    // depths are finished. It tests against them the same way and leaves
    // them alone.
    const vk::PipelineDepthStencilStateCreateInfo depth{
        .depthTestEnable = vk::True,
        .depthWriteEnable = options.movement ? vk::False : vk::True,
        .depthCompareOp = vk::CompareOp::eGreater,
    };
    // The shader's colour replaces what is in the image; nothing is blended.
    const vk::PipelineColorBlendAttachmentState blend_attachment{
        .blendEnable = vk::False,
        .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
    };
    // One colour image is drawn to, or none.
    const std::uint32_t colour_count = options.depth_only ? 0 : 1;
    const vk::PipelineColorBlendStateCreateInfo blend{
        .attachmentCount = colour_count,
        .pAttachments = &blend_attachment,
    };
    // Left out of the pipeline, so that resizing the window does not mean
    // building a new one.
    //
    // Which side of a triangle is skipped is left out too, in a pipeline that
    // skips backs and in the one that draws how far things moved
    // (Pipeline::sides): a placement that mirrors a mesh turns its
    // triangles' corners the other way round, so that its outside is what
    // the GPU takes for the back, and the pass that draws how far things
    // moved draws single-sided and double-sided meshes alike. It may be set
    // while drawing since Vulkan 1.3.
    std::vector dynamic_states{vk::DynamicState::eViewport, vk::DynamicState::eScissor};
    if (options.front_only || options.movement) {
      dynamic_states.push_back(vk::DynamicState::eCullMode);
    }
    const vk::PipelineDynamicStateCreateInfo dynamic_state{
        .dynamicStateCount = static_cast<std::uint32_t>(dynamic_states.size()),
        .pDynamicStates = dynamic_states.data(),
    };

    // With dynamic rendering there is no render pass object to name, so the
    // formats of the images are given in an extra struct chained to the main one.
    const vk::StructureChain<vk::GraphicsPipelineCreateInfo, vk::PipelineRenderingCreateInfo>
        create{
            vk::GraphicsPipelineCreateInfo{
                .stageCount = stage_count,
                .pStages = stages.data(),
                .pVertexInputState = &vertex_input,
                .pInputAssemblyState = &input_assembly,
                .pViewportState = &viewport,
                .pRasterizationState = &rasterization,
                .pMultisampleState = &multisample,
                .pDepthStencilState = &depth,
                .pColorBlendState = &blend,
                .pDynamicState = &dynamic_state,
                .layout = *m_layout,
            },
            vk::PipelineRenderingCreateInfo{
                .colorAttachmentCount = colour_count,
                .pColorAttachmentFormats = &m_target_format,
                .depthAttachmentFormat = depth_format,
            },
    };
    m_pipeline = vk::raii::Pipeline{handle, nullptr, create.get<vk::GraphicsPipelineCreateInfo>()};
  } catch (...) {
    rethrow_as_gfx_error("building a graphics pipeline");
  }
}

void Pipeline::sides(const vk::raii::CommandBuffer &commands, bool single_sided,
                     bool mirrored) const {
  if (!m_front_only && !m_movement) {
    return;
  }
  // Which side the GPU calls the front stays the same for every mesh
  // (anticlockwise, glTF's rule), because the lighting shader goes by it:
  // a mirrored mesh's outside is what the GPU calls its back, and the
  // shader turns its normal round twice to match (shaders/mesh.slang,
  // vertex_main). So for a mirrored mesh it is the "front" that is skipped.
  const bool skip = m_front_only || single_sided;
  commands.setCullMode(!skip      ? vk::CullModeFlagBits::eNone
                       : mirrored ? vk::CullModeFlagBits::eFront
                                  : vk::CullModeFlagBits::eBack);
}

void Pipeline::bind(const vk::raii::CommandBuffer &commands) const {
  commands.bindPipeline(vk::PipelineBindPoint::eGraphics, *m_pipeline);
}

void Pipeline::push(const vk::raii::CommandBuffer &commands, const DrawConstants &constants) const {
  if (m_movement) {
    throw Error{"A pipeline that draws how far things moved was sent the values of one that "
                "does not."};
  }
  commands.pushConstants<DrawConstants>(*m_layout, draw_constant_stages, 0, constants);
}

void Pipeline::push(const vk::raii::CommandBuffer &commands,
                    const MovedConstants &constants) const {
  if (!m_movement) {
    throw Error{"A pipeline that does not draw how far things moved was sent the values of one "
                "that does."};
  }
  commands.pushConstants<MovedConstants>(*m_layout, draw_constant_stages, 0, constants);
}

} // namespace airship::gfx
