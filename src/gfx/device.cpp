module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

constexpr const char *validation_layer = "VK_LAYER_KHRONOS_validation";

// The game is written against Vulkan 1.4. Current drivers provide it for GPUs
// going back roughly a decade.
constexpr std::uint32_t required_api_version = vk::ApiVersion14;

std::string version_string(std::uint32_t version) {
  return std::format("{}.{}.{}", vk::apiVersionMajor(version), vk::apiVersionMinor(version),
                     vk::apiVersionPatch(version));
}

vk::raii::Context load_vulkan() {
  try {
    return vk::raii::Context{};
  } catch (const std::exception &error) {
    throw Unavailable{std::format(
        "Vulkan is not available on this system. Install a current graphics driver. ({})",
        error.what())};
  }
}

// Called by the validation layers for each problem they find.
vk::Bool32 on_validation_message(vk::DebugUtilsMessageSeverityFlagBitsEXT severity,
                                 vk::DebugUtilsMessageTypeFlagsEXT,
                                 const vk::DebugUtilsMessengerCallbackDataEXT *data, void *user) {
  auto &count = *static_cast<std::atomic<std::uint64_t> *>(user);
  ++count;
  std::println(std::cerr, "[vulkan {}] {}", vk::to_string(severity), data->pMessage);
  // False tells Vulkan to carry on with the call that triggered the message.
  return vk::False;
}

bool has_validation_layer(const vk::raii::Context &context) {
  return std::ranges::any_of(context.enumerateInstanceLayerProperties(), [](const auto &layer) {
    return std::string_view{layer.layerName.data()} == validation_layer;
  });
}

DeviceKind kind_of(vk::PhysicalDeviceType type) {
  switch (type) {
  case vk::PhysicalDeviceType::eDiscreteGpu:
    return DeviceKind::Discrete;
  case vk::PhysicalDeviceType::eIntegratedGpu:
    return DeviceKind::Integrated;
  case vk::PhysicalDeviceType::eVirtualGpu:
    return DeviceKind::Virtual;
  case vk::PhysicalDeviceType::eCpu:
    return DeviceKind::Software;
  default:
    return DeviceKind::Other;
  }
}

// Higher is better. A dedicated graphics card beats a processor's built-in
// graphics, which beats a software renderer.
int preference(DeviceKind kind) {
  switch (kind) {
  case DeviceKind::Discrete:
    return 4;
  case DeviceKind::Integrated:
    return 3;
  case DeviceKind::Virtual:
    return 2;
  case DeviceKind::Software:
    return 1;
  case DeviceKind::Other:
    return 0;
  }
  return 0;
}

// The index of a queue family that can run drawing commands, if the GPU has one.
// A queue is the channel through which commands are submitted to the GPU.
std::optional<std::uint32_t> graphics_queue_family(const vk::raii::PhysicalDevice &gpu) {
  const auto families = gpu.getQueueFamilyProperties();
  for (std::uint32_t index = 0; index < families.size(); ++index) {
    if (families[index].queueFlags & vk::QueueFlagBits::eGraphics) {
      return index;
    }
  }
  return std::nullopt;
}

// Why a GPU cannot run the game, or nothing if it can. Checking the version is
// enough for the features the renderer needs: every Vulkan 1.3 or later driver
// must provide dynamic rendering and synchronization2.
std::optional<std::string> reason_unsuitable(const vk::raii::PhysicalDevice &gpu) {
  const auto properties = gpu.getProperties();
  if (properties.apiVersion < required_api_version) {
    return std::format("supports only Vulkan {}", version_string(properties.apiVersion));
  }
  if (!graphics_queue_family(gpu)) {
    return "has no graphics queue";
  }
  return std::nullopt;
}

} // namespace

Device::Device(const DeviceOptions &options) try : m_context{load_vulkan()} {
  if (m_context.enumerateInstanceVersion() < required_api_version) {
    throw Unavailable{std::format("Vulkan {} is required, but this system provides {}. "
                                  "Install a current graphics driver.",
                                  version_string(required_api_version),
                                  version_string(m_context.enumerateInstanceVersion()))};
  }

  const bool validation_available = has_validation_layer(m_context);
  if (options.validation == Validation::Required && !validation_available) {
    throw Unavailable{"The Vulkan validation layers were required but are not installed."};
  }
  const bool validation = options.validation != Validation::Off && validation_available;

  // The instance is the program's connection to the Vulkan loader.
  std::vector<const char *> layers;
  std::vector<const char *> extensions;
  if (validation) {
    layers.push_back(validation_layer);
    extensions.push_back(vk::EXTDebugUtilsExtensionName);
  }
  const vk::ApplicationInfo application{
      .pApplicationName = options.application_name.c_str(),
      .apiVersion = required_api_version,
  };
  m_instance = vk::raii::Instance{
      m_context, vk::InstanceCreateInfo{
                     .pApplicationInfo = &application,
                     .enabledLayerCount = static_cast<std::uint32_t>(layers.size()),
                     .ppEnabledLayerNames = layers.data(),
                     .enabledExtensionCount = static_cast<std::uint32_t>(extensions.size()),
                     .ppEnabledExtensionNames = extensions.data(),
                 }};

  if (validation) {
    m_messenger = vk::raii::DebugUtilsMessengerEXT{
        m_instance, vk::DebugUtilsMessengerCreateInfoEXT{
                        .messageSeverity = vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
                                           vk::DebugUtilsMessageSeverityFlagBitsEXT::eError,
                        .messageType = vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
                                       vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
                                       vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance,
                        .pfnUserCallback = &on_validation_message,
                        .pUserData = &m_validation_messages,
                    }};
  }

  // Pick the best GPU that can run the game, remembering why the others cannot.
  std::string rejected;
  int best = -1;
  for (auto &gpu : m_instance.enumeratePhysicalDevices()) {
    const auto properties = gpu.getProperties();
    if (const auto reason = reason_unsuitable(gpu)) {
      rejected += std::format("\n  {}: {}", properties.deviceName.data(), *reason);
      continue;
    }
    const DeviceKind kind = kind_of(properties.deviceType);
    if (preference(kind) > best) {
      best = preference(kind);
      m_physical_device = std::move(gpu);
      m_info = DeviceInfo{
          .name = properties.deviceName.data(),
          .kind = kind,
          .api_version = version_string(properties.apiVersion),
          .validation_enabled = validation,
      };
    }
  }
  if (best < 0) {
    throw Unavailable{std::format("No GPU on this system can run the game.{}",
                                  rejected.empty() ? " No Vulkan GPU was found." : rejected)};
  }

  // Open the GPU with one graphics queue and the two Vulkan 1.3 features the
  // renderer is built on: dynamic rendering (drawing without render pass objects)
  // and the simpler synchronisation interface.
  m_queue_family = graphics_queue_family(m_physical_device).value();
  const float priority = 1.0F;
  const vk::DeviceQueueCreateInfo queue{
      .queueFamilyIndex = m_queue_family,
      .queueCount = 1,
      .pQueuePriorities = &priority,
  };
  const vk::StructureChain<vk::DeviceCreateInfo, vk::PhysicalDeviceVulkan13Features> create{
      vk::DeviceCreateInfo{.queueCreateInfoCount = 1, .pQueueCreateInfos = &queue},
      vk::PhysicalDeviceVulkan13Features{.synchronization2 = vk::True,
                                         .dynamicRendering = vk::True},
  };
  m_device = vk::raii::Device{m_physical_device, create.get<vk::DeviceCreateInfo>()};
  m_queue = vk::raii::Queue{m_device, m_queue_family, 0};
} catch (const vk::IncompatibleDriverError &) {
  // The Vulkan loader is installed, but no driver is.
  throw Unavailable{"No Vulkan driver is installed. Install a current graphics driver."};
} catch (const vk::SystemError &error) {
  // Vulkan-Hpp turns Vulkan's error codes into exceptions. They are rethrown as
  // our own type so that code outside this module never needs to know Vulkan's.
  // (This "function try block" covers the whole constructor, members included.)
  throw Error{std::format("Vulkan failed while opening the GPU: {}", error.what())};
}

} // namespace airship::gfx
