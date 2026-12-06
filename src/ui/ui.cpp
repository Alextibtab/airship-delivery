module;

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

module airship.ui;

import std;
import vulkan;
import airship.gfx;
import airship.platform;

namespace airship::ui {

namespace {

// ImGui's colours are sRGB values, but it writes them to the window unconverted,
// and the window's image expects linear ones (see docs/notes/vulkan.md, Colour).
// Converting the theme once makes panels look as designed. Blending of
// see-through parts is still slightly off, which is fine for a debug UI.
float srgb_to_linear(float encoded) {
  return encoded <= 0.04045F ? encoded / 12.92F : std::pow((encoded + 0.055F) / 1.055F, 2.4F);
}

void convert_theme_to_linear() {
  for (ImVec4 &colour : ImGui::GetStyle().Colors) {
    colour.x = srgb_to_linear(colour.x);
    colour.y = srgb_to_linear(colour.y);
    colour.z = srgb_to_linear(colour.z);
  }
}

// ImGui's Vulkan code calls this with the result of each Vulkan call it makes.
void report_vulkan_result(VkResult result) {
  if (result != VK_SUCCESS) {
    std::println(std::cerr, "[imgui] a Vulkan call failed with code {}", static_cast<int>(result));
  }
}

void text(std::string_view line) {
  ImGui::TextUnformatted(line.data(), line.data() + line.size());
}

} // namespace

Overlay::Overlay(platform::Context &context, const platform::Window &window,
                 const gfx::Device &device, const gfx::Renderer &renderer)
    : m_context{&context}, m_device{&device} {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO &io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
  // ImGui would otherwise save panel positions to imgui.ini in whatever folder
  // the game was started from. That waits until the game has a settings folder.
  io.IniFilename = nullptr;
  ImGui::StyleColorsDark();
  convert_theme_to_linear();

  // ImGui comes in two halves here: one reads input from SDL, the other draws
  // with Vulkan. The SDL half is given the window and, below, every SDL event.
  if (!ImGui_ImplSDL3_InitForVulkan(static_cast<SDL_Window *>(window.native_handle()))) {
    ImGui::DestroyContext();
    throw Error{"Could not connect the debug UI to the window."};
  }

  // The Vulkan half is built without Vulkan's function declarations, like the
  // rest of the game, so it is told how to look each function up by name.
  const vk::raii::Instance &instance = device.instance();
  ImGui_ImplVulkan_LoadFunctions(
      device.api_version(),
      [](const char *name, void *user) -> PFN_vkVoidFunction {
        return static_cast<const vk::raii::Instance *>(user)->getProcAddr(name);
      },
      const_cast<vk::raii::Instance *>(&instance));

  const gfx::Swapchain &swapchain = renderer.swapchain();
  const auto format = static_cast<VkFormat>(swapchain.format());
  const std::uint32_t image_count = std::max(swapchain.image_count(), 2U);
  ImGui_ImplVulkan_InitInfo info{};
  info.ApiVersion = device.api_version();
  info.Instance = static_cast<VkInstance>(*instance);
  info.PhysicalDevice = static_cast<VkPhysicalDevice>(*device.physical_device());
  info.Device = static_cast<VkDevice>(*device.handle());
  info.QueueFamily = device.queue_family();
  info.Queue = static_cast<VkQueue>(*device.queue());
  // Lets ImGui create its own small pool for the font texture.
  info.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE;
  info.MinImageCount = image_count;
  info.ImageCount = image_count;
  // We draw with dynamic rendering (no render pass objects), so ImGui needs to be
  // told the format of the image it will be drawing to.
  info.UseDynamicRendering = true;
  info.PipelineInfoMain.PipelineRenderingCreateInfo.sType =
      VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
  info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
  info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &format;
  info.CheckVkResultFn = &report_vulkan_result;
  if (!ImGui_ImplVulkan_Init(&info)) {
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    throw Error{"Could not set up the debug UI's Vulkan renderer."};
  }

  context.set_raw_event_observer([](const void *event) {
    ImGui_ImplSDL3_ProcessEvent(static_cast<const SDL_Event *>(event));
  });
}

Overlay::~Overlay() {
  m_context->set_raw_event_observer({});
  try {
    // The last frame may still be using ImGui's buffers and textures.
    m_device->handle().waitIdle();
  } catch (...) { // NOLINT(bugprone-empty-catch)
    // Only fails if the GPU itself has failed, and a destructor must not throw.
  }
  ImGui_ImplVulkan_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
}

void Overlay::begin_frame() {
  ImGui_ImplVulkan_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
}

void Overlay::debug_panel(const DebugStats &stats) {
  ImGui::SetNextWindowPos(ImVec2{12.0F, 12.0F}, ImGuiCond_FirstUseEver);
  if (ImGui::Begin("Debug", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const double frames_per_second =
        stats.frame_milliseconds > 0.0 ? 1000.0 / stats.frame_milliseconds : 0.0;
    text(std::format("{:.2f} ms per frame ({:.0f} per second)", stats.frame_milliseconds,
                     frames_per_second));
    text(std::format("{} frames, {} simulation steps", stats.frames, stats.simulation_steps));
    ImGui::Separator();
    text(std::format("GPU: {}", stats.gpu_name));
    text(std::format("Validation messages: {}", stats.validation_messages));
  }
  // End is called whether or not Begin returned true; that is ImGui's rule.
  ImGui::End();
}

void Overlay::end_frame() {
  ImGui::Render();
}

gfx::DrawOverlay Overlay::drawer() const {
  return [](vk::CommandBuffer commands) {
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), static_cast<VkCommandBuffer>(commands));
  };
}

} // namespace airship::ui
